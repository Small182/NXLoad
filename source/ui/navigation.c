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
#include "app/selection.h"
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

static bool repeat_press;

void set_held_repeat(bool repeat) { repeat_press = repeat; }
bool held_repeat(void) { return repeat_press; }

/* Up/Down in a list: a fresh press at an end wraps to the other end (R9-d),
 * the hold repeat stops at the end so a held key never cycles past it. */
size_t move(size_t current, size_t count, u64 buttons) {
    if (!count) return current;
    if (buttons & up_buttons) {
        if (current) --current;
        else if (!repeat_press) current = count - 1;
    } else if (buttons & down_buttons) {
        if (current + 1 < count) ++current;
        else if (!repeat_press) current = 0;
    }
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
    int left = 40 + hint_glyph_width("L") + 10;
    for (size_t i = 0; i < tab; ++i) left += tab_widths[i] + TAB_GAP;
    return left;
}

void open_downloads(void) {
    if (app.screen == DOWNLOADS) return;
    if (!app.download_busy) refresh_saved();
    forget_shown_bytes();
    choose_downloads_tab();
    app.notice[0] = 0;
    app.deleted_until = 0;
    app.previous = app.screen;
    app.screen = DOWNLOADS;
}

