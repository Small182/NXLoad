#define _GNU_SOURCE
#include "frame.h"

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
#include "ui/screen_library.h"
#include "ui/screen_settings.h"
#include "ui/screen_game.h"
#include "ui/screen_downloads.h"
#include "ui/dialog.h"
#include "ui/dialogs.h"
#include "ui/input.h"
#include "ui/input_dialogs.h"
#include "ui/input_game.h"
#include "ui/input_downloads.h"
#include "ui/input_settings.h"
#include "ui/input_library.h"
#include "ui/layers.h"
#include "ui/toast.h"
#include "app/selection.h"
#include "ui/panel.h"

/* The layers drawn as a dialog of ui/dialog.c ("+" does nothing there). */
static bool dialog_layer(enum layer layer) {
    return layer == LAYER_CONFIRM_EXIT || layer == LAYER_CONFIRM_INSTALL ||
           (layer == LAYER_UPDATE_DIALOG && !app.update_details_open) ||
           layer == LAYER_CHOOSE_DOWNLOAD || layer == LAYER_DELETE_FILE;
}

/* ZR: «Завантаження» from the catalog, the game page and settings, and
 * back from «Завантаження». It acts on release, and only when X was not
 * pressed while it was held (ZR+X marks every row). */
static bool zr_was_down, zr_armed;

static void track_zr(enum layer top, u64 held) {
    bool down = held & HidNpadButton_ZR;
    bool open = top == LAYER_SCREEN || top == LAYER_SETTINGS;
    if (down && !zr_was_down) zr_armed = open;
    if (down && (held & HidNpadButton_X)) zr_armed = false;
    if (!down && zr_was_down && zr_armed && open) {
        if (app.settings_open) {
            toggle_settings();
            open_downloads();
        } else if (app.screen == DOWNLOADS) {
            app.screen = app.previous;
        } else {
            open_downloads();
        }
    }
    if (!down) zr_armed = false;
    zr_was_down = down;
}

/* The press that woke the screen stays swallowed until every button is up,
 * so a held direction's autorepeat does not move the screen below. */
static bool woke_held;

void track_dialog(u64 held) {
    if (!held) woke_held = false;
    if (selection_tick(held)) toast_clear();
    enum layer top = top_layer(input_layers, LAYERS_OF(input_layers));
    track_zr(top, held);
    top = top_layer(input_layers, LAYERS_OF(input_layers));
    dialog_track(dialog_layer(top) ? (int)top : 0, held);
}

void input(u64 buttons) {
    if (!buttons && !dialog_holding()) return;
    enum layer top = top_layer(input_layers, LAYERS_OF(input_layers));
    if (top == LAYER_UPDATING) return;
    /* The dark screen: any button wakes it, and that press goes nowhere. */
    if (top == LAYER_DIMMED) {
        if (buttons) {
            input_dimmed(buttons);
            woke_held = true;
        }
        return;
    }
    if (woke_held) return;
    /* «−» turns the screen off everywhere: screens, the panel, dialogs.
     * A playing trailer stops, as leaving the page does; waking shows the page. */
    if (buttons & HidNpadButton_Minus) {
        close_trailer();
        darken_download_screen();
        return;
    }
    switch (top) {
    case LAYER_CONFIRM_EXIT: input_confirm_exit(buttons); return;
    case LAYER_CONFIRM_INSTALL: input_confirm_install(buttons); return;
    case LAYER_UPDATE_DIALOG: input_update_dialog(buttons); return;
    case LAYER_CHOOSE_DOWNLOAD: input_download_choice(buttons); return;
    case LAYER_DELETE_FILE: input_downloads_dialog(buttons); return;
    default: break;
    }
    if (!buttons) return;
    /* «+»: the panel on a screen, closes it again; silent elsewhere. */
    if (buttons & HidNpadButton_Plus) {
        if (top == LAYER_SCREEN) panel_show();
        else if (top == LAYER_PANEL) panel_close();
        return;
    }
    switch (top) {
    case LAYER_PANEL: input_panel(buttons); return;
    case LAYER_TRAILER: input_trailer(buttons); return;
    case LAYER_FULLSCREEN_SHOT: input_fullscreen_shot(buttons); return;
    case LAYER_SETTINGS: input_settings(buttons); return;
    case LAYER_FILTERS: input_filters(buttons); return;
    default: break;
    }
    if (app.screen == DOWNLOADS) { input_downloads(buttons); return; }
    if (app.screen == GAME) { input_game(buttons); return; }
    input_library(buttons);
}

