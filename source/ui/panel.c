#define _GNU_SOURCE
#include "panel.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "app/favorites.h"
#include "app/history.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "app/power.h"
#include "app/selection.h"
#include "app/transfer_state.h"
#include "app/update_flow.h"
#include "app/view.h"
#include "settings.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/input.h"
#include "ui/widgets.h"
#include "ui/input_dialogs.h"
#include "ui/input_downloads.h"
#include "ui/input_game.h"
#include "ui/input_library.h"
#include "ui/input_settings.h"
#include "ui/parts.h"
#include "ui/screen_downloads.h"
#include "ui/toast.h"
#include "ui/layout.h"

/* Design §2.6, only the actions the app already has, and every action the
 * screen's footer offers for the focused item. Left out (R3 report):
 * «Хост рядка» (no such action); A, B,
 * L / R and ← / → of the footers (open, back, tabs: moves, not actions), and
 * X «Позначити» on Downloads (marks the row under the panel; the panel has
 * «Позначити все» and «Обернути позначки»). */
enum item {
    ITEM_SETTINGS, ITEM_FILTERS, ITEM_SEARCH, ITEM_REFRESH, ITEM_DOWNLOADS,
    ITEM_FAVORITE, ITEM_PAUSE, ITEM_QUEUE_Y, ITEM_UP, ITEM_DOWN, ITEM_UNDO, ITEM_MARK_ALL, ITEM_INVERT,
    ITEM_SAVED_A, ITEM_SAVED_Y, ITEM_SAVED_ZL, ITEM_RETRY, ITEM_RETRY_HERE, ITEM_HISTORY_Y, ITEM_CLEAR_HISTORY,
    ITEM_SCREEN_OFF, ITEM_UPDATE, ITEM_EXIT,
};

#define ITEMS 16
#define PANEL_LEFT 896
#define PANEL_WIDTH 384
#define ROW 64
/* Section headers: 18 px text in a 30 px band. Nine rows end above the
 * footer; a longer list (Збережені with the undo and «Оновити NXLoad»)
 * scrolls to keep the focused row in view. */
#define SECTION 30
#define TOP 14
#define FOOTER_Y (720 - 52)

static bool open;
static size_t focus;
/* The focused item itself: the list is rebuilt every frame (the undo item
 * goes when its toast ends, the Downloads side can switch), so focus
 * follows the item, not the row number. */
static enum item focused;
/* The list as it was when focus last settled: when the focused item goes
 * (PAUSE when the transfer ends), focus moves to its nearest neighbour that
 * is still there, never to whatever now sits at the old row number. */
static enum item last_list[ITEMS];
static size_t last_count;

static size_t find_item(const enum item *list, size_t count, enum item item) {
    for (size_t i = 0; i < count; ++i)
        if (list[i] == item) return i;
    return count;
}

static void refocus(const enum item *list, size_t count) {
    size_t at = find_item(list, count, focused);
    if (at == count) {
        size_t old = find_item(last_list, last_count, focused);
        at = 0;
        for (size_t step = 1; old < last_count && step < last_count; ++step) {
            size_t next = old + step < last_count ? find_item(list, count, last_list[old + step]) : count;
            size_t before = old >= step ? find_item(list, count, last_list[old - step]) : count;
            if (next < count || before < count) {
                at = next < count ? next : before;
                break;
            }
        }
    }
    focus = at;
    focused = list[focus];
    memcpy(last_list, list, count * sizeof(list[0]));
    last_count = count;
}

static bool queue_side(void) {
    return app.downloads_tab == TAB_QUEUE;
}

/* Вище / Нижче: only for a waiting row under the panel («Далі в черзі»). */
static bool waiting_row(void) {
    return queue_side() && app.queue_count && !now_focused() && app.queue_index < app.queue_count;
}

static QueueMove move_state(enum item item) {
    return queue_move_check(app.queue, app.queue_count, app.queue_index, item == ITEM_UP ? -1 : 1);
}

/* A grey item: shown, A does nothing. */
static bool grey(enum item item) {
    return (item == ITEM_UP || item == ITEM_DOWN) && move_state(item) != QUEUE_MOVE_OK;
}

/* Y «Вибране» of the footer acts on a game: the catalog's focused one (not
 * on the genre tabs), or the open game page. */
