#define _GNU_SOURCE
#include "queue_file.h"

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app/file_name.h"
#include "platform/safe_file.h"
#include "platform/log.h"

/* Persist requests by value; signed delivery URLs are NOT saved here. The
 * catalog URL and source ID allow a fresh link to be resolved after restart. */
typedef struct {
    char magic[8];
    uint32_t count;
    uint8_t has_active;
    uint8_t reserved[3];
    uint64_t received, total, checksum;
} DownloadQueueHeader;

// NXLDQ004 items are DownloadRequests. NXLDQ003 items (R4 and before) end at
// port_owner; NXLDQ002 (before DEF-1b) items end before it: they load without
// a port owner, since none of their fields names the catalogue page the owner
// comes from. Both get the R5b fields' defaults (upgrade_request).
#define QUEUE_MAGIC "NXLDQ004"
#define QUEUE_MAGIC_V3 "NXLDQ003"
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
_Static_assert(offsetof(DownloadRequest, port_owner) <= sizeof(DownloadRequestV2), "port_owner follows V2");
typedef struct {
    char name[CATALOG_TEXT], url[2048], id[DLARCHIVE_ID_CAPACITY];
    GameFileSource source;
    bool unpack, install_local, install_after_download, app_update, homebrew_port;
    UpdateBuild update;
    char port_owner[PORT_OWNER_SIZE];
} DownloadRequestV3;
_Static_assert(sizeof(DownloadRequestV3) == 2560, "NXLDQ003 item size");
_Static_assert(offsetof(DownloadRequestV3, port_owner) == offsetof(DownloadRequest, port_owner),
               "an NXLDQ003 item is the start of a DownloadRequest");
_Static_assert(offsetof(DownloadRequest, delete_nsp) >= sizeof(DownloadRequestV3), "R5b fields follow V3");
_Static_assert(sizeof(DownloadRequest) == 2984, "NXLDQ004 item size");

void queue_request_describe(DownloadRequest *r, const char *file_name) {
    FileName name;
    parse_file_name(file_name, &name);
    r->kind = (uint8_t)name.kind;
    r->format = QUEUE_FORMAT_UNKNOWN;
    if (!strcmp(name.format, "NSP")) r->format = QUEUE_FORMAT_NSP;
    else if (!strcmp(name.format, "XCI")) r->format = QUEUE_FORMAT_XCI;
    else if (!strcmp(name.format, "NSZ")) r->format = QUEUE_FORMAT_NSZ;
    else if (!strcmp(name.format, "RAR") || !strcmp(name.format, "ZIP")) r->format = QUEUE_FORMAT_ARCHIVE;
    /* «v1.2.0» when the name carries the display version, else «v65536». */
    if (name.kind != FILE_KIND_UPDATE) r->version[0] = '\0';
    else if (name.display[0]) snprintf(r->version, sizeof(r->version), "v%s", name.display);
    else snprintf(r->version, sizeof(r->version), "%s", name.version);
}

bool queue_delete_nsp(const DownloadRequest *r) {
    return r->delete_nsp == QUEUE_DELETE_BY_SETTINGS ? app.settings.delete_nsp : r->delete_nsp == QUEUE_DELETE_NSP;
}

/* An NXLDQ002/003 item: the delete choice follows the settings as it did,
 * the rest from the name where it is certain; nothing else is known. The
 * name is "Game · file title" (file_request), so the file title is read. */
static void upgrade_request(DownloadRequest *r) {
    memset(&r->delete_nsp, 0, sizeof(*r) - offsetof(DownloadRequest, delete_nsp));
    r->delete_nsp = QUEUE_DELETE_BY_SETTINGS;
    const char *file = strstr(r->name, " · ");
    queue_request_describe(r, file ? file + strlen(" · ") : r->name);
}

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
        (r->port_owner[0] && !port_owner_valid(r->port_owner)) ||
        r->delete_nsp > QUEUE_DELETE_BY_SETTINGS || r->kind > FILE_KIND_ARCHIVE || r->catalog > CATALOG_SOURCE_COUNT ||
        r->format >= QUEUE_FORMAT_COUNT ||
        !memchr(r->version, 0, sizeof(r->version)) ||
        !memchr(r->game_key, 0, sizeof(r->game_key)) ||
        !memchr(r->game_title, 0, sizeof(r->game_title)))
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

static bool write_queue(void);

bool save_download_queue(void) {
    if (write_queue()) return true;
    log_error("queue: not saved (%zu queued)", app.queue_count);
    return false;
}