/* Every state change made for a frame happens here, before anything is drawn.
 * The branches mirror draw() below, so a change happens only on the frames
 * whose drawing used to make it; the draw code in ui/ only reads state. */
static void prepare_frame(void) {
    if (update_in_progress()) return;
    if (app.trailer_open) {
        app.trailer_state = trailer_update(app.renderer);
        return;
    }
    if (app.dimmed) return;
    if (app.fullscreen_shot) {
        touch_screenshot();
        return;
    }
    if (app.settings_open) return;
    if (app.screen == LIBRARY) {
        touch_library_covers();
    } else if (app.screen == GAME) {
        touch_game_cover();
        if (app.game_tab == GAME_OVERVIEW) {
        } else if (app.game_tab == GAME_MEDIA) {
            touch_screenshot();
        } else {
            FileRow rows[CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 2)];
            size_t count = file_rows(rows);
            /* R3 item 4: the ring never rests on a source heading or a status
             * line. On entry and whenever the rows rebuild (a source loads,
             * a source is switched off) it snaps to the first file row and
             * scrolls it into view; with no file row yet, nothing is focused. */
            if (app.file_index >= count || !rows[app.file_index].file)
                for (size_t i = 0; i < count; ++i)
                    if (rows[i].file) {
                        app.file_index = i;
                        app.file_scroll = SDL_min(app.file_scroll, (int)(i - 1) * FILE_STEP);
                        break;
                    }
            if (count) app.file_scroll = clamp_file_scroll(app.file_scroll, count);
        }
    }
}

/* The one focus ring goes on last, over every layer, then the frame shows. */
static void present(void) {
    draw_focus_ring();
    SDL_RenderPresent(app.renderer);
}

