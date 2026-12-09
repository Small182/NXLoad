#define _GNU_SOURCE
#include "saved.h"

#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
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
                strcpy(app.saved[app.saved_count++].file, entry->d_name);
            }
        }
        closedir(dir);
    }
    qsort(app.saved, app.saved_count, sizeof(app.saved[0]), file_compare);
    if (app.saved_index >= app.saved_count) app.saved_index = 0;
}

void start_saved(const char *file, bool unpack) {
    DownloadRequest request = {.unpack = unpack, .install_local = !unpack};
    snprintf(request.name, sizeof(request.name), "%.191s", file);
    snprintf(request.url, sizeof(request.url), NXLOAD_DOWNLOAD_DIR "/%s", file);
    if (unpack) port_owner_read_sidecar(request.url, request.port_owner);
    if (unpack) choose_transfer(&request);
    else strcpy(app.notice, enqueue_transfer(&request));
}

void delete_saved_file(void) {
    char path[320];
    snprintf(path, sizeof(path), NXLOAD_DOWNLOAD_DIR "/%s", app.delete_file);
    if (app.download_busy && (app.active_transfer.unpack || app.active_transfer.install_local) &&
        !strcmp(path, app.active_transfer.url)) {
        strcpy(app.notice, "Файл зараз обробляється");
    } else if (unlink(path)) {
        strcpy(app.notice, "Не вдалося видалити файл");
    } else {
        port_owner_remove_sidecar(path);
        app.notice[0] = 0;
        app.deleted_until = SDL_GetTicks64() + 3000;
        app.header_status_at = 0;
        for (size_t i = app.queue_count; i > 0; --i)
            if ((app.queue[i - 1].unpack || app.queue[i - 1].install_local) &&
                !strcmp(path, app.queue[i - 1].url)) remove_queued(i - 1);
        size_t out = 0;
        for (size_t i = 0; i < app.saved_count; ++i)
            if (strcmp(app.saved[i].file, app.delete_file)) app.saved[out++] = app.saved[i];
        app.saved_count = out;
        if (app.saved_index && app.saved_index >= app.saved_count) --app.saved_index;
        save_download_queue();
    }
    app.delete_file[0] = 0;
}

void offer_installer(const char *filename, const char *reason) {
    if (app.confirm_install) return;
    snprintf(app.installer_file, sizeof(app.installer_file), "%s", filename);
    snprintf(app.installer_reason, sizeof(app.installer_reason), "%s", reason ? tr(reason) : "");
    app.installer_error = NULL;
    app.confirm_install = true;
}