static bool favorite_target(char key[CATALOG_TEXT]) {
    if (app.screen == GAME) {
        snprintf(key, CATALOG_TEXT, "%s", app.favorite_key);
        return true;
    }
    if (app.screen != LIBRARY || !app.game_count || app.genre_focus) return false;
    make_favorite_key(key, entry_title(&app.entries[app.rows[app.game_index]]));
    return true;
}

/* A on the queue side, as the footer shows it: «Продовжити» or «Пауза». */
static const char *pause_label(void) {
    return downloads_a_word();
}

/* A newer NXLoad is known (a check found it and it was put aside with B),
 * and it is neither offered, queued, downloading nor waiting to install. */
bool update_known(void) {
    if (!app.update_check.build.id[0] || app.update_offered || app.update_checking || update_in_progress() ||
        app.active_transfer.app_update)
        return false;
    for (size_t i = 0; i < app.queue_count; ++i)
        if (app.queue[i].app_update) return false;
    return true;
}

/* The items of the screen under the panel, in order; the section «NXLoad»
 * starts at *nxload. */
static size_t items(enum item *list, size_t *nxload) {
    size_t n = 0;
    list[n++] = ITEM_SETTINGS;
    char key[CATALOG_TEXT];
    if (app.screen == LIBRARY) {
        list[n++] = ITEM_FILTERS;
        list[n++] = ITEM_SEARCH;
        if (favorite_target(key)) list[n++] = ITEM_FAVORITE;
        list[n++] = ITEM_REFRESH;
        list[n++] = ITEM_DOWNLOADS;
    } else if (app.screen == GAME) {
        /* R5: marks of the active source, and a new read of its page when
         * it failed (README §2.4). */
        list[n++] = ITEM_FAVORITE;
        if (app.details[app.game_card].count) list[n++] = ITEM_MARK_ALL;
        if (game_page_failed()) list[n++] = ITEM_RETRY;
        list[n++] = ITEM_DOWNLOADS;
    } else if (app.screen == DOWNLOADS && queue_side()) {
        /* Nothing waiting and nothing now: only the undo, if any. */
        bool rows = app.queue_count || now_present();
        if (pause_label()) list[n++] = ITEM_PAUSE;
        /* A opens another source; the same one is still one press away here. */
        if (downloads_other_sources()) list[n++] = ITEM_RETRY_HERE;
        if (rows) list[n++] = ITEM_QUEUE_Y;
        if (waiting_row()) {
            list[n++] = ITEM_UP;
            list[n++] = ITEM_DOWN;
        }
        if (undo_count()) list[n++] = ITEM_UNDO;
        if (app.queue_count) {
            list[n++] = ITEM_MARK_ALL;
            list[n++] = ITEM_INVERT;
        }
    } else if (app.screen == DOWNLOADS && app.downloads_tab == TAB_HISTORY) {
        /* HIST-1: Y of the footer and the clear (A on the row opens the
         * game page: a move, not an action). */
        if (history_count()) {
            list[n++] = ITEM_HISTORY_Y;
            list[n++] = ITEM_CLEAR_HISTORY;
        }
    } else if (app.screen == DOWNLOADS && !app.saved_count) {
        /* «Збережені» is empty: only the undo, if any. */
        if (undo_count()) list[n++] = ITEM_UNDO;
    } else if (app.screen == DOWNLOADS) {
        list[n++] = ITEM_SAVED_A;
        list[n++] = ITEM_SAVED_Y;
        list[n++] = ITEM_SAVED_ZL;
        /* ZL opens DBI here, so the undo is reachable from the panel. */
        if (undo_count()) list[n++] = ITEM_UNDO;
        list[n++] = ITEM_MARK_ALL;
        list[n++] = ITEM_INVERT;
    }
    *nxload = n;
    list[n++] = ITEM_SCREEN_OFF;
    if (update_known()) list[n++] = ITEM_UPDATE;
    list[n++] = ITEM_EXIT;
    return n;
}

