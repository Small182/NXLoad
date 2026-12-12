#ifndef NXLOAD_APP_GAME_FILES_H
#define NXLOAD_APP_GAME_FILES_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "app/file_name.h"
#include "catalog.h"

/* The game page as data (design README §2.4, R5): one card per source with
 * its Base / Update / DLC slots and status, and the file rows under it. A
 * pure function of what the catalog gave: no SDL, no globals, no network. A
 * file is typed, in this order, by a title id in its name (parse_file_name),
 * by a title id in the name the DLArchive file-info answer gave (name_kind,
 * DEF-30), by the ROMsHQ labels «Базова гра» / «Оновлення» / «DLC», and for
 * DLArchive files (NSRoms, ROMsNS) by one whole word in the link text or
 * heading: «base», «update»/«upd», «dlc» (case ignored; two different words
 * give none). Anything else is a neutral «Файл» and fills no slot. */

typedef enum {
    GAME_CARD_LOADING,      /* the page or its files are still being read */
    GAME_CARD_READY,        /* files are listed */
    GAME_CARD_NO_FILES,     /* the page was read and holds no file */
    GAME_CARD_NOT_IN_CATALOG,
    GAME_CARD_ERROR,        /* the page could not be read */
    GAME_CARD_DISABLED,     /* the catalog is off in the settings */
} GameCardState;

enum { GAME_SLOT_BASE, GAME_SLOT_UPDATE, GAME_SLOT_DLC, GAME_SLOT_COUNT };

/* What the page knows about one source, filled by the caller. */
typedef struct {
    bool enabled;           /* settings */
    bool in_catalog;        /* the game has a page in this catalog */
    bool loaded;            /* the page was read (with or without an error) */
    const char *error;      /* non-empty: the page could not be read */
    const GameFile *files;
    size_t count;
    const bool *marked;     /* per file, may be NULL */
} GameSourceInput;

typedef struct {
    GameCardState state;
    bool slot[GAME_SLOT_COUNT];
    uint64_t base_bytes;            /* first base file with a known size, 0 = unknown */
    bool base_about;                /* that size is the page's string (DEF-29): «≈» */
    char update_version[24];        /* "v…" of the first update in page order, or empty */
    char update_display[16];        /* its "1.3.0" if the name gives it */
    uint64_t update_bytes;          /* the first update's size, 0 = unknown */
    bool update_about;              /* that size is the page's string (DEF-29): «≈» */
    size_t dlc_count;
    size_t file_count;
    uint64_t total_bytes;           /* measured sizes, else the page's (DEF-29) */
    bool total_partial;             /* some size is the page's or unknown: draw «≈» */
    size_t marked;
} GameCard;

typedef struct {
    CatalogSource source;
    int file;                       /* index into that source's files; -1 = «Усе з <src>» */
    enum file_kind kind;            /* NONE for «Файл» and for «Усе з» */
} GameRow;

#define GAME_ROW_CAPACITY (CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 1))

/* The type of one file: its name first, then the ROMsHQ labels. Archives and
 * names that say nothing are FILE_KIND_NONE. `name` may be NULL. */
/* DEF-30 (b): one whole word of text, case ignored: «base», «update» or
 * «upd», «dlc»; none, or two different ones, give FILE_KIND_NONE. */
enum file_kind game_file_kind_from_words(const char *text);
enum file_kind game_file_kind(const GameFile *file, FileName *name);

/* Cards for every source (always all three) and the rows of the sources with
 * files, in source order: «Усе з <src>» when a source has two files or more,
 * then its files in page order. Returns the number of rows. */
size_t game_files_build(const GameSourceInput input[CATALOG_SOURCE_COUNT],
                        GameCard cards[CATALOG_SOURCE_COUNT],
                        GameRow rows[GAME_ROW_CAPACITY]);

/* The row focused when the page opens: «Усе з» (or the only file) of the first
 * source, in order NSRoms → ROMsHQ → ROMsNS, that has all three types; else
 * the first row of the source with the most types; else the first row.
 * -1 without rows. `settled` is false while a source is still loading, so the
 * caller may move focus once more when everything has arrived. */
int game_files_focus(const GameCard cards[CATALOG_SOURCE_COUNT],
                     const GameRow rows[], size_t count, bool *settled);

/* The first row of a source, or -1. */
int game_files_first_row(const GameRow rows[], size_t count, CatalogSource source);

#endif
