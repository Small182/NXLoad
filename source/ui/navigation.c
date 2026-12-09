#define _GNU_SOURCE
#include "ui/input.h"

#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>
#include <dirent.h>
#include <ctype.h>
#include <inttypes.h>
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>
#include "catalog.h"
#include "cover_cache.h"
#include "game_info.h"
#include "install.h"
#include "storage.h"
#include "settings.h"
#include "novelty.h"
#include "platform/keyboard.h"
#include "platform/thread.h"
#include "platform/log.h"
#include "platform/safe_file.h"
#include "language.h"
#include "unpack.h"
#include "updater.h"
#include "trailers.h"
#include "app/app.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/widgets.h"
#include "ui/header.h"
#include "ui/layers.h"
#include "app/favorites.h"
#include "app/queue_file.h"
#include "app/grid.h"
#include "app/view.h"
#include "app/transfer_state.h"
#include "app/power.h"
#include "app/covers.h"
#include "app/game_page.h"
#include "app/queue.h"
#include "app/saved.h"
#include "app/update_flow.h"
#include "app/jobs.h"
#include "ui/frame.h"
#include "ui/screen_library.h"
#include "ui/screen_settings.h"
#include "ui/screen_game.h"
#include "ui/screen_downloads.h"
#include "ui/dialogs.h"
#include "ui/input_dialogs.h"
#include "ui/input_game.h"
#include "ui/input_downloads.h"
#include "ui/input_settings.h"
#include "ui/input_library.h"

size_t move(size_t current, size_t count, u64 buttons) {
    if (current && (buttons & up_buttons)) --current;
    if (current + 1 < count && (buttons & down_buttons)) ++current;
    return current;
}

int clamp_file_scroll(int offset, size_t count) {
    int maximum = (int)count * FILE_STEP - (FILE_LIST_BOTTOM - FILE_LIST_Y);
    return SDL_clamp(offset, 0, SDL_max(0, maximum));
}

size_t current_genre_tab(void) {
    if (app.favorites_open) return TAB_COUNT - 1;
    for (size_t i = 0; i < TAB_COUNT; ++i)
        if (genre_tabs[i] == app.genre) return i;
    return TAB_COUNT;
}

int tab_left(size_t tab) {
    int left = 40;
    for (size_t i = 0; i < tab; ++i) left += tab_widths[i] + 12;
    return left;
}

void open_downloads(void) {
    if (app.screen == DOWNLOADS) return;
    if (!app.download_busy) refresh_saved();
    app.notice[0] = 0;
    app.deleted_until = 0;
    app.top_focus = TOP_NONE;
    app.previous = app.screen;
    app.screen = DOWNLOADS;
}

bool navigate_header(u64 buttons) {
    if (!app.top_focus) return false;
    if (buttons & (left_buttons | right_buttons)) {
        if (app.screen == DOWNLOADS)
            app.top_focus = buttons & left_buttons ? TOP_SEARCH : TOP_SETTINGS;
        else if ((buttons & left_buttons) && app.top_focus > TOP_SEARCH) --app.top_focus;
        else if ((buttons & right_buttons) && app.top_focus < TOP_SETTINGS) ++app.top_focus;
    }
    if (buttons & down_buttons) app.top_focus = TOP_NONE;
    if (buttons & HidNpadButton_A) {
        if (app.top_focus == TOP_SETTINGS) toggle_settings();
        else if (app.top_focus == TOP_DOWNLOADS) open_downloads();
        else if (app.top_focus == TOP_SEARCH) {
            app.top_focus = TOP_NONE;
            input(HidNpadButton_B);
        }
    }
    return true;
}