static bool write_queue(void) {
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

/* *opened: the file was there (its own fopen worked), so a false return is a
 * file that could not be read, not a missing one. No extra filesystem call. */
static bool load_download_queue_path(const char *path, bool *opened) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    if (opened) *opened = true;
    DownloadQueueHeader header = {0};
    DownloadRequest *items = calloc(DOWNLOAD_QUEUE_LIMIT + 1, sizeof(*items));
    void *older = NULL;
    size_t item_size = sizeof(*items), prefix = 0;
    bool ok = items && fread(&header, sizeof(header), 1, file) == 1;
    if (ok && !memcmp(header.magic, QUEUE_MAGIC_V2, 8)) {
        item_size = sizeof(DownloadRequestV2);
        prefix = offsetof(DownloadRequest, port_owner); // port_owner stays ""
    } else if (ok && !memcmp(header.magic, QUEUE_MAGIC_V3, 8)) {
        item_size = prefix = sizeof(DownloadRequestV3);
    } else ok = ok && !memcmp(header.magic, QUEUE_MAGIC, 8);
    if (ok && prefix) ok = (older = calloc(DOWNLOAD_QUEUE_LIMIT + 1, item_size));
    void *read_to = older ? older : (void *)items;
    ok = ok && header.count && header.count <= DOWNLOAD_QUEUE_LIMIT + 1 &&
        header.has_active <= 1 &&
        fread(read_to, item_size, header.count, file) == header.count &&
        fgetc(file) == EOF && !ferror(file) &&
        queue_checksum(read_to, header.count * item_size) == header.checksum;
    for (size_t i = 0; ok && older && i < header.count; ++i) {
        memcpy(&items[i], (const char *)older + i * item_size, prefix);
        upgrade_request(&items[i]);
    }
    free(older);
    for (size_t i = 0; ok && i < header.count; ++i)
        if (!valid_download_request(&items[i])) ok = false;
    if (ok) {
        /* DEF-34: only 1 marks a failed row (a byte that was reserved; any
         * other value reads as a plain item). The active item is the first
         * one that did not fail, offered paused; failed rows keep their
         * places in the queue. When every item failed, none is active. */
        size_t active = header.count;
        for (size_t i = 0; i < header.count; ++i) {
            items[i].failed = items[i].failed == 1;
            if (active == header.count && !items[i].failed) active = i;
        }
        bool saved_active = header.has_active && active == 0;
        app.queue_count = 0;
        /* A file of LIMIT+1 items, all failed, has one more row than the
         * queue holds: the last one is dropped. */
        for (size_t i = 0; i < header.count; ++i)
            if (i != active && app.queue_count < DOWNLOAD_QUEUE_LIMIT) app.queue[app.queue_count++] = items[i];
        if (active < header.count) {
            app.active_transfer = items[active];
            app.download_paused = true;
            app.download_finished = true;
            app.download.result = "Download paused";
        }
        atomic_store(&app.download.received, saved_active ? header.received : 0);
        atomic_store(&app.download.total, saved_active ? header.total : 0);
        app.downloads_tab = TAB_QUEUE;
    }
    free(items);
    fclose(file);
    return ok;
}

void load_download_queue(void) {
    bool opened = false;
    bool loaded = load_download_queue_path(DOWNLOAD_QUEUE_PATH, &opened) ||
                  load_download_queue_path(DOWNLOAD_QUEUE_BACKUP, NULL);
    if (loaded && app.download_paused) log_info("queue: loaded %zu items, the first paused", app.queue_count + 1);
    else if (loaded) log_info("queue: loaded %zu items, all failed", app.queue_count);
    else if (opened) log_error("queue: saved queue not readable");
}

static bool base_before(const DownloadRequest *base, const DownloadRequest *other) {
    return base->kind == FILE_KIND_BASE && (other->kind == FILE_KIND_UPDATE || other->kind == FILE_KIND_DLC) &&
           base->game_key[0] && !strcmp(base->game_key, other->game_key);
}

QueueMove queue_move_check(const DownloadRequest *queue, size_t count, size_t index, int step) {
    if (index >= count || (step < 0 && index == 0) || (step > 0 && index + 1 >= count)) return QUEUE_MOVE_EDGE;
    const DownloadRequest *row = &queue[index], *other = &queue[step < 0 ? index - 1 : index + 1];
    /* Up: the row would pass its Base. Down: the Base would pass its own. */
    if (step < 0 ? base_before(other, row) : base_before(row, other)) return QUEUE_MOVE_BASE_FIRST;
    return QUEUE_MOVE_OK;
}

bool queue_move(size_t index, int step) {
    if (queue_move_check(app.queue, app.queue_count, index, step) != QUEUE_MOVE_OK) return false;
    size_t to = step < 0 ? index - 1 : index + 1;
    DownloadRequest row = app.queue[index];
    app.queue[index] = app.queue[to];
    app.queue[to] = row;
    app.queue_index = to;
    save_download_queue();
    return true;
}
