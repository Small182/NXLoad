#ifndef NXLOAD_APP_HISTORY_H
#define NXLOAD_APP_HISTORY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>

#include "app/app.h"

/* HIST-1: the record of every transfer that ended (done, failed, cancelled
 * or given up after the automatic retries), kept across restarts in
 * DOWNLOAD_HISTORY_PATH next to the queue file. One entry holds what the row shows
 * and what opens the game page again (game_key, catalog, kind, version);
 * never a URL, a path on a host, a query, a cookie or a token: a text that
 * has "://" in it is not kept. NXLoad's own updates are not recorded.
 *
 * File: a 24-byte header (magic NXLDH001, count, checksum of the entries)
 * and the entries by value, the oldest first; at most DOWNLOAD_HISTORY_LIMIT, the
 * oldest leaves for a new one. Written whole through a temp file and a
 * rename (platform/safe_file.h) once per change. A file that cannot be read
 * is set aside as DOWNLOAD_HISTORY_BAD with one log line and history starts empty. */

#define DOWNLOAD_HISTORY_PATH NXLOAD_APP_DIR "/downloads.history"
#define DOWNLOAD_HISTORY_TEMP DOWNLOAD_HISTORY_PATH ".tmp"
#define DOWNLOAD_HISTORY_BACKUP DOWNLOAD_HISTORY_PATH ".prev"
#define DOWNLOAD_HISTORY_BAD DOWNLOAD_HISTORY_PATH ".bad"
#define DOWNLOAD_HISTORY_LIMIT 200
#define DOWNLOAD_HISTORY_MAGIC "NXLDH001"

typedef enum {
    HISTORY_DONE = 1,
    HISTORY_FAILED,
    HISTORY_CANCELLED,
    HISTORY_GAVE_UP, /* RETRY-1: the automatic attempts ran out */
} HistoryResult;

typedef struct {
    char name[CATALOG_TEXT];       /* the request's name ("Game · file title") */
    char game_title[CATALOG_TEXT];
    char game_key[CATALOG_TEXT];   /* make_favorite_key; "" = unknown */
    char version[24];
    char reason[160];              /* the result text (a language.c key), on failure */
    int64_t at;                    /* time() when it ended */
    uint64_t bytes;                /* 0 = unknown */
    uint8_t kind;                  /* enum file_kind (file_name.h) */
    uint8_t catalog;               /* CatalogSource + 1, 0 = unknown */
    uint8_t source;                /* GameFileSource */
    uint8_t result;                /* HistoryResult */
    uint8_t reserved[4];
} HistoryEntry;

/* Reads DOWNLOAD_HISTORY_PATH (or its backup when a save was cut between the two
 * renames). Called once at start. */
void history_load(void);
/* One ended transfer; the oldest entry leaves at DOWNLOAD_HISTORY_LIMIT. Saves the
 * file; false when it could not be saved (the entry stays in memory). */
bool history_add(const DownloadRequest *request, HistoryResult result, const char *reason, uint64_t bytes,
                 time_t at);
size_t history_count(void);
/* 0 = the newest entry; NULL past the end. */
const HistoryEntry *history_entry(size_t newest);
/* Y on the «Історія» tab: the entry `newest` goes; saves the file. */
bool history_remove(size_t newest);
/* «Очистити історію»: every entry goes and the file with them. */
bool history_clear(void);

/* The focused row of «Історія» (0 = the newest), kept inside the list. */
size_t history_focus(void);
void set_history_focus(size_t newest);

#endif
