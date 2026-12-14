#include "history.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "app/file_name.h"
#include "platform/log.h"
#include "platform/safe_file.h"
#include "storage.h"

/* HIST-1: see history.h. The entries are kept oldest first, in memory as in
 * the file, so a save is the array as it is. */
typedef struct {
    char magic[8];
    uint32_t count;
    uint32_t entry_size; /* sizeof(HistoryEntry): another size is another format */
    uint64_t checksum;   /* FNV-1a 64 of the entries */
} HistoryHeader;

typedef struct {
    const HistoryHeader *header;
    const HistoryEntry *entries;
} HistoryFile;

static HistoryEntry entries[DOWNLOAD_HISTORY_LIMIT];
static size_t count, focus;

static uint64_t history_checksum(const void *data, size_t bytes) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const unsigned char *at = data;
    for (size_t i = 0; i < bytes; ++i) {
        hash ^= at[i];
        hash *= UINT64_C(1099511628211);
    }
    return hash;
}

/* A text the history may keep: never one with a scheme in it (a URL, so
 * maybe a host path, a query or a token); cut on a whole UTF-8 letter. */
static void keep_text(char *out, size_t size, const char *text) {
    if (!text || strstr(text, "://")) text = "";
    int length = log_cut(text, size - 1);
    memcpy(out, text, (size_t)length);
    out[length] = 0;
}

static bool text_ok(const char *text, size_t size) {
    return memchr(text, 0, size) && !strstr(text, "://");
}

static bool valid_entry(const HistoryEntry *e) {
    return text_ok(e->name, sizeof(e->name)) && text_ok(e->game_title, sizeof(e->game_title)) &&
           text_ok(e->game_key, sizeof(e->game_key)) && text_ok(e->version, sizeof(e->version)) &&
           text_ok(e->reason, sizeof(e->reason)) && e->name[0] && e->kind <= FILE_KIND_ARCHIVE &&
           e->catalog <= CATALOG_SOURCE_COUNT && e->source <= FILE_1FICHIER && e->result >= HISTORY_DONE &&
           e->result <= HISTORY_GAVE_UP;
}

static bool write_history(FILE *file, const void *context) {
    const HistoryFile *history = context;
    return fwrite(history->header, sizeof(*history->header), 1, file) == 1 &&
           fwrite(history->entries, sizeof(*history->entries), history->header->count, file) ==
               history->header->count;
}

static bool save_history(void) {
    if (!count) {
        /* The backup goes first: power lost between the two leaves the whole
         * old history, never a cleared one that comes back from .prev. */
        bool ok = (unlink(DOWNLOAD_HISTORY_BACKUP) == 0 || errno == ENOENT) &&
                  (unlink(DOWNLOAD_HISTORY_PATH) == 0 || errno == ENOENT);
        if (!ok) log_error("history: not cleared (errno %d)", errno);
        return ok;
    }
    if (!nxload_ensure_storage()) return false;
    HistoryHeader header = {0};
    memcpy(header.magic, DOWNLOAD_HISTORY_MAGIC, sizeof(header.magic));
    header.count = (uint32_t)count;
    header.entry_size = sizeof(HistoryEntry);
    header.checksum = history_checksum(entries, count * sizeof(*entries));
    static const SafeFilePolicy policy = {
        .probe = SAFE_PROBE_ACCESS, .require_backup_unlink = false, .unlink_temp_if_open_fails = true,
    };
    HistoryFile file = {&header, entries};
    bool ok = safe_file_replace(DOWNLOAD_HISTORY_PATH, DOWNLOAD_HISTORY_TEMP, DOWNLOAD_HISTORY_BACKUP, &policy, write_history, &file);
    if (!ok) log_error("history: not saved (%zu entries)", count);
    return ok;
}

/* *opened: the file was there, so false is a file that cannot be read. The
 * entries are read into a scratch copy and only a whole valid file is kept. */
