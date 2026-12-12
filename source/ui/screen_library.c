#define _GNU_SOURCE
#include "screen_library.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "catalog.h"
#include "language.h"
#include "novelty.h"
#include "settings.h"
#include "app/covers.h"
#include "app/favorites.h"
#include "app/grid.h"
#include "app/view.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/header.h"
#include "ui/hints.h"
#include "ui/layout.h"
#include "ui/panel.h"
#include "ui/parts.h"
#include "ui/widgets.h"

/* A tile without a cover (none yet, or none at all): the surface with the
 * game's name in the middle, so the grid never shows a blank square. */
static void draw_grid_cover(SDL_Texture *cover, const char *title, int x, int y, int size) {
    int w, h;
    if (!cover || SDL_QueryTexture(cover, NULL, NULL, &w, &h) || w <= 0 || h <= 0) {
        rect(x, y, size, size, theme.surface);
        ring(x, y, size, size, 0, 1, theme.separator);
        centered_text(app.small, title, x + 10, y + size / 2 - 22, size - 20, theme.text2);
        return;
    }
    int edge = SDL_min(w, h);
    SDL_Rect src = {(w - edge) / 2, (h - edge) / 2, edge, edge};
    SDL_Rect dst = {x, y, size, size};
    SDL_RenderCopy(app.renderer, cover, &src, &dst);
}

/* cURL could not resolve or reach the host (6, 7): the console has no
 * network, not a host that fails. The notice is «Сторінка N · cURL C». */
static bool notice_offline(const char *notice) {
    const char *code = strstr(notice, "cURL ");
    if (!code) return false;
    int value = atoi(code + 5);
    return value == 6 || value == 7;
}

static bool notice_failed(const char *notice) {
    return notice[0] && strcmp(notice, "Каталог завантажився. Кеш на microSD недоступний.");
}

/* Every enabled catalogue failed for want of a network. */
static bool catalogs_offline(void) {
    bool any = false;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        if (!app.settings.source_enabled[source]) continue;
        if (!notice_offline(app.index_notice[source])) return false;
        any = true;
    }
    return any;
}

bool library_banner(char *out, size_t size, SDL_Color *ink) {
    *ink = theme.accent;
    if (app.index_busy) {
        unsigned page = atomic_load(&app.index_job.page), pages = atomic_load(&app.index_job.pages);
        /* Page 0: the job waits (a game downloads, jobs.c pump_index). */
        if (pages) snprintf(out, size, tr("Оновлюємо каталоги · %u / %u"), page, pages);
        else if (page) snprintf(out, size, tr("Оновлюємо каталоги · %u"), page);
        else snprintf(out, size, "%s", tr("Оновлюємо каталоги"));
        return true;
    }
    if (catalogs_offline()) {
        if (!app.entry_count) return false; /* the grid says it, full size */
        snprintf(out, size, "%s", tr("Немає мережі · каталог з кешу"));
        *ink = theme.text2;
        return true;
    }
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        if (app.settings.source_enabled[source] && notice_failed(app.index_notice[source])) {
            snprintf(out, size, tr("Каталог з кешу · %s не відповідає"), source_name(source));
            *ink = theme.text2;
            return true;
        }
    if (update_known()) {
        snprintf(out, size, tr("Вийшла версія %s · + Опції → Оновити"), app.update_check.build.version);
        return true;
    }
    return false;
}

static const char *const sort_chips[] = {
    "Сортування: за рейтингом", "Сортування: за алфавітом", "Сортування: за датою виходу",
    "Сортування: за новизною"
};

/* A chip: a capsule with its label and, when B can take it off, a ✕ drawn
 * as two lines (the fonts have no such glyph). Returns its width. */
