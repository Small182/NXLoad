#define _GNU_SOURCE
#include "view.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#include "app/favorites.h"
#include "app/grid.h"

const char *const genre_names[GENRE_COUNT] = {
    "Усі жанри", "Екшн", "Пригоди", "Аркада", "Настільні", "Освітні", "Файтинг",
    "Шутер від першої особи", "Музика", "Для вечірок", "Платформер", "Головоломки",
    "Гонки", "RPG", "Шутер", "Симуляція", "Спорт", "Стратегії", "Інше", "Порти",
};

const char *source_name(CatalogSource source) {
    static const char *const names[CATALOG_SOURCE_COUNT] = {"NSRoms", "ROMsHQ", "ROMsNS"};
    return names[source];
}

const Game *entry_game(const CatalogEntry *entry) {
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        if (entry->games[source]) return entry->games[source];
    return NULL;
}

const Game *game_at(size_t row) {
    return entry_game(&app.entries[app.rows[row]]);
}

const char *entry_title(const CatalogEntry *entry) {
    return entry->metadata ? entry->metadata->title : entry_game(entry)->title;
}

static bool match_query(const CatalogEntry *entry) {
    const char *query = app.query;
    while (*query) {
        while (isspace((unsigned char)*query)) ++query;
        if (!*query) break;
        const char *start = query;
        while (*query && !isspace((unsigned char)*query)) ++query;
        char token[sizeof(app.query)];
        size_t n = (size_t)(query - start);
        memcpy(token, start, n);
        token[n] = 0;
        if (strcasestr(entry_title(entry), token)) continue;
        bool found = false;
        for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
            const Game *game = entry->games[source];
            if (game && (strcasestr(game->title, token) || strcasestr(game->page, token))) found = true;
        }
        if (!found) return false;
    }
    return true;
}

static int compare_rows(const void *left, const void *right) {
    const size_t index_a = *(const size_t *)left;
    const size_t index_b = *(const size_t *)right;
    const CatalogEntry *a = &app.entries[index_a];
    const CatalogEntry *b = &app.entries[index_b];
    if (app.sort == SORT_ADDED) {
        uint64_t first = app.novelty_scores[index_a];
        uint64_t second = app.novelty_scores[index_b];
        if (first != second) return first > second ? -1 : 1;
    } else if (app.sort != SORT_NAME) {
        const CatalogMetadata empty = {0};
        const CatalogMetadata *x = a->metadata ? a->metadata : &empty;
        const CatalogMetadata *y = b->metadata ? b->metadata : &empty;
        unsigned first = app.sort == SORT_RELEASE ? x->released : x->rating;
        unsigned second = app.sort == SORT_RELEASE ? y->released : y->rating;
        if (first != second) return first > second ? -1 : 1;
    }
    int order = strcasecmp(entry_title(a), entry_title(b));
    return order ? order : strcmp(entry_game(a)->page, entry_game(b)->page);
}

static bool matches_genre(const CatalogEntry *entry, size_t genre) {
    if (!genre) return true;
    if (genre == PORTS_GENRE) return romsns_is_homebrew_port(entry->games[CATALOG_ROMSNS]);
    return entry->metadata && (entry->metadata->genres & (1u << (genre - 1)));
}

void rebuild_view(const char *keep) {
    size_t old_index = app.game_index;
    int old_scroll = app.grid_scroll;
    app.prefetch_at = 0;
    app.grid_scroll = 0;
    app.game_count = 0;
    app.genre_count = 0;
    app.game_index = 0;
    for (size_t i = 0; i < app.entry_count; ++i) {
        const CatalogEntry *entry = &app.entries[i];
        if (!matches_genre(entry, app.genre)) continue;
        if (app.favorites_open) {
            char key[CATALOG_TEXT];
            make_favorite_key(key, entry_title(entry));
            if (favorite_index(key) == app.favorites_count) continue;
        }
        ++app.genre_count;
        if (!match_query(entry)) continue;
        app.rows[app.game_count++] = i;
    }
    qsort(app.rows, app.game_count, sizeof(app.rows[0]), compare_rows);
    if (!keep || !app.game_count) return;
    app.game_index = SDL_min(old_index, app.game_count - 1);
    for (size_t i = 0; i < app.game_count; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        bool matches = false;
        for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
            const Game *game = entry->games[source];
            if (game && !strcmp(game->page, keep)) matches = true;
        }
        if (matches) {
            app.game_index = i;
            break;
        }
    }
    int row_shift = (int)(app.game_index / GRID_COLUMNS) - (int)(old_index / GRID_COLUMNS);
    app.grid_scroll = clamp_grid_scroll(old_scroll + row_shift * GRID_STEP_Y);
}
