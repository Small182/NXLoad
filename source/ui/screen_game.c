#define _GNU_SOURCE
#include "screen_game.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "catalog.h"
#include "language.h"
#include "trailers.h"
#include "app/covers.h"
#include "app/favorites.h"
#include "app/game_page.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/widgets.h"
#include "ui/toast.h"

static void fit_cover(SDL_Texture *texture, int x, int y, int width, int height) {
    int w, h;
    if (!texture || SDL_QueryTexture(texture, NULL, NULL, &w, &h) || w <= 0 || h <= 0) return;
    double scale = SDL_min((double)width / w, (double)height / h);
    int dw = SDL_max(1, (int)(w * scale)), dh = SDL_max(1, (int)(h * scale));
    SDL_Rect dst = { x + (width - dw) / 2, y + (height - dh) / 2, dw, dh };
    SDL_RenderCopy(app.renderer, texture, NULL, &dst);
}

static void draw_cover(void) {
    rect(56, 127, 308, 308, theme.background);
    SDL_Texture *cover = cover_peek(&app.active_game, app.active_metadata);
    fit_cover(cover, 56, 127, 308, 308);
    if (favorite_index(app.favorite_key) < app.favorites_count) draw_favorite_star(64, 135);
    unsigned rating = app.active_metadata ? app.active_metadata->rating : 0;
    char score[48] = "Рейтинг · —";
    if (rating) snprintf(score, sizeof(score), tr("Рейтинг · %u.%u / 10"), rating / 10, rating % 10);
    text(app.small, score, 65, 460, 293, theme.accent);
    char release[48];
    unsigned date = app.active_metadata ? app.active_metadata->released : 0;
    if (app.metadata.released[0])
        snprintf(release, sizeof(release), tr("Дата виходу · %s"), app.metadata.released);
    else if (date)
        snprintf(release, sizeof(release), tr("Дата виходу · %04u-%02u-%02u"),
                 date / 10000, date / 100 % 100, date % 100);
    else strcpy(release, "Дата виходу · —");
    text(app.small, release, 65, 493, 293, theme.text2);
    char studio[CATALOG_TEXT + 32];
    bool show_publisher = !app.metadata.developer[0] && app.metadata.publisher[0];
    const char *name = show_publisher ? app.metadata.publisher : app.metadata.developer;
    snprintf(studio, sizeof(studio), tr(show_publisher ? "Видавець · %s" : "Розробник · %s"),
             *name ? name : "—");
    text(app.small, studio, 65, 526, 293, theme.text2);
}

static void draw_game_overview(void) {
    if (app.description) {
        int width, height;
        if (SDL_QueryTexture(app.description, NULL, NULL, &width, &height) == 0) {
            int visible = SDL_min(height - app.description_scroll, 244);
            SDL_Rect src = {0, app.description_scroll, width, visible};
            SDL_Rect dst = {430, 269, width, visible};
            SDL_RenderCopy(app.renderer, app.description, &src, &dst);
            if (height > 244)
                draw_control_hints(app.small, "↑ / ↓  Читати опис", 430, 522, 769, theme.text2, false);
        }
    } else {
        bool loading = (use_romsns_page_media() ||
                        (app.romshq_catalog_match && !app.metadata.description[0])) &&
                       (app.gallery_busy || !app.gallery_requested);
        text(app.normal, loading ? "Завантаження опису…" : "Опис недоступний", 430, 269, 769, theme.text2);
    }
    if (app.port_description[0] && use_romsns_page_media()) {
        text(app.small, "Опис · ROMsNS", 430, 548, 769, theme.text2);
    } else if (app.port_description[0] && app.romshq_catalog_match &&
               !app.metadata.description[0]) {
        text(app.small, "Опис · ROMsHQ", 430, 548, 769, theme.text2);
    } else if (app.metadata.original[0]) {
        text(app.small, app.show_original ? "Англійський оригінал" : "Український опис", 430, 548, 769, theme.text2);
        draw_control_hints(app.small, app.show_original ? "X  Українською" :
                           "X  Показати оригінал", 430, 577, 769, theme.text, false);
    }
}

