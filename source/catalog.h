#ifndef CATALOG_H
#define CATALOG_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <time.h>
#include <curl/curl.h>
#include "fichier.h"

#define CATALOG_URL 512
#define CATALOG_TEXT 192
#define CATALOG_PAGE_GAMES 64
#define CATALOG_CAPACITY 16384
#define MERGED_CAPACITY (CATALOG_SOURCE_COUNT * CATALOG_CAPACITY)
#define CATALOG_MAX_PAGES 512
#define CATALOG_CACHE_TTL (24 * 60 * 60)
#define CATALOG_FILE_COUNT 24
#define CATALOG_SCREENSHOTS 32
#define PORT_DESCRIPTION_BYTES 3072

typedef enum { CATALOG_NSROMS, CATALOG_ROMSHQ, CATALOG_ROMSNS, CATALOG_SOURCE_COUNT } CatalogSource;
typedef enum { FILE_DLARCHIVE, FILE_ROMSHQ_SIGNED, FILE_DATANODES, FILE_1FICHIER } GameFileSource;

typedef struct {
    char title[CATALOG_TEXT];
    char page[CATALOG_URL];
    char cover[CATALOG_URL];
} Game;

typedef struct {
    const char *title, *eshop_icon, *cover, *nintendo_life;
    unsigned released, genres, rating;
} CatalogMetadata;

typedef struct {
    const Game *games[CATALOG_SOURCE_COUNT];
    const CatalogMetadata *metadata;
} CatalogEntry;

typedef struct {
    char title[CATALOG_TEXT];
    char id[DLARCHIVE_ID_CAPACITY];
    char url[CATALOG_URL];
    GameFileSource source;
    char size[32];
    uint64_t bytes; /* the probed size, 0 = unknown (R5: totals use known sizes only) */
    bool size_checked;
    unsigned char name_kind; /* DEF-30: the type the DLArchive file-info name gives
                              * (app/file_name.h enum file_kind), 0 = none */
} GameFile;

typedef struct {
    char title[CATALOG_TEXT];
    GameFile files[CATALOG_FILE_COUNT];
    size_t count;
    char screenshots[CATALOG_SCREENSHOTS][CATALOG_URL];
    size_t screenshot_count;
    char cover_url[CATALOG_URL];
} GameDetails;

typedef struct {
    Game game;
    CatalogSource source;
    atomic_bool cancel;
    long http;
    char error[CATALOG_TEXT];
    GameDetails details;
} CatalogJob;

typedef struct {
    long http;
    long verify;
    int curl;
} CatalogFetchStatus;

typedef struct {
    size_t count;
    time_t saved_at;
    Game games[CATALOG_CAPACITY];
} CatalogIndex;

typedef struct {
    CatalogIndex index;
    CatalogSource source;
    atomic_bool cancel;
    atomic_bool paused;
    atomic_size_t published;
    atomic_uint page;
    atomic_uint pages;
    bool complete;
    char error[CATALOG_TEXT];
} CatalogIndexJob;

bool catalog_can_probe_size(const GameFile *file);
/* The ROMsHQ file rows of a page's HTML (what load_details reads from the
 * «Download Links» section), for the unit tests (DEF-28). */
size_t catalog_read_romshq_html(const char *html, size_t size, GameDetails *details);
/* name gets the file name a DLArchive file-info answer carries (DEF-30), or
 * stays empty. */
void catalog_probe_size(GameFile *file, char name[CATALOG_TEXT], atomic_bool *cancel);
/* The file name in a DLArchive file-info answer ({"ok":true,"file":{"name":…}}),
 * for the type a title id in it gives. Pure; false when there is none. */
bool catalog_file_info_name(const char *body, size_t size, char *name, size_t capacity);
void catalog_request(CatalogJob *job);
bool romsns_is_homebrew_port(const Game *game);
bool catalog_read_romshq_media(const char *page, atomic_bool *cancel,
                               char description[PORT_DESCRIPTION_BYTES],
                               char screenshots[CATALOG_SCREENSHOTS][CATALOG_URL], size_t *count);
bool catalog_read_romsns_media(const char *page, atomic_bool *cancel,
                               char description[PORT_DESCRIPTION_BYTES],
                               char screenshots[CATALOG_SCREENSHOTS][CATALOG_URL], size_t *count);
void catalog_build_index(CatalogIndexJob *job);
bool catalog_read_cache(CatalogIndex *index, CatalogSource source);
unsigned char *catalog_fetch_cover(const char *url, atomic_bool *cancel, size_t *bytes);
unsigned char *catalog_fetch_cover_status(const char *url, atomic_bool *cancel, size_t *bytes,
                                          CatalogFetchStatus *status);
unsigned char *catalog_fetch_thumbnail(CURL *connection, const char *url, atomic_bool *cancel, size_t *bytes);
unsigned char *catalog_fetch_thumbnail_status(CURL *connection, const char *url,
                                              atomic_bool *cancel, size_t *bytes,
                                              CatalogFetchStatus *status);
unsigned char *catalog_fetch_document(const char *url, atomic_bool *cancel, size_t *bytes,
                                      CatalogFetchStatus *status);

#endif