void draw(void) {
    prepare_frame();
    /* The screen's footer hides under a dialog (design §2.2). */
    hide_help_footer(layer_open(LAYER_CONFIRM_EXIT) || layer_open(LAYER_CONFIRM_INSTALL) ||
                     layer_open(LAYER_UPDATE_DIALOG) || layer_open(LAYER_CHOOSE_DOWNLOAD) ||
                     layer_open(LAYER_DELETE_FILE) || layer_open(LAYER_PANEL));
    enum layer base = top_layer(draw_base_layers, LAYERS_OF(draw_base_layers));
    if (base == LAYER_UPDATING) {
        draw_update_progress();
        present();
        return;
    }
    if (base == LAYER_TRAILER) {
        draw_trailer();
        if (layer_open(LAYER_CONFIRM_INSTALL)) draw_installer_dialog();
        if (layer_open(LAYER_CONFIRM_EXIT)) draw_exit_confirmation();
        present();
        return;
    }
    if (base == LAYER_DIMMED) {
        /* Black over everything, dialogs too: the waking press reaches none. */
        SDL_SetRenderDrawColor(app.renderer, theme_oled.background.r, theme_oled.background.g,
                               theme_oled.background.b, theme_oled.background.a);
        SDL_RenderClear(app.renderer);
        present();
        return;
    }
    if (base == LAYER_FULLSCREEN_SHOT) {
        rect(0, 0, 1280, 720, theme_oled.background);
        draw_game_screenshots();
        if (layer_open(LAYER_CONFIRM_INSTALL)) draw_installer_dialog();
        if (layer_open(LAYER_CONFIRM_EXIT)) draw_exit_confirmation();
        present();
        return;
    }
    rect(0, 0, 1280, 720, theme.background);
    text(app.large, "NXLoad", 40, 24, 320, theme.text);
    text(app.small, NXLOAD_VERSION, 206, 44, 120, theme.text2);
    draw_header();
    /* The four layers above have returned; this is the old settings check,
     * in place, so no check moves across a draw call. */
    if (layer_open(LAYER_SETTINGS)) {
        draw_settings();
        enum layer over = top_layer(draw_settings_layers, LAYERS_OF(draw_settings_layers));
        if (over == LAYER_CONFIRM_INSTALL) draw_installer_dialog();
        else if (over == LAYER_UPDATE_DIALOG) draw_update_dialog();
        if (layer_open(LAYER_CONFIRM_EXIT)) draw_exit_confirmation();
        present();
        return;
    }
    if (app.screen == LIBRARY) draw_library();
    else if (app.screen == GAME) draw_game();
    else draw_downloads();
    if (app.screen == LIBRARY) {
        static const char *const footers[] = {
            [BACK_SEARCH] = "A  Відкрити    B  Скинути пошук    X  Пошук    Y  Вибране    ZL  Фільтри    L / R  Вкладки    ZR  Завантаження    +  Опції",
            [BACK_GENRE] = "A  Відкрити    B  Скинути жанр    X  Пошук    Y  Вибране    ZL  Фільтри    L / R  Вкладки    ZR  Завантаження    +  Опції",
            [BACK_START] = "A  Відкрити    B  На початок    X  Пошук    Y  Вибране    ZL  Фільтри    L / R  Вкладки    ZR  Завантаження    +  Опції",
            [BACK_EXIT] = "A  Відкрити    B  Вийти    X  Пошук    Y  Вибране    ZL  Фільтри    L / R  Вкладки    ZR  Завантаження    +  Опції",
        };
        draw_help_footer(footers[library_back_step()]);
    } else if (app.screen == GAME) {
        draw_help_footer("← / →  Вкладки    Y  Вибране    B  Назад    +  Опції");
    } else {
        /* Design §2.7: X marks, Y acts on the marked rows (else the focused
         * one), ZL puts back what Y took off the queue. */
        char legend[768], y_text[96], zl_text[96] = "";
        bool queue_side = app.queue_focus;
        if (queue_side) {
            /* Whole keys, so check_lang sees them: «A  Пауза», «A  Продовжити», «A  Повторити». */
            const char *word = downloads_a_word(), *a = "";
            if (word) a = !strcmp(word, "Пауза") ? "A  Пауза" : !strcmp(word, "Продовжити") ? "A  Продовжити" :
                          "A  Повторити";
            bool with_data;
            size_t count = queue_set_preview(&with_data);
            if (!count) y_text[0] = 0;
            else if (with_data) snprintf(y_text, sizeof(y_text), "%s", tr("Y  Скасувати…"));
            else if (count == 1) snprintf(y_text, sizeof(y_text), "%s", tr("Y  Прибрати"));
            else snprintf(y_text, sizeof(y_text), tr("Y  Прибрати %zu"), count);
            if (undo_count()) snprintf(zl_text, sizeof(zl_text), tr("ZL  Повернути · %zu"), undo_count());
            /* Nothing on the queue side at all: no X, no Y. */
            bool markable = app.queue_count || now_present();
            snprintf(legend, sizeof(legend), "%s%s%s%s%s%s%s%s%s    %s    %s", tr(a), *a ? "    " : "",
                     tr("B  Назад"), markable ? "    " : "", markable ? tr("X  Позначити") : "",
                     y_text[0] ? "    " : "", y_text,
                     zl_text[0] ? "    " : "", zl_text, tr("L / R  Вкладки"), tr("+  Опції"));
        } else if (!app.saved_count) {
            /* An empty «Збережені»: nothing to act on, only the way back. */
            snprintf(legend, sizeof(legend), "%s    %s    %s", tr("B  Назад"), tr("L / R  Вкладки"), tr("+  Опції"));
        } else {
            snprintf(legend, sizeof(legend), "%s    %s    %s    %s    %s    %s    %s",
                     tr("A  Встановити / розпакувати"), tr("B  Назад"), tr("X  Позначити"), tr("Y  Видалити…"),
                     tr(app.queue_count || app.download_busy ? "ZL  DBI після черги" : "ZL  Відкрити DBI"),
                     tr("L / R  Вкладки"), tr("+  Опції"));
        }
        draw_help_footer(legend);
    }
    /* Toasts on every screen (§2.11), beside the panel while it is open. */
    if (layer_open(LAYER_PANEL)) draw_panel();
    toast_draw(layer_open(LAYER_PANEL) ? TOAST_RIGHT_PANEL : TOAST_RIGHT);
    if (layer_open(LAYER_FILTERS)) draw_filters();
    if (layer_open(LAYER_UPDATE_DIALOG)) draw_update_dialog();
    enum layer dialog = top_layer(draw_panel_layers, LAYERS_OF(draw_panel_layers));
    if (dialog == LAYER_CONFIRM_INSTALL) {
        draw_installer_dialog();
    } else if (dialog == LAYER_CHOOSE_DOWNLOAD) {
        dialog_draw(choose_download_dialog());
    } else if (dialog == LAYER_DELETE_FILE) {
        dialog_draw(downloads_dialog());
    }
    if (layer_open(LAYER_CONFIRM_EXIT)) draw_exit_confirmation();
    present();
}

void wait_for_thread(Thread *thread) {
    if (app.close && app.update_ready) {
        while (waitSingle(waiterForThread(thread), UPDATE_SPINNER_FRAME_MS * UINT64_C(1000000)) ==
               KERNELRESULT(TimedOut))
            draw();
    }
    threadWaitForExit(thread);
}