void draw_game_screenshots(void) {
    if (!screenshot_shown()) {
        const char *status = app.gallery_busy || !app.gallery_requested ||
            (app.catalog_busy[CATALOG_ROMSHQ] && !use_romsns_page_media()) ? "Пошук скриншотів…" :
            app.gallery.issue[0] ? app.gallery.issue : "Скриншоти недоступні";
        text(app.normal, status, 430, 273, 769, theme.text2);
        return;
    }
    const CachedCover *shot = cover_peek_url(app.gallery.screenshots[app.screenshot_index]);
    SDL_Texture *texture = shot ? shot->texture : NULL;
    if (texture && app.fullscreen_shot) {
        fit_cover(texture, 0, 0, 1280, 720);
    } else if (texture) {
        int width = 0, height = 0;
        if (!SDL_QueryTexture(texture, NULL, NULL, &width, &height) && width > 0 && height > 0) {
            int view_height = SDL_min(333, SDL_max(1, 774 * height / width));
            SDL_Rect src = {0, 0, width, height};
            if (774 * height / width > view_height) {
                src.h = SDL_max(1, view_height * width / 774);
                src.y = (height - src.h) / 2;
            }
            SDL_Rect dst = {430, 259, 774, view_height};
            SDL_RenderCopy(app.renderer, texture, &src, &dst);
        }
    } else {
        const char *failure = app.gallery.issue[0] ? app.gallery.issue : "Скриншот недоступний";
        text(app.normal, shot ? failure : "Завантаження скриншота…",
             app.fullscreen_shot ? 40 : 430, 281, 724, theme.text2);
    }
    if (!app.fullscreen_shot) {
        char count[72];
        snprintf(count, sizeof(count), tr("L / R   %zu / %zu     A  На весь екран"),
                 app.screenshot_index + 1, app.gallery.count);
        draw_control_hints(app.small, count, 430, 604, 769, theme.text, false);
    }
}

static const char *file_display_label(const char *label, char *translated, size_t capacity) {
    if (app.settings.english) return label;
    const char *name, *suffix;
    if (!strncasecmp(label, "Base", 4) && !isalnum((unsigned char)label[4])) {
        name = "Базова гра";
        suffix = label + 4;
        if (!strncasecmp(suffix, " Game", 5) && !isalnum((unsigned char)suffix[5]))
            suffix += 5;
    } else if (!strncasecmp(label, "Update", 6) && !isalnum((unsigned char)label[6])) {
        name = "Оновлення";
        suffix = label + 6;
    } else {
        return label;
    }
    snprintf(translated, capacity, "%s%s", name, suffix);
    return translated;
}

static void draw_game_files(void) {
    FileRow rows[CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 2)];
    size_t count = file_rows(rows);
    if (!count) {
        text(app.normal, "Джерела вимкнені в налаштуваннях", 430, 275, 770, theme.text2);
        return;
    }
    const SDL_Rect clip = {429, FILE_LIST_Y, 782, FILE_LIST_BOTTOM - FILE_LIST_Y};
    SDL_RenderSetClipRect(app.renderer, &clip);
    for (size_t i = (size_t)app.file_scroll / FILE_STEP; i < count; ++i) {
        int y = FILE_LIST_Y + (int)i * FILE_STEP - app.file_scroll;
        if (y >= FILE_LIST_BOTTOM) break;
        if (rows[i].file) {
            char translated[CATALOG_TEXT + sizeof("Базова гра")];
            const char *label = file_display_label(rows[i].label, translated, sizeof(translated));
            const char *size = rows[i].file->size[0] ? rows[i].file->size : "—";
            if (!strstr(label, size)) {
                if (i == app.file_index) focus_box(429, y, 782, 42);
                text(app.normal, label, 440, y + 8, 602, theme.text);
                right_text(app.small, size, 1048, y + 11, 152, theme.text2);
            } else row(i, app.file_index, 429, y, 782, label);
        } else if (rows[i].heading) {
            rect(429, y, 782, 42, theme.background);
            text(app.normal, rows[i].label, 440, y + 8, 758, theme.accent);
        } else text(app.small, rows[i].label, 440, y + 11, 758, theme.text2);
    }
    SDL_RenderSetClipRect(app.renderer, NULL);
    /* R3: the notice stops short of a toast in the same band (y 594-642). */
    int width = toast_visible() ? SDL_max(0, SDL_min(772, toast_left(TOAST_RIGHT) - 430 - 18)) : 772;
    text(app.small, app.notice, 430, 604, width, theme.text2);
}

