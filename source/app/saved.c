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

void start_saved(const char *file, bool unpack) {
    DownloadRequest request = {.unpack = unpack, .install_local = !unpack, .delete_nsp = QUEUE_DELETE_BY_SETTINGS};
    snprintf(request.name, sizeof(request.name), "%.191s", file);
    queue_request_describe(&request, file);
    snprintf(request.url, sizeof(request.url), NXLOAD_DOWNLOAD_DIR "/%s", file);
    if (unpack) port_owner_read_sidecar(request.url, request.port_owner);
    if (unpack) choose_transfer(&request);
    else strcpy(app.notice, enqueue_transfer(&request));
}

void offer_installer(const char *filename, const char *reason) {
    if (app.confirm_install) return;
    snprintf(app.installer_file, sizeof(app.installer_file), "%s", filename);
    snprintf(app.installer_reason, sizeof(app.installer_reason), "%s", reason ? tr_result(reason) : "");
    app.installer_error = NULL;
    app.confirm_install = true;
}
