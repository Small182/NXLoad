#define _GNU_SOURCE
#include "saved.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "install.h"
#include "language.h"
#include "storage.h"
#include "unpack.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "app/selection.h"

static int file_compare(const void *a, const void *b) {
    return strcasecmp(((const SavedFile *)a)->file, ((const SavedFile *)b)->file);
}

bool saved_archive(const char *name) {
    if (archive_name(name)) return true;
    char path[320];
    int bytes = snprintf(path, sizeof(path), NXLOAD_DOWNLOAD_DIR "/%s", name);
    return bytes > 0 && (size_t)bytes < sizeof(path) && archive_signature(path);
}

bool saved_installable(const char *name) {
    const char *ext = strrchr(name, '.');
    if (ext && (!strcasecmp(ext, ".nsp") || !strcasecmp(ext, ".xci"))) return true;
    if (!ext || strcasecmp(ext, ".bin")) return false;
    char path[320];
    int bytes = snprintf(path, sizeof(path), NXLOAD_DOWNLOAD_DIR "/%s", name);
    return bytes > 0 && (size_t)bytes < sizeof(path) && install_format(path) != INSTALL_UNKNOWN;
}

void refresh_saved(void) {
    app.saved_count = 0;
    DIR *dir = opendir(NXLOAD_DOWNLOAD_DIR);
    if (dir) {
        struct dirent *entry;
        while ((entry = readdir(dir)) && app.saved_count < HISTORY_LIMIT) {
            size_t n = strlen(entry->d_name);
            const char *ext = strrchr(entry->d_name, '.');
            if (n < sizeof(app.saved[0].file) && (package_name(entry->d_name) || archive_name(entry->d_name) ||
                (ext && !strcasecmp(ext, ".bin") && (saved_archive(entry->d_name) || saved_installable(entry->d_name))))) {
                SavedFile *saved = &app.saved[app.saved_count++];
                strcpy(saved->file, entry->d_name);
                char path[320];
                struct stat info;
                int length = snprintf(path, sizeof(path), NXLOAD_DOWNLOAD_DIR "/%s", entry->d_name);
                saved->bytes = length > 0 && (size_t)length < sizeof(path) && !stat(path, &info) &&
                               S_ISREG(info.st_mode) ? (uint64_t)info.st_size : 0;
            }
        }
        closedir(dir);
    }
    qsort(app.saved, app.saved_count, sizeof(app.saved[0]), file_compare);
    if (app.saved_index >= app.saved_count) app.saved_index = 0;
}

static void queue_saved(const char *file, bool unpack, uint8_t delete_nsp) {
    DownloadRequest request = {.unpack = unpack, .install_local = !unpack, .delete_nsp = delete_nsp};
    snprintf(request.name, sizeof(request.name), "%.191s", file);
    queue_request_describe(&request, file);
    snprintf(request.url, sizeof(request.url), NXLOAD_DOWNLOAD_DIR "/%s", file);
    if (unpack) port_owner_read_sidecar(request.url, request.port_owner);
    if (unpack) choose_transfer(&request);
    else strcpy(app.notice, enqueue_transfer(&request));
}

/* R6: the settings rows install_default and delete_nsp are gone, so a new
 * item never follows their saved values: NSP files are kept unless M2 row 3
 * or M5 row 2 says otherwise. */
void start_saved(const char *file, bool unpack) {
    queue_saved(file, unpack, QUEUE_DELETE_KEEP);
}

/* M5 (R6): the files A installs from «Збережені» and the dialog's choice.
 * Kept here, outside App, as the marks are (selection.c). */
static char install_set[HISTORY_LIMIT][sizeof(((SavedFile *)0)->file)];
static uint64_t install_bytes;
static size_t install_total, install_choice, install_skipped;
static bool install_open, install_all_xci;

static bool saved_xci(const char *name) {
    const char *ext = strrchr(name, '.');
    if (ext && !strcasecmp(ext, ".xci")) return true;
    if (!ext || strcasecmp(ext, ".bin")) return false;
    char path[320];
    int bytes = snprintf(path, sizeof(path), NXLOAD_DOWNLOAD_DIR "/%s", name);
    return bytes > 0 && (size_t)bytes < sizeof(path) && install_format(path) == INSTALL_XCI;
}

static void install_add(size_t index) {
    if (install_total >= HISTORY_LIMIT || !saved_installable(app.saved[index].file)) return;
    strcpy(install_set[install_total++], app.saved[index].file);
    install_bytes += app.saved[index].bytes;
    install_all_xci = install_all_xci && saved_xci(app.saved[index].file);
}

bool saved_install_start(void) {
    install_total = 0;
    install_bytes = 0;
    install_all_xci = true;
    install_skipped = 0;
    size_t marked = 0;
    for (size_t i = 0; i < app.saved_count; ++i)
        if (saved_file_marked(i)) {
            size_t before = install_total;
            ++marked;
            install_add(i);
            install_skipped += install_total == before;
        }
    install_choice = 0;
    /* Marks but no package among them: say so, never act on the unmarked
     * focused file (true: A is handled). */
    if (marked && !install_total) {
        install_open = false;
        strcpy(app.notice, "Позначені файли тут не встановлюються");
        return true;
    }
    if (!install_total && app.saved_index < app.saved_count) install_add(app.saved_index);
    install_open = install_total > 0;
    return install_open;
}

bool saved_install_open(void) {
    return install_open;
}

void saved_install_close(void) {
    install_open = false;
}

size_t saved_install_count(uint64_t *bytes, bool *all_xci, size_t *skipped) {
    *skipped = install_skipped;
    *bytes = install_bytes;
    *all_xci = install_all_xci;
    return install_total;
}

const char *saved_install_name(void) {
    return install_total ? install_set[0] : "";
}

size_t *saved_install_choice(void) {
    return &install_choice;
}

/* Row 2 «Встановити й видалити NSP» is the only way to delete_nsp = 1 here;
 * row 1 keeps the NSP. An XCI is never deleted (pipeline.c). */
void saved_install_confirm(void) {
    install_open = false;
    for (size_t i = 0; i < install_total; ++i)
        queue_saved(install_set[i], false, install_choice == 1 && !saved_xci(install_set[i]) ?
                    QUEUE_DELETE_NSP : QUEUE_DELETE_KEEP);
}

void offer_installer(const char *filename, const char *reason) {
    if (app.confirm_install) return;
    snprintf(app.installer_file, sizeof(app.installer_file), "%s", filename);
    snprintf(app.installer_reason, sizeof(app.installer_reason), "%s", reason ? tr_result(reason) : "");
    app.installer_error = NULL;
    app.confirm_install = true;
}
