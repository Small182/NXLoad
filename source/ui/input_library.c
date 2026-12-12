#define _GNU_SOURCE
#include "input_library.h"

#include <string.h>

#include "ui/input.h"
#include "platform/keyboard.h"
#include "app/favorites.h"
#include "app/grid.h"
#include "app/view.h"
#include "app/game_page.h"
#include "app/update_flow.h"
#include "ui/screen_library.h"
#include "ui/input_settings.h"
#include "ui/input_dialogs.h"
#include "language.h"
#include "ui/toast.h"

static void select_genre(size_t genre) {
    app.favorites_open = genre == FAVORITES_TAB;
    app.genre = app.favorites_open ? 0 : genre;
    app.sort = app.genre_sort[app.genre];
    rebuild_view(NULL);
}

enum back_step library_back_step(void) {
    if (app.query[0]) return BACK_SEARCH;
    if (current_genre_tab() != 0) return BACK_GENRE;
    if (app.game_index || app.grid_scroll || app.genre_focus) return BACK_START;
    return BACK_EXIT;
}

static void next_genre_tab(bool right) {
    size_t current = current_genre_tab();
    size_t next = current == TAB_COUNT ? 0 : (current + (right ? 1 : TAB_COUNT - 1)) % TAB_COUNT;
    select_genre(genre_tabs[next]);
}

static void move_in_library(u64 buttons) {
    if (buttons & (HidNpadButton_L | HidNpadButton_R)) {
        next_genre_tab((buttons & HidNpadButton_R) != 0);
        return;
    }
    /* An empty grid leaves the focus on the tab row: ← / → move it there. */
    if (app.genre_focus || !app.game_count) {
        if (buttons & (left_buttons | right_buttons)) next_genre_tab((buttons & right_buttons) != 0);
        /* The header takes no focus: Up stays on the genre row. */
        if (buttons & (down_buttons | HidNpadButton_A)) app.genre_focus = false;
        return;
    }
    /* R9-d: Up on the first row wraps to the last row, same column (the
     * last cover when that row is shorter); Down on the last row wraps to
     * the first. The hold repeat stops at the edge. Up never enters the
     * genre tabs (only an empty grid leaves the focus there). */
    size_t index = app.game_index, last_row = (app.game_count - 1) / GRID_COLUMNS;
    if (buttons & up_buttons) {
        if (index >= GRID_COLUMNS) index -= GRID_COLUMNS;
        else if (!held_repeat()) index = SDL_min(last_row * GRID_COLUMNS + index % GRID_COLUMNS, app.game_count - 1);
    } else if (buttons & down_buttons) {
        if (index / GRID_COLUMNS < last_row) index = SDL_min(index + GRID_COLUMNS, app.game_count - 1);
        else if (!held_repeat()) index %= GRID_COLUMNS;
    } else if ((buttons & left_buttons) && index % GRID_COLUMNS) --index;
    else if ((buttons & right_buttons) && index % GRID_COLUMNS < GRID_COLUMNS - 1 &&
             index + 1 < app.game_count) ++index;
    if (index != app.game_index) {
        app.game_index = index;
        app.prefetch_at = 0;
        int row_y = (int)(index / GRID_COLUMNS) * GRID_STEP_Y;
        app.grid_scroll = clamp_grid_scroll(SDL_clamp(app.grid_scroll,
            row_y - (GRID_ROWS - 1) * GRID_STEP_Y, row_y));
    }
}

void input_filters(u64 buttons) {
    app.filter_row = move(app.filter_row, 2, buttons);
    if (buttons & (left_buttons | right_buttons)) {
        bool next = (buttons & right_buttons) != 0;
        if (!app.filter_row) {
            app.draft_sort = (app.draft_sort + (next ? 1 : SORT_COUNT - 1)) % SORT_COUNT;
            app.filter_sort_changed = true;
        } else {
            app.draft_genre = (app.draft_genre + (next ? 1 : GENRE_COUNT - 1)) % GENRE_COUNT;
            if (!app.filter_sort_changed) app.draft_sort = app.genre_sort[app.draft_genre];
        }
    }
    if (buttons & HidNpadButton_A) {
        char keep[CATALOG_URL] = "";
        if (app.game_count && app.genre == app.draft_genre)
            strcpy(keep, game_at(app.game_index)->page);
        app.sort = app.draft_sort;
        if (app.draft_genre != app.genre) app.favorites_open = false;
        app.genre = app.draft_genre;
        app.genre_sort[app.genre] = app.sort;
        rebuild_view(keep[0] ? keep : NULL);
        app.filters_open = false;
    } else if (buttons & (HidNpadButton_B | HidNpadButton_ZL)) {
        app.filters_open = false;
    }
}