static const char *label(enum item item) {
    char key[CATALOG_TEXT];
    switch (item) {
    case ITEM_FAVORITE:
        return favorite_target(key) && favorite_index(key) < app.favorites_count ? "Прибрати з вибраного" :
                                                                                     "Додати до вибраного";
    case ITEM_PAUSE: return pause_label() ? pause_label() : "Пауза";
    case ITEM_SETTINGS: return "Налаштування";
    case ITEM_FILTERS: return "Сортування й жанри";
    case ITEM_SEARCH: return "Пошук";
    case ITEM_REFRESH: return "Оновити каталоги";
    case ITEM_DOWNLOADS: return "Завантаження";
    case ITEM_QUEUE_Y: return "Скасувати / прибрати…";
    case ITEM_UP: return "Вище";
    case ITEM_DOWN: return "Нижче";
    case ITEM_UNDO: return "Повернути прибране";
    case ITEM_MARK_ALL:
        if (app.screen == GAME) return game_page_all_marked() ? "Зняти позначки" : "Позначити все";
        return all_marked(queue_side()) ? "Зняти позначки" : "Позначити все";
    case ITEM_RETRY: return "Повторити перевірку джерела";
    case ITEM_RETRY_HERE: return "Повторити з цього джерела";
    case ITEM_INVERT: return "Обернути позначки";
    case ITEM_HISTORY_Y: return "Прибрати з історії";
    case ITEM_CLEAR_HISTORY: return "Очистити історію…";
    case ITEM_SAVED_A: return "Встановити / розпакувати";
    case ITEM_SAVED_Y: return "Видалити з картки…";
    case ITEM_SAVED_ZL: return "Відкрити DBI…";
    case ITEM_SCREEN_OFF: return "Вимкнути екран";
    case ITEM_UPDATE: return "Оновити NXLoad";
    case ITEM_EXIT: return "Вийти з NXLoad";
    }
    return "";
}

static const char *glyph(enum item item) {
    switch (item) {
    case ITEM_UNDO: return queue_side() ? "ZL" : NULL;  /* ZL is DBI on the saved side */
    case ITEM_FILTERS: case ITEM_SAVED_ZL: return "ZL";
    case ITEM_FAVORITE: return "Y";
    case ITEM_PAUSE: return "A";
    case ITEM_SEARCH: return "X";
    case ITEM_DOWNLOADS: return "ZR";
    case ITEM_QUEUE_Y: case ITEM_SAVED_Y: case ITEM_HISTORY_Y: return "Y";
    case ITEM_MARK_ALL: return "ZR + X";
    case ITEM_SAVED_A: return "A";
    case ITEM_SCREEN_OFF: return "−";
    default: return NULL;
    }
}

bool panel_open(void) {
    return open;
}

void panel_show(void) {
    enum item list[ITEMS];
    size_t nxload, count = items(list, &nxload);
    open = true;
    focus = 0;
    if (toast_undo_visible())
        for (size_t i = 0; i < count; ++i)
            if (list[i] == ITEM_UNDO) focus = i;
    focused = list[focus];
    /* §2.6: the first three opens tell where the exit went (1.0.5.6 quit on
     * «+»). No key glyph: B here closes the panel, so the toast names the
     * item instead. The count is kept in the settings so a restart does not
     * show it again. */
    if (app.settings.exit_hint_shown < EXIT_HINT_SHOWS) {
        ++app.settings.exit_hint_shown;
        save_settings(&app.settings);
        toast_show(TOAST_INFO, tr("Вихід з NXLoad — останній пункт панелі"), NULL, NULL);
    }
}

void panel_close(void) {
    open = false;
}

static void act(enum item item) {
    bool queue = queue_side();
    if (grey(item)) return;
    /* A move keeps the panel open: the row can go several places. */
    if (item == ITEM_UP || item == ITEM_DOWN) {
        queue_move(app.queue_index, item == ITEM_UP ? -1 : 1);
        return;
    }
    open = false;
    switch (item) {
    case ITEM_SETTINGS: toggle_settings(); break;
    case ITEM_FILTERS: input_library(HidNpadButton_ZL); break;
    case ITEM_SEARCH: input_library(HidNpadButton_X); break;
    case ITEM_REFRESH: refresh_catalogs(); break;
    case ITEM_DOWNLOADS: open_downloads(); break;
    case ITEM_FAVORITE:
        if (app.screen == GAME) input_game(HidNpadButton_Y);
        else input_library(HidNpadButton_Y);
        break;
    case ITEM_PAUSE: input_downloads(HidNpadButton_A); break;
    case ITEM_QUEUE_Y: case ITEM_SAVED_Y: case ITEM_HISTORY_Y: input_downloads(HidNpadButton_Y); break;
    case ITEM_CLEAR_HISTORY: clear_history_ask(); break;
    case ITEM_UNDO: downloads_undo(); break;
    case ITEM_SAVED_ZL: input_downloads(HidNpadButton_ZL); break;
    case ITEM_SAVED_A: input_downloads(HidNpadButton_A); break;
    case ITEM_MARK_ALL:
        if (app.screen == GAME) game_page_mark_all();
        else mark_all(queue);
        break;
    case ITEM_RETRY: game_page_retry(); break;
    case ITEM_RETRY_HERE: start_active_transfer(); break;
    case ITEM_INVERT: invert_marks(queue); break;
    case ITEM_SCREEN_OFF: darken_download_screen(); break;
    case ITEM_UP: case ITEM_DOWN: break;
    case ITEM_UPDATE:
        /* The offer dialog of the known build again, as after the check. */
        app.update_offered = true;
        app.update_details_open = false;
        break;
    case ITEM_EXIT: ask_exit(); break;
    }
}

