#define _GNU_SOURCE
#include "game_files.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>

#include "app/units.h"

enum file_kind game_file_kind(const GameFile *file, FileName *name) {
    FileName local;
    if (!name) name = &local;
    parse_file_name(file->title, name);
    /* The catalog strips ".nsp" from link texts (catalog.c strip_nsp_suffix):
     * "Game [0100…000][v0]" is read as the NSP it names. */
    if (!name->format[0] && strlen(file->title) + 5 <= sizeof(file->title)) {
        char nsp[sizeof(file->title) + 4];
        snprintf(nsp, sizeof(nsp), "%s.nsp", file->title);
        parse_file_name(nsp, name);
        if (name->kind == FILE_KIND_NONE) parse_file_name(file->title, name);
    }
    if (name->kind == FILE_KIND_BASE || name->kind == FILE_KIND_UPDATE || name->kind == FILE_KIND_DLC)
        return name->kind;
    /* DEF-30 (a): the name the DLArchive file-info answer gave. */
    if (file->name_kind == FILE_KIND_BASE || file->name_kind == FILE_KIND_UPDATE || file->name_kind == FILE_KIND_DLC)
        return (enum file_kind)file->name_kind;
    if (!strcmp(file->title, "Базова гра")) return FILE_KIND_BASE;
    if (!strcmp(file->title, "Оновлення")) return FILE_KIND_UPDATE;
    if (!strcmp(file->title, "DLC")) return FILE_KIND_DLC;
    /* DEF-30 (b): the ROMsNS heading or the NSRoms link text names it. */
    return file->source == FILE_DLARCHIVE ? game_file_kind_from_words(file->title) : FILE_KIND_NONE;
}

enum file_kind game_file_kind_from_words(const char *text) {
    enum file_kind found = FILE_KIND_NONE;
    while (text && *text) {
        while (*text && !isalnum((unsigned char)*text)) ++text;
        size_t n = 0;
        while (isalnum((unsigned char)text[n])) ++n;
        enum file_kind kind = FILE_KIND_NONE;
        if (n == 4 && !strncasecmp(text, "base", 4)) kind = FILE_KIND_BASE;
        else if ((n == 6 && !strncasecmp(text, "update", 6)) || (n == 3 && !strncasecmp(text, "upd", 3)))
            kind = FILE_KIND_UPDATE;
        else if (n == 3 && !strncasecmp(text, "dlc", 3)) kind = FILE_KIND_DLC;
        /* Two different words («Base + Update») name a bundle: no type. */
        if (kind != FILE_KIND_NONE) {
            if (found != FILE_KIND_NONE && found != kind) return FILE_KIND_NONE;
            found = kind;
        }
        text += n;
    }
    return found;
}

static void build_card(const GameSourceInput *in, GameCard *card) {
    memset(card, 0, sizeof(*card));
    if (!in->enabled) { card->state = GAME_CARD_DISABLED; return; }
    if (!in->in_catalog) { card->state = GAME_CARD_NOT_IN_CATALOG; return; }
    if (!in->count) {
        card->state = !in->loaded ? GAME_CARD_LOADING :
                      in->error && in->error[0] ? GAME_CARD_ERROR : GAME_CARD_NO_FILES;
        return;
    }
    card->state = GAME_CARD_READY;
    card->file_count = in->count;
    for (size_t i = 0; i < in->count; ++i) {
        const GameFile *file = &in->files[i];
        FileName name;
        enum file_kind kind = game_file_kind(file, &name);
        /* DEF-29: a file the size request never measured (a ROMsHQ signed
         * button cannot be probed) counts with the page's own size string,
         * marked «≈»; file->bytes stays what was measured. */
        uint64_t bytes = file->bytes;
        bool about = false;
        if (!bytes && page_size_bytes(file->size, &bytes, NULL)) about = true;
        card->total_bytes += bytes;
        if (!file->bytes) card->total_partial = true;
        if (in->marked && in->marked[i]) ++card->marked;
        if (kind == FILE_KIND_BASE) {
            if (!card->base_bytes) {
                card->base_bytes = bytes;
                card->base_about = about;
            }
            card->slot[GAME_SLOT_BASE] = true;
        } else if (kind == FILE_KIND_UPDATE) {
            /* The first update in page order, its size and version together:
             * which one is newest is not decided yet (README §2.4, DEC-5 №4). */
            if (!card->slot[GAME_SLOT_UPDATE]) {
                card->update_bytes = bytes;
                card->update_about = about;
                snprintf(card->update_version, sizeof(card->update_version), "%s", name.version);
                snprintf(card->update_display, sizeof(card->update_display), "%s", name.display);
            }
            card->slot[GAME_SLOT_UPDATE] = true;
        } else if (kind == FILE_KIND_DLC) {
            card->slot[GAME_SLOT_DLC] = true;
            ++card->dlc_count;
        }
    }
}

size_t game_files_build(const GameSourceInput input[CATALOG_SOURCE_COUNT],
                        GameCard cards[CATALOG_SOURCE_COUNT],
                        GameRow rows[GAME_ROW_CAPACITY]) {
    size_t count = 0;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) {
        build_card(&input[s], &cards[s]);
        if (cards[s].state != GAME_CARD_READY) continue;
        size_t files = input[s].count > CATALOG_FILE_COUNT ? CATALOG_FILE_COUNT : input[s].count;
        if (files >= 2) rows[count++] = (GameRow){(CatalogSource)s, -1, FILE_KIND_NONE};
        for (size_t i = 0; i < files; ++i)
            rows[count++] = (GameRow){(CatalogSource)s, (int)i, game_file_kind(&input[s].files[i], NULL)};
    }
    return count;
}

int game_files_first_row(const GameRow rows[], size_t count, CatalogSource source) {
    for (size_t i = 0; i < count; ++i)
        if (rows[i].source == source) return (int)i;
    return -1;
}

static unsigned type_count(const GameCard *card) {
    return (unsigned)card->slot[GAME_SLOT_BASE] + card->slot[GAME_SLOT_UPDATE] + card->slot[GAME_SLOT_DLC];
}

int game_files_focus(const GameCard cards[CATALOG_SOURCE_COUNT],
                     const GameRow rows[], size_t count, bool *settled) {
    bool loading = false;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        if (cards[s].state == GAME_CARD_LOADING) loading = true;
    if (settled) *settled = !loading;
    if (!count) return -1;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        if (cards[s].state == GAME_CARD_READY && type_count(&cards[s]) == GAME_SLOT_COUNT)
            return game_files_first_row(rows, count, (CatalogSource)s);
    unsigned best = 0;
    int row = -1;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) {
        int first = game_files_first_row(rows, count, (CatalogSource)s);
        if (first < 0) continue;
        unsigned types = type_count(&cards[s]);
        if (row < 0 || types > best) { best = types; row = first; }
    }
    return row;
}