static int draw_chip(int x, const char *label, bool removable, int max_w) {
    const char *shown = tr(label);
    int text_w = SDL_min(width_of(app.small, shown), max_w - 32 - (removable ? 24 : 0)), w = text_w + 32 + (removable ? 24 : 0);
    round_rect(x, CHIP_Y, w, CHIP_HEIGHT, CHIP_HEIGHT / 2, theme.surface);
    layout_box("chip@f", x, CHIP_Y, w, CHIP_HEIGHT);
    text(app.small, shown, x + 16, CHIP_Y + (CHIP_HEIGHT - TTF_FontHeight(app.small)) / 2, text_w + 2, theme.text);
    if (removable) {
        int cx = x + 16 + text_w + 14, cy = CHIP_Y + CHIP_HEIGHT / 2;
        SDL_SetRenderDrawColor(app.renderer, theme.text2.r, theme.text2.g, theme.text2.b, theme.text2.a);
        for (int d = 0; d < 2; ++d) {
            SDL_RenderDrawLine(app.renderer, cx - 5 + d, cy - 5, cx + 5 + d, cy + 5);
            SDL_RenderDrawLine(app.renderer, cx - 5 + d, cy + 5, cx + 5 + d, cy - 5);
        }
    }
    return w;
}

static void draw_chips(void) {
    char label[CATALOG_TEXT + 32];
    int x = 40;
    if (app.query[0]) {
        snprintf(label, sizeof(label), tr("Пошук: %s"), app.query);
        x += draw_chip(x, label, true, 360) + 12;
    }
    if (app.genre && !app.favorites_open) {
        snprintf(label, sizeof(label), tr("Жанр: %s"), tr(genre_names[app.genre]));
        x += draw_chip(x, label, true, 300) + 12;
    }
    draw_chip(x, sort_chips[app.sort], false, 300);
    /* The banner took the counter's place in the header: it stands here. */
    char banner[8];
    SDL_Color ink;
    if (app.game_count && library_banner(banner, sizeof(banner), &ink)) {
        snprintf(label, sizeof(label), "%zu / %zu", app.game_index + 1, app.game_count);
        right_text(app.small, label, 940, CHIP_Y + (CHIP_HEIGHT - TTF_FontHeight(app.small)) / 2, 300, theme.text2);
    }
}

/* The grid has nothing to show: say why and what helps, in its middle. */
static void draw_empty(void) {
    char line[CATALOG_TEXT + 64];
    const char *hints = NULL;
    if (app.index_busy) return;
    if (app.query[0]) {
        snprintf(line, sizeof(line), tr("За запитом \"%s\" нічого немає"), app.query);
        hints = "X  Шукати інакше  B  Скинути";
    } else if (app.favorites_open) {
        snprintf(line, sizeof(line), "%s", tr(app.favorites_count ? "У вибраному немає ігор" :
                                                "Тут будуть ігри, які ти позначиш Y"));
    } else if (!app.entry_count && catalogs_offline()) {
        snprintf(line, sizeof(line), "%s", tr("Немає мережі. Каталог з'явиться, коли консоль підключиться"));
        hints = "+  Опції";
    } else {
        snprintf(line, sizeof(line), "%s", tr(app.entry_count ? "Ігор за цими фільтрами не знайдено" :
                                                "Каталог порожній"));
    }
    centered_text(app.normal, line, 40, 360, 1200, theme.text2);
    if (hints) draw_control_hints(app.small, hints, 40, 404, 1200, theme.text2, HINTS_CENTER);
}