void input_panel(u64 buttons) {
    enum item list[ITEMS];
    size_t nxload, count = items(list, &nxload);
    refocus(list, count);
    if (buttons & (HidNpadButton_B | HidNpadButton_Plus)) {
        open = false;
        return;
    }
    focus = move(focus, count, buttons);
    focused = list[focus];
    if (buttons & HidNpadButton_A) act(focused);
}

void draw_panel(void) {
    enum item list[ITEMS];
    size_t nxload, count = items(list, &nxload);
    refocus(list, count);
    scrim();
    rect(PANEL_LEFT, 0, PANEL_WIDTH, 720, theme.surface);
    layout_box("layer", PANEL_LEFT, 0, PANEL_WIDTH, 720);

    const char *screen = app.screen == LIBRARY ? "Каталог" : app.screen == GAME ? "Гра" :
                         queue_side() ? "Черга" : app.downloads_tab == TAB_HISTORY ? "Історія" : "Збережені";
    int x = PANEL_LEFT + 24, width = PANEL_WIDTH - 48;
    /* A list longer than the room scrolls up just enough to show the focused
     * row whole; a row or header not fully in the room is not drawn. */
    int focus_bottom = TOP + SECTION + (int)(focus + 1) * ROW + (focus >= nxload ? SECTION : 0);
    int room = FOOTER_Y - 4, scrolled = SDL_max(0, focus_bottom - room), y = TOP - scrolled;
    /* R6: the bar tells a long list goes on below (or above) the room. */
    int content = SECTION + (int)count * ROW + (nxload < count ? SECTION : 0);
    draw_scrollbar(PANEL_LEFT + PANEL_WIDTH - 8, TOP, room - TOP, content, scrolled);
    for (size_t i = 0; i < count; ++i) {
        if (i == 0 || i == nxload) {
            if (y >= 0)
                text(app.small, i ? "NXLoad" : screen, x, y + (SECTION - TTF_FontHeight(app.small)) / 2, width,
                     theme.text2);
            y += SECTION;
        }
        if (y < 0 || y + ROW > room) {
            y += ROW;
            continue;
        }
        if (i == focus) {
            round_rect(x - 8, y + 4, width + 16, ROW - 8, CORNER, theme.surface2);
            layout_box("row/panel", x - 8, y + 4, width + 16, ROW - 8);
            focus_ring(x - 8, y + 4, width + 16, ROW - 8, CORNER);
        }
        const char *key = glyph(list[i]);
        int keys = key ? hint_glyph_width(key) : 0;
        int middle = y + (ROW - TTF_FontHeight(app.normal)) / 2;
        /* A grey move says why when it is the Base rule, right where a glyph sits. */
        bool off = grey(list[i]);
        const char *why = off && move_state(list[i]) == QUEUE_MOVE_BASE_FIRST ? tr("Спершу база") : NULL;
        if (why) keys = width_of(app.small, why) + 2;
        /* The label gets every pixel the glyph leaves: no label is cut. */
        text(app.normal, label(list[i]), x + 12, middle, width - 12 - (keys ? keys + 12 : 0),
             off ? theme.text3 : i == focus ? theme.text : theme.text2);
        if (why)
            right_text(app.small, why, x + width - keys, y + (ROW - TTF_FontHeight(app.small)) / 2, keys,
                       theme.text3);
        else if (key) draw_hint_glyph(key, x + width, y + (ROW - 30) / 2, theme.text2);
        y += ROW;
    }
    draw_control_hints(app.normal, tr("A  Обрати    B  Закрити"), x, FOOTER_Y, width, theme.text2, HINTS_RIGHT);
}
