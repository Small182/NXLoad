#define _GNU_SOURCE
#include "screen_library.h"

#include <stdio.h>
#include <string.h>

#include "catalog.h"
#include "language.h"
#include "novelty.h"
#include "settings.h"
#include "app/covers.h"
#include "app/favorites.h"
#include "app/grid.h"
#include "app/view.h"
#include "ui/draw.h"
#include "ui/header.h"
#include "ui/hints.h"
#include "ui/widgets.h"

static void draw_grid_cover(SDL_Texture *cover, int x, int y, int size) {
    int w, h;
    if (!cover || SDL_QueryTexture(cover, NULL, NULL, &w, &h) || w <= 0 || h <= 0) {
        rect(x, y, size, size, panel);
        return;
    }
    int edge = SDL_min(w, h);
    SDL_Rect src = {(w - edge) / 2, (h - edge) / 2, edge, edge};
    SDL_Rect dst = {x, y, size, size};
    SDL_RenderCopy(app.renderer, cover, &src, &dst);
}

void draw_library(void) {
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        int x = tab_left(i), width = tab_widths[i];
        bool active = current_genre_tab() == i;
        if (active) {
            rect(x, TAB_Y, width, TAB_HEIGHT, selected);
            rect(x, TAB_Y + TAB_HEIGHT - 3, width, 3, blue);
            if (app.genre_focus) rect(x, TAB_Y, 3, TAB_HEIGHT, blue);
        }
        const char *label = genre_tabs[i] == FAVORITES_TAB ? "Вибране" :
                            i ? genre_names[genre_tabs[i]] : "Усі";
        centered_text(app.normal, label,
                      x + 8, TAB_Y + 7, width - 16, active ? white : gray);
    }
    const SDL_Rect viewport = {0, GRID_VIEW_TOP, 1280, GRID_VIEW_BOTTOM - GRID_VIEW_TOP};
    SDL_RenderSetClipRect(app.renderer, &viewport);
    for (size_t i = grid_first(), end = grid_end(); i < end; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        bool active = i == app.game_index && !app.genre_focus && !app.top_focus;
        int size = active ? GRID_WIDTH : GRID_THUMB_SIZE;
        int inset = (GRID_WIDTH - size) / 2;
        int x = GRID_X + (int)(i % GRID_COLUMNS) * GRID_STEP_X + inset;
        int y = GRID_Y + (int)(i / GRID_COLUMNS) * GRID_STEP_Y - app.grid_scroll + inset;
        draw_grid_cover(cover_texture(entry_game(entry), entry->metadata), x, y, size);
        if (app.favorites_count) {
            char key[CATALOG_TEXT];
            make_favorite_key(key, entry_title(entry));
            if (favorite_index(key) < app.favorites_count) draw_favorite_star(x + 8, y + 8);
        }
        unsigned rating = entry->metadata ? entry->metadata->rating : 0;
        char score[12] = "—";
        if (rating) snprintf(score, sizeof(score), "%u.%u", rating / 10, rating % 10);
        int badge_x = x + size - 48, badge_y = y + size - 48;
        SDL_Color badge = panel;
        badge.a = 235;
        SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
        rect(badge_x, badge_y, 42, 42, badge);
        SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
        centered_text(app.small, score, badge_x, badge_y + 11, 42, rating ? white : gray);
        if (active) {
            SDL_SetRenderDrawColor(app.renderer, blue.r, blue.g, blue.b, blue.a);
            for (int i = 2; i <= 5; ++i) {
                SDL_Rect outline = {x - i, y - i, size + 2 * i, size + 2 * i};
                SDL_RenderDrawRect(app.renderer, &outline);
            }
        }
    }
    SDL_RenderSetClipRect(app.renderer, NULL);
    if (app.game_count) {
        const CatalogEntry *entry = &app.entries[app.rows[app.game_index]];
        text(app.normal, entry_title(entry), 40, 593, 905, white);
        text(app.small, app.cover_issue_until > SDL_GetTicks64() ?
             app.cover_issue : app.notice, 1000, 593, 240, blue);
    } else if (!app.index_busy) {
        text(app.normal, app.favorites_open ? "У вибраному немає ігор" :
             app.entry_count ? "Ігор за цими фільтрами не знайдено" : "Каталог порожній",
             48, 176, 790, gray);
    }
    char count[192];
    snprintf(count, sizeof(count), tr("Всього ігор: %zu"), app.entry_count);
    text(app.small, count, 40, 631, 300, gray);
    if (app.genre || app.favorites_open) {
        snprintf(count, sizeof(count), "%s: %zu", tr(app.favorites_open ? "Вибране" : genre_names[app.genre]), app.genre_count);
        text(app.small, count, 340, 631, 340, gray);
    }
    if (app.query[0]) {
        snprintf(count, sizeof(count), tr("Знайдено: %zu"), app.game_count);
        text(app.small, count, (app.genre || app.favorites_open) ? 700 : 340, 631, 230, gray);
    }
    right_text(app.small, sort_names[app.sort], 1000, 621, 240, blue);
}

void draw_filters(void) {
    rect(226, 165, 828, 360, panel);
    rect(226, 165, 828, 3, blue);
    text(app.large, "Сортування та жанри", 253, 190, 780, white);
    char line[192];
    snprintf(line, sizeof(line), tr("Порядок     ‹  %s  ›"), tr(sort_names[app.draft_sort]));
    row(0, app.filter_row, 253, 270, 774, line);
    snprintf(line, sizeof(line), tr("Жанр        ‹  %s  ›"), tr(genre_names[app.draft_genre]));
    row(1, app.filter_row, 253, 327, 774, line);
    draw_control_hints(app.small, "← / →  Змінити", 263, 417, 747, gray, false);
    draw_control_hints(app.small, "A  Застосувати", 263, 458, 386, blue, false);
    draw_control_hints(app.small, "B  Назад", 675, 458, 352, gray, false);
}
