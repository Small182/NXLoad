#define _GNU_SOURCE
#include "queue_file.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "platform/safe_file.h"

/* Persist requests by value; signed delivery URLs are NOT saved here. The
 * catalog URL and source ID allow a fresh link to be resolved after restart. */
typedef struct {
    char magic[8];
    uint32_t count;
    uint8_t has_active;
    uint8_t reserved[3];
    uint64_t received, total, checksum;
} DownloadQueueHeader;

// NXLDQ003 items are DownloadRequests. NXLDQ002 (before DEF-1b) items are
// the request as it was then: they load without a port owner, since none of
// their fields names the catalogue page the owner comes from.
#define QUEUE_MAGIC "NXLDQ003"
#define QUEUE_MAGIC_V2 "NXLDQ002"
typedef struct {
    char name[CATALOG_TEXT], url[2048], id[DLARCHIVE_ID_CAPACITY];
    GameFileSource source;
    bool unpack, install_local, install_after_download, app_update, homebrew_port;
    UpdateBuild update;
} DownloadRequestV2;
_Static_assert(sizeof(DownloadRequestV2) == 2496, "NXLDQ002 item size");
_Static_assert(offsetof(DownloadRequestV2, update) == offsetof(DownloadRequest, update),
               "an NXLDQ002 item is the start of a DownloadRequest");
_Static_assert(offsetof(DownloadRequest, port_owner) <= sizeof(DownloadRequestV2), "port_owner is last");

static uint64_t queue_checksum(const void *items, size_t bytes) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const unsigned char *data = items;
    for (size_t i = 0; i < bytes; ++i) {
        hash ^= data[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

static bool valid_download_request(const DownloadRequest *r) {
    if (!memchr(r->name, 0, sizeof(r->name)) ||
        !memchr(r->url, 0, sizeof(r->url)) ||
        !memchr(r->id, 0, sizeof(r->id)) ||
        !r->url[0] || r->app_update || r->source > FILE_1FICHIER ||
        !memchr(r->port_owner, 0, sizeof(r->port_owner)) ||
        (r->port_owner[0] && !port_owner_valid(r->port_owner)))
        return false;
    if (r->unpack || r->install_local) {
        const char *root = NXLOAD_DOWNLOAD_DIR "/";
        return !strncmp(r->url, root, strlen(root)) &&
               !strstr(r->url, "/../") && !strstr(r->url, "/./") &&
               !strchr(r->url, '\\');
    }
    return !strncmp(r->url, "https://", 8);
}

typedef struct {
    const DownloadQueueHeader *header;
    const DownloadRequest *items;
    size_t count;
} DownloadQueueFile;

static bool write_download_queue(FILE *file, const void *context) {
    const DownloadQueueFile *queue = context;
    return fwrite(queue->header, sizeof(*queue->header), 1, file) == 1 &&
        fwrite(queue->items, sizeof(*queue->items), queue->count, file) == queue->count;
}

bool save_download_queue(void) {
    bool active = (app.download_busy || app.download_paused) &&
                  !app.active_transfer.app_update;
    size_t count = app.queue_count + (active ? 1 : 0);
    if (!count) {
        unlink(DOWNLOAD_QUEUE_PATH);
        unlink(DOWNLOAD_QUEUE_BACKUP);
        return true;
    }
    if (count > DOWNLOAD_QUEUE_LIMIT + 1 || !nxload_ensure_storage()) return false;
    DownloadRequest *items = calloc(count, sizeof(*items));
    if (!items) return false;
    size_t offset = 0;
    if (active) items[offset++] = app.active_transfer;
    for (size_t i = 0; i < app.queue_count; ++i) {
        if (!app.queue[i].app_update) items[offset++] = app.queue[i];
    }
    count = offset;
    if (!count) {
        free(items);
        unlink(DOWNLOAD_QUEUE_PATH);
        unlink(DOWNLOAD_QUEUE_BACKUP);
        return true;
    }
    DownloadQueueHeader header = {0};
    memcpy(header.magic, QUEUE_MAGIC, 8);
    header.count = (uint32_t)count;
    header.has_active = active;
    if (active) {
        header.received = atomic_load(&app.download.received);
        header.total = atomic_load(&app.download.total);
    }
    header.checksum = queue_checksum(items, count * sizeof(*items));
    static const SafeFilePolicy policy = {
        .probe = SAFE_PROBE_ACCESS, .require_backup_unlink = false, .unlink_temp_if_open_fails = true,
    };
    DownloadQueueFile queue = {&header, items, count};
    bool ok = safe_file_replace(DOWNLOAD_QUEUE_PATH, DOWNLOAD_QUEUE_TEMP, DOWNLOAD_QUEUE_BACKUP, &policy,
                                write_download_queue, &queue);
    free(items);
    return ok;
}

static bool load_download_queue_path(const char *path) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    DownloadQueueHeader header = {0};
    DownloadRequest *items = calloc(DOWNLOAD_QUEUE_LIMIT + 1, sizeof(*items));
    DownloadRequestV2 *older = NULL;
    bool ok = items && fread(&header, sizeof(header), 1, file) == 1;
    if (ok && !memcmp(header.magic, QUEUE_MAGIC_V2, 8)) ok = (older = calloc(DOWNLOAD_QUEUE_LIMIT + 1, sizeof(*older)));
    else ok = ok && !memcmp(header.magic, QUEUE_MAGIC, 8);
    void *read_to = older ? (void *)older : (void *)items;
    size_t item_size = older ? sizeof(*older) : sizeof(*items);
    ok = ok && header.count && header.count <= DOWNLOAD_QUEUE_LIMIT + 1 &&
        header.has_active <= 1 &&
        fread(read_to, item_size, header.count, file) == header.count &&
        fgetc(file) == EOF && !ferror(file) &&
        queue_checksum(read_to, header.count * item_size) == header.checksum;
    for (size_t i = 0; ok && older && i < header.count; ++i)
        memcpy(&items[i], &older[i], offsetof(DownloadRequest, port_owner)); // port_owner stays ""
    free(older);
    for (size_t i = 0; ok && i < header.count; ++i)
        if (!valid_download_request(&items[i])) ok = false;
    if (ok) {
        size_t first = header.has_active ? 1 : 0;
        if (!header.has_active) first = 1; // Offer the first pending item paused.
        app.active_transfer = items[0];
        app.queue_count = header.count - first;
        for (size_t i = 0; i < app.queue_count; ++i)
            app.queue[i] = items[first + i];
        app.download_paused = true;
        app.download_finished = true;
        app.download.result = "Download paused";
        atomic_store(&app.download.received, header.has_active ? header.received : 0);
        atomic_store(&app.download.total, header.has_active ? header.total : 0);
        app.queue_focus = true;
    }
    free(items);
    fclose(file);
    return ok;
}

void load_download_queue(void) {
    if (!load_download_queue_path(DOWNLOAD_QUEUE_PATH))
        load_download_queue_path(DOWNLOAD_QUEUE_BACKUP);
}