static bool load_history_path(const char *path, bool *opened) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    if (opened) *opened = true;
    HistoryHeader header = {0};
    HistoryEntry *read = calloc(DOWNLOAD_HISTORY_LIMIT, sizeof(*read));
    bool ok = read && fread(&header, sizeof(header), 1, file) == 1 &&
              !memcmp(header.magic, DOWNLOAD_HISTORY_MAGIC, sizeof(header.magic)) &&
              header.entry_size == sizeof(HistoryEntry) && header.count <= DOWNLOAD_HISTORY_LIMIT &&
              fread(read, sizeof(*read), header.count, file) == header.count && fgetc(file) == EOF &&
              !ferror(file) && history_checksum(read, header.count * sizeof(*read)) == header.checksum;
    for (size_t i = 0; ok && i < header.count; ++i) ok = valid_entry(&read[i]);
    if (ok) {
        memcpy(entries, read, header.count * sizeof(*read));
        count = header.count;
        focus = 0;
    }
    free(read);
    fclose(file);
    return ok;
}

void history_load(void) {
    bool opened = false;
    count = focus = 0;
    if (load_history_path(DOWNLOAD_HISTORY_PATH, &opened)) {
        log_info("history: loaded %zu entries", count);
        return;
    }
    if (opened) {
        /* A damaged file or another format: set aside (the last one kept), so
         * the next save does not lose it; the backup, if whole, is used. */
        unlink(DOWNLOAD_HISTORY_BAD);
        bool moved = rename(DOWNLOAD_HISTORY_PATH, DOWNLOAD_HISTORY_BAD) == 0;
        log_error("history: saved history not readable, %s", moved ? "set aside" : "left as it is");
    }
    if (load_history_path(DOWNLOAD_HISTORY_BACKUP, NULL)) log_info("history: loaded %zu entries from the backup", count);
}

bool history_add(const DownloadRequest *request, HistoryResult result, const char *reason, uint64_t bytes,
                 time_t at) {
    if (!request || request->app_update || result < HISTORY_DONE || result > HISTORY_GAVE_UP) return false;
    if (count == DOWNLOAD_HISTORY_LIMIT) {
        memmove(entries, entries + 1, (DOWNLOAD_HISTORY_LIMIT - 1) * sizeof(*entries));
        --count;
    }
    HistoryEntry *e = &entries[count];
    memset(e, 0, sizeof(*e));
    keep_text(e->name, sizeof(e->name), request->name);
    if (!e->name[0]) keep_text(e->name, sizeof(e->name), "?");
    keep_text(e->game_title, sizeof(e->game_title), request->game_title);
    keep_text(e->game_key, sizeof(e->game_key), request->game_key);
    keep_text(e->version, sizeof(e->version), request->version);
    if (result == HISTORY_FAILED) keep_text(e->reason, sizeof(e->reason), reason);
    e->at = (int64_t)at;
    e->bytes = bytes;
    e->kind = request->kind <= FILE_KIND_ARCHIVE ? request->kind : FILE_KIND_NONE;
    e->catalog = request->catalog <= CATALOG_SOURCE_COUNT ? request->catalog : 0;
    e->source = request->source <= FILE_1FICHIER ? (uint8_t)request->source : 0;
    e->result = (uint8_t)result;
    ++count;
    /* The new entry comes first: a cursor below the top stays on its entry. */
    if (focus > 0) focus = focus + 1 < count ? focus + 1 : count - 1;
    return save_history();
}

size_t history_count(void) {
    return count;
}

const HistoryEntry *history_entry(size_t newest) {
    return newest < count ? &entries[count - 1 - newest] : NULL;
}

bool history_remove(size_t newest) {
    if (newest >= count) return false;
    size_t index = count - 1 - newest;
    memmove(entries + index, entries + index + 1, (count - index - 1) * sizeof(*entries));
    --count;
    memset(&entries[count], 0, sizeof(*entries));
    if (focus >= count) focus = count ? count - 1 : 0;
    return save_history();
}

bool history_clear(void) {
    memset(entries, 0, sizeof(entries));
    count = focus = 0;
    return save_history();
}

size_t history_focus(void) {
    return focus < count ? focus : (count ? count - 1 : 0);
}

void set_history_focus(size_t newest) {
    focus = count && newest >= count ? count - 1 : newest;
}