void draw_game(void) {
    rect(40, 106, 345, 530, theme.surface);
    rect(401, 106, 839, 530, theme.surface);
    draw_cover();
    const char *title = app.active_metadata ? app.active_metadata->title :
                        app.metadata.title[0] ? app.metadata.title : app.active_game.title;
    text(app.large, title, 430, 130, 772, theme.text);
    if (app.notice[0] && app.game_tab != GAME_FILES)
        right_text(app.small, app.notice, 700, 177, 510, theme.text2);
    const char *tabs[] = {"Огляд", "Медіа", "Файли"};
    for (unsigned i = 0; i < sizeof(tabs) / sizeof(tabs[0]); ++i) {
        int x = 430 + (int)i * 252;
        bool selected_tab = (GameTab)i == app.game_tab;
        /* README §3.1 selected: accent bar and main text, no ring, no raised fill. */
        rect(x, 201, 242, 42, theme.background);
        if (selected_tab) rect(x, 240, 242, 3, theme.accent);
        text(app.normal, tabs[i], x + 13, 208, 215, selected_tab ? theme.text : theme.text2);
    }
    if (app.game_tab == GAME_OVERVIEW) draw_game_overview();
    else if (app.game_tab == GAME_MEDIA) {
        draw_game_screenshots();
        // Trailer discovery runs asynchronously; keep Media clean while
        // searching or when no playable trailer was found. Only show the
        // button after the worker confirms at least one playable stream.
        if (app.trailers.count) {
            char label[96];
            snprintf(label, sizeof(label), tr("X  Трейлери · %zu"), app.trailers.count);
            rect(945, 595, 259, 34, theme.surface2);
            draw_control_hints(app.small, label, 960, 600, 230, theme.text, false);
        }
    }
    else draw_game_files();
}

void draw_trailer(void) {
    /* The player stays dark in both themes. */
    const SDL_Color black = theme_oled.background, light = theme_oled.text;
    rect(0, 0, 1280, 720, black);
    trailer_draw(app.renderer);
    const char *status = app.trailer_state == TRAILER_LOADING ? "Завантаження трейлера…" :
                         app.trailer_state == TRAILER_ERROR ? "Трейлер недоступний" :
                         app.trailer_state == TRAILER_ENDED ? "Трейлер завершено" : NULL;
    if (status) {
        rect(40, 320, 430, 52, black);
        text(app.normal, status, 55, 331, 400, light);
    }
    if (status || app.trailer_state == TRAILER_PAUSED || SDL_GetTicks64() < app.trailer_controls_until) {
        rect(0, 0, 153, 60, black);
        draw_control_hints(app.small, "B  Назад", 25, 17, 115, light, false);
        rect(0, 662, 1280, 58, black);
        const char *controls = app.trailer_state == TRAILER_ERROR || app.trailer_state == TRAILER_ENDED ?
            "A  Відтворити знову" : "A  Пауза / Відтворити    ← / →  ±10 с";
        draw_control_hints(app.small, controls, 40, 676, 760, light, false);
        if (app.trailers.count > 1) {
            char page[64];
            snprintf(page, sizeof(page), "L / R    %zu / %zu", app.trailer_index + 1, app.trailers.count);
            draw_control_hints(app.small, page, 1000, 676, 230, light, true);
        }
    }
}