/* Opens the game page of one catalogue entry, from the grid or from a failed
 * queue item (R5b «Інше джерело»). */
void open_game(const CatalogEntry *entry) {
    app.active_game = *entry_game(entry);
    app.active_metadata = entry->metadata;
    memset(app.game_sources, 0, sizeof(app.game_sources));
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        if (entry->games[source]) app.game_sources[source] = *entry->games[source];
    // Determine exclusivity from merged catalog membership, BEFORE
    // optional ROMsHQ URL guesses are introduced below.
    app.romsns_only = entry->games[CATALOG_ROMSNS] &&
                      !entry->games[CATALOG_NSROMS] &&
                      !entry->games[CATALOG_ROMSHQ];
    app.romshq_catalog_match = entry->games[CATALOG_ROMSHQ] != NULL;
    app.show_original = false;
    app.port_description[0] = 0;
    memset(&app.details, 0, sizeof(app.details));
    memset(&app.metadata, 0, sizeof(app.metadata));
    memset(&app.gallery, 0, sizeof(app.gallery));
    memset(&app.trailers, 0, sizeof(app.trailers));
    app.trailer_requested = false;
    read_game_metadata(&app.metadata, app.active_game.title, entry_title(entry));
    if (!app.game_sources[CATALOG_ROMSHQ].page[0] &&
        (app.active_metadata || app.metadata.title[0]))
        guess_romshq_page(&app.game_sources[CATALOG_ROMSHQ], app.metadata.title[0] ?
                              app.metadata.title : entry_title(entry));
    app.gallery_requested = false;
    update_description();
    memset(app.files_loaded, 0, sizeof(app.files_loaded));
    memset(app.file_errors, 0, sizeof(app.file_errors));
    make_favorite_key(app.favorite_key, entry_title(entry));
    app.file_index = 0;
    app.file_scroll = 0;
    app.screenshot_index = 0;
    app.game_layer = false;
    app.game_focus_moved = false;
    memset(app.game_marked, 0, sizeof(app.game_marked));
    app.game_card = 0;
    app.game_layer_index = 0;
    app.screen = GAME;
    memset(&app.game_want, 0, sizeof(app.game_want));
}

void input_library(u64 buttons) {
    if (buttons & HidNpadButton_ZL) {
        app.draft_sort = app.sort;
        app.draft_genre = app.genre;
        app.filter_row = 0;
        app.filter_sort_changed = false;
        app.filters_open = true;
        return;
    }
    /* B climbs: search cleared → genre cleared → first game → M1. */
    if (buttons & HidNpadButton_B) {
        switch (library_back_step()) {
        case BACK_SEARCH:
            app.query[0] = 0;
            rebuild_view(NULL);
            break;
        case BACK_GENRE: select_genre(genre_tabs[0]); break;
        case BACK_START:
            app.game_index = 0;
            app.grid_scroll = 0;
            app.prefetch_at = 0;
            break;
        case BACK_EXIT: ask_exit(); break;
        }
        app.genre_focus = false;
        return;
    }
    if ((buttons & HidNpadButton_Y) && app.game_count && !app.genre_focus) {
        const CatalogEntry *entry = &app.entries[app.rows[app.game_index]];
        char keep[CATALOG_URL];
        strcpy(keep, entry_game(entry)->page);
        if (set_favorite(entry_title(entry))) {
            char key[CATALOG_TEXT];
            make_favorite_key(key, entry_title(entry));
            bool added = favorite_index(key) < app.favorites_count;
            if (app.favorites_open) rebuild_view(keep);
            app.notice[0] = 0;
            toast_show(TOAST_SUCCESS, tr(added ? "Додано у вибране" : "Прибрано з вибраного"), NULL, NULL);
        } else strcpy(app.notice, "Не вдалося зберегти «Вибране»");
        return;
    }
    bool was_genre_focus = app.genre_focus;
    move_in_library(buttons);
    if ((buttons & HidNpadButton_X) &&
               keyboard(app.query, sizeof(app.query), "Пошук ігор", "Введи назву гри", "Пошук")) {
        rebuild_view(NULL);
    } else if ((buttons & HidNpadButton_A) && !was_genre_focus && !app.genre_focus) {
        if (app.game_count) {
            open_game(&app.entries[app.rows[app.game_index]]);
        }
    }
}
