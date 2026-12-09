#define _GNU_SOURCE
#include "input_game.h"

#include <string.h>
#include <stdio.h>

#include "ui/input.h"
#include "language.h"
#include "app/favorites.h"
#include "app/view.h"
#include "app/game_page.h"
#include "app/queue.h"

static void select_file_action(const GameFile *file) {
    DownloadRequest request = {
        .source = file->source,
        .homebrew_port = romsns_is_homebrew_port(&app.game_sources[CATALOG_ROMSNS])
    };
    const char *title = app.active_metadata ? app.active_metadata->title : app.active_game.title;
    snprintf(request.name, sizeof(request.name), "%.120s · %.64s", title, tr(file->title));
    strcpy(request.id, file->id);
    strcpy(request.url, file->source == FILE_ROMSHQ_SIGNED ? app.game_sources[CATALOG_ROMSHQ].page : file->url);
    if (request.homebrew_port) port_owner_from_page(app.game_sources[CATALOG_ROMSNS].page, request.port_owner);
    choose_transfer(&request);
}

static void enter_game_files(void) {
    app.game_tab = GAME_FILES;
}

static void move_file_selection(u64 buttons) {
    FileRow rows[CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 2)];
    size_t count = file_rows(rows);
    if (!count) return;
    size_t index = SDL_min(app.file_index, count - 1);
    if (!rows[index].file || (buttons & (up_buttons | down_buttons))) {
        size_t candidate = index;
        if (rows[index].file) candidate = move(index, count, buttons);
        while (candidate < count && !rows[candidate].file) {
            if (buttons & up_buttons) {
                if (candidate == 0) break;
                --candidate;
            } else ++candidate;
        }
        if (candidate < count && rows[candidate].file) index = candidate;
    }
    app.file_index = index;
    if (buttons & (up_buttons | down_buttons)) {
        int top = (int)index * FILE_STEP;
        int bottom = top + FILE_STEP;
        if (index && rows[index - 1].heading) top -= FILE_STEP;
        app.file_scroll = clamp_file_scroll(SDL_clamp(app.file_scroll,
            bottom - (FILE_LIST_BOTTOM - FILE_LIST_Y), top), count);
    }
    if ((buttons & HidNpadButton_A) && rows[index].file)
        select_file_action(rows[index].file);
}

static bool scroll_description(int delta) {
    int height = 0, previous = app.description_scroll;
    if (app.description) SDL_QueryTexture(app.description, NULL, NULL, NULL, &height);
    app.description_scroll = SDL_clamp(previous + delta, 0, SDL_max(0, height - 244));
    return app.description_scroll != previous;
}

static void step_screenshot(bool next) {
    if (next && app.screenshot_index + 1 < app.gallery.count) ++app.screenshot_index;
    if (!next && app.screenshot_index) --app.screenshot_index;
}

static void open_trailer(size_t index) {
    if (index >= app.trailers.count) return;
    app.trailer_index = index;
    app.trailer_open = true;
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
    app.trailer_state = trailer_play(app.renderer, app.trailers.urls[index]) ?
        TRAILER_LOADING : TRAILER_ERROR;
}

static void close_trailer(void) {
    trailer_stop();
    app.trailer_open = false;
}

static void step_trailer(bool next) {
    if (next && app.trailer_index + 1 < app.trailers.count)
        open_trailer(app.trailer_index + 1);
    else if (!next && app.trailer_index)
        open_trailer(app.trailer_index - 1);
}

static void toggle_trailer(void) {
    if (app.trailer_state == TRAILER_ENDED || app.trailer_state == TRAILER_ERROR)
        open_trailer(app.trailer_index);
    else trailer_pause();
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
}

void input_trailer(u64 buttons) {
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
    if (buttons & HidNpadButton_B) close_trailer();
    else if (buttons & HidNpadButton_L) step_trailer(false);
    else if (buttons & HidNpadButton_R) step_trailer(true);
    else if (buttons & (left_buttons | right_buttons)) trailer_seek((buttons & right_buttons) != 0);
    else if (buttons & HidNpadButton_A) toggle_trailer();
}

void input_fullscreen_shot(u64 buttons) {
    if (buttons & HidNpadButton_B) app.fullscreen_shot = false;
    else if (buttons & (left_buttons | HidNpadButton_L)) step_screenshot(false);
    else if (buttons & (right_buttons | HidNpadButton_R)) step_screenshot(true);
}

void input_game(u64 buttons) {
    if (buttons & HidNpadButton_B) {
        app.top_focus = TOP_NONE;
        if (app.game_tab == GAME_FILES) {
            app.game_tab = GAME_OVERVIEW;
            return;
        }
        for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
            if (app.catalog_busy[source]) atomic_store(&app.pending[source].cancel, true);
        if (app.gallery_busy) atomic_store(&app.gallery_job.cancel, true);
        if (app.trailer_busy) atomic_store(&app.trailer_job.cancel, true);
        if (app.size_job.busy) atomic_store(&app.size_job.cancel, true);
        app.notice[0] = 0;
        app.screen = LIBRARY;
        return;
    }
    if (buttons & HidNpadButton_Y) {
        if (set_favorite(app.favorite_key)) {
            if (app.favorites_open) rebuild_view(app.active_game.page);
            app.notice[0] = 0;
        } else strcpy(app.notice, "Не вдалося зберегти «Вибране»");
        return;
    }
    if (navigate_header(buttons)) return;
    if (buttons & (left_buttons | right_buttons)) {
        if ((buttons & left_buttons) && app.game_tab > GAME_OVERVIEW) --app.game_tab;
        if ((buttons & right_buttons) && app.game_tab < GAME_FILES) ++app.game_tab;
        return;
    }
    if ((buttons & up_buttons) &&
        ((app.game_tab == GAME_OVERVIEW && !app.description_scroll) ||
         app.game_tab == GAME_MEDIA ||
         (app.game_tab == GAME_FILES && !app.file_scroll && app.file_index <= 1))) {
        app.top_focus = TOP_DOWNLOADS;
        return;
    }
    if (app.game_tab == GAME_FILES) {
        move_file_selection(buttons);
    } else if (app.game_tab == GAME_MEDIA) {
        if (buttons & HidNpadButton_L) step_screenshot(false);
        if (buttons & HidNpadButton_R) step_screenshot(true);
        if ((buttons & HidNpadButton_X) && app.trailers.count) open_trailer(0);
        if (buttons & HidNpadButton_A) {
            if (app.gallery.count) app.fullscreen_shot = true;
            else if (app.trailers.count) open_trailer(0);
        }
    } else {
        if ((buttons & HidNpadButton_X) && app.metadata.original[0] &&
            !(app.port_description[0] && use_romsns_page_media())) {
            app.show_original = !app.show_original;
            update_description();
        }
        if (buttons & up_buttons) scroll_description(-25);
        if (buttons & down_buttons) scroll_description(25);
        if (buttons & HidNpadButton_A) enter_game_files();
    }
}