void draw_library(void) {
    draw_hint_glyph("L", 40 + hint_glyph_width("L"), TAB_Y + 5, theme.text2);
    layout_box("glyph@f", 40, TAB_Y + 5, hint_glyph_width("L"), 30);
    for (size_t i = 0; i < TAB_COUNT; ++i) {
        int x = tab_left(i), width = tab_widths[i];
        layout_box("tab@f", x, TAB_Y, width, TAB_HEIGHT);
        bool active = current_genre_tab() == i;
        if (active) {
            /* Selected tab: the bar. With the focus on the tabs, or no game to
             * focus (an empty grid), it also gets the ring. */
            if (app.genre_focus || !app.game_count) focus_box(x, TAB_Y, width, TAB_HEIGHT);
            rect(x, TAB_Y + TAB_HEIGHT - 3, width, 3, theme.accent);
        }
        const char *label = genre_tabs[i] == FAVORITES_TAB ? "Вибране" :
                            i ? genre_names[genre_tabs[i]] : "Усі";
        centered_text(app.normal, label,
                      x + 8, TAB_Y + 7, width - 16, active ? theme.text : theme.text2);
    }
    draw_hint_glyph("R", 1240, TAB_Y + 5, theme.text2);
    draw_chips();
    const SDL_Rect viewport = {0, GRID_VIEW_TOP, 1280, GRID_VIEW_BOTTOM - GRID_VIEW_TOP};
    SDL_RenderSetClipRect(app.renderer, &viewport);
    const char point = language_english() ? '.' : ',';
    for (size_t i = grid_first(), end = grid_end(); i < end; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        bool active = i == app.game_index && !app.genre_focus;
        const int size = GRID_WIDTH;
        int x = GRID_X + (int)(i % GRID_COLUMNS) * GRID_STEP_X;
        int y = GRID_Y + (int)(i / GRID_COLUMNS) * GRID_STEP_Y - app.grid_scroll;
        SDL_Texture *cover = cover_peek(entry_game(entry), entry->metadata);
        draw_grid_cover(cover, entry_title(entry), x, y, size);
        layout_box("tile", x, y, size, size);
        if (app.favorites_count) {
            char key[CATALOG_TEXT];
            make_favorite_key(key, entry_title(entry));
            if (favorite_index(key) < app.favorites_count) draw_favorite_star(x + 8, y + 8);
        }
        unsigned rating = entry->metadata ? entry->metadata->rating : 0;
        if (rating || cover) {
            char score[12] = "—";
            if (rating) snprintf(score, sizeof(score), "%u%c%u", rating / 10, point, rating % 10);
            int badge_x = x + size - 48, badge_y = y + size - 48;
            SDL_Color badge = theme.surface;
            badge.a = 235;
            SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
            rect(badge_x, badge_y, 42, 42, badge);
            SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_NONE);
            centered_text(app.small, score, badge_x, badge_y + 11, 42, rating ? theme.text : theme.text2);
        }
        if (active) focus_ring(x, y, size, size, 0);
    }
    SDL_RenderSetClipRect(app.renderer, NULL);
    if (app.game_count) {
        const CatalogEntry *entry = &app.entries[app.rows[app.game_index]];
        text(app.normal, entry_title(entry), 40, 604, 905, theme.text);
        text(app.small, app.cover_issue_until > SDL_GetTicks64() ?
             app.cover_issue : app.notice, 960, 608, 280, theme.accent);
    } else {
        draw_empty();
    }
}

void draw_filters(void) {
    /* GRID-1: the M7 dialogs' columns, 244..1036, and their inset. */
    enum { FX = 244, FW = 792, FPAD = LAYOUT_INSET_DIALOG };
    rect(FX, 165, FW, 360, theme.surface);
    layout_box("dialog", FX, 165, FW, 360);
    rect(FX, 165, FW, 3, theme.accent);
    text(app.large, "Сортування та жанри", FX + FPAD, 190, FW - 2 * FPAD, theme.text);
    char line[192];
    snprintf(line, sizeof(line), tr("Порядок     ‹  %s  ›"), tr(sort_names[app.draft_sort]));
    row(0, app.filter_row, FX + FPAD, 270, FW - 2 * FPAD, line);
    snprintf(line, sizeof(line), tr("Жанр        ‹  %s  ›"), tr(genre_names[app.draft_genre]));
    row(1, app.filter_row, FX + FPAD, 327, FW - 2 * FPAD, line);
    draw_control_hints(app.small, "← / →  Змінити", FX + FPAD + 10, 417, FW - 2 * FPAD - 20, theme.text2, false);
    draw_control_hints(app.small, "A  Застосувати", FX + FPAD + 10, 458, 386, theme.text, false);
    draw_control_hints(app.small, "B  Назад", FX + FW - FPAD - 10 - 316, 458, 316, theme.text2, false);
}
