#define _GNU_SOURCE
#include "panel.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "app/power.h"
#include "app/selection.h"
#include "app/transfer_state.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/input.h"
#include "ui/input_dialogs.h"
#include "ui/input_downloads.h"
#include "ui/input_library.h"
#include "ui/input_settings.h"
#include "ui/toast.h"

enum item {
    ITEM_SETTINGS, ITEM_FILTERS, ITEM_SEARCH,
    ITEM_QUEUE_Y, ITEM_UNDO, ITEM_MARK_ALL, ITEM_INVERT,
    ITEM_SAVED_A, ITEM_SAVED_Y, ITEM_SAVED_ZL,
    ITEM_SCREEN_OFF, ITEM_EXIT,
};

#define ITEMS 10
#define PANEL_LEFT 896
#define PANEL_WIDTH 384
#define ROW 64
#define SECTION 40

static bool open;
static size_t focus;
/* The focused item itself: the list is rebuilt every frame (the undo item
 * goes when its toast ends, the Downloads side can switch), so focus
 * follows the item, not the row number. */
static enum item focused;

static void refocus(const enum item *list, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (list[i] == focused) {
            focus = i;
            return;
        }
    if (focus >= count) focus = count - 1;
    focused = list[focus];
}

static bool queue_side(void) {
    return app.queue_focus || !app.saved_count;
}

/* The items of the screen under the panel, in order; the section «NXLoad»
 * starts at *nxload. */
static size_t items(enum item *list, size_t *nxload) {
    size_t n = 0;
    list[n++] = ITEM_SETTINGS;
    if (app.screen == LIBRARY) {
        list[n++] = ITEM_FILTERS;
        list[n++] = ITEM_SEARCH;
    } else if (app.screen == DOWNLOADS && queue_side()) {
        /* Nothing waiting and nothing now: only the undo, if any. */
        bool rows = app.queue_count || now_present();
        if (rows) list[n++] = ITEM_QUEUE_Y;
        if (undo_count()) list[n++] = ITEM_UNDO;
        if (app.queue_count) {
            list[n++] = ITEM_MARK_ALL;
            list[n++] = ITEM_INVERT;
        }
    } else if (app.screen == DOWNLOADS) {
        list[n++] = ITEM_SAVED_A;
        list[n++] = ITEM_SAVED_Y;
        list[n++] = ITEM_SAVED_ZL;
        list[n++] = ITEM_MARK_ALL;
        list[n++] = ITEM_INVERT;
    }
    *nxload = n;
    list[n++] = ITEM_SCREEN_OFF;
    list[n++] = ITEM_EXIT;
    return n;
}

static const char *label(enum item item) {
    switch (item) {
    case ITEM_SETTINGS: return "Налаштування";
    case ITEM_FILTERS: return "Сортування й жанри";
    case ITEM_SEARCH: return "Пошук";
    case ITEM_QUEUE_Y: return "Скасувати / прибрати…";
    case ITEM_UNDO: return "Повернути прибране";
    case ITEM_MARK_ALL: return all_marked(queue_side()) ? "Зняти позначки" : "Позначити все";
    case ITEM_INVERT: return "Обернути позначки";
    case ITEM_SAVED_A: return "Встановити / Розпакувати…";
    case ITEM_SAVED_Y: return "Видалити з картки…";
    case ITEM_SAVED_ZL: return "Відкрити DBI…";
    case ITEM_SCREEN_OFF: return "Вимкнути екран";
    case ITEM_EXIT: return "Вийти з NXLoad";
    }
    return "";
}

static const char *glyph(enum item item) {
    switch (item) {
    case ITEM_FILTERS: case ITEM_UNDO: case ITEM_SAVED_ZL: return "ZL";
    case ITEM_SEARCH: return "X";
    case ITEM_QUEUE_Y: case ITEM_SAVED_Y: return "Y";
    case ITEM_MARK_ALL: return "ZR+X";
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
    if (toast_visible())
        for (size_t i = 0; i < count; ++i)
            if (list[i] == ITEM_UNDO) focus = i;
    focused = list[focus];
}

void panel_close(void) {
    open = false;
}

static void act(enum item item) {
    bool queue = queue_side();
    open = false;
    switch (item) {
    case ITEM_SETTINGS: toggle_settings(); break;
    case ITEM_FILTERS: input_library(HidNpadButton_ZL); break;
    case ITEM_SEARCH: input_library(HidNpadButton_X); break;
    case ITEM_QUEUE_Y: case ITEM_SAVED_Y: input_downloads(HidNpadButton_Y); break;
    case ITEM_UNDO: case ITEM_SAVED_ZL: input_downloads(HidNpadButton_ZL); break;
    case ITEM_SAVED_A: input_downloads(HidNpadButton_A); break;
    case ITEM_MARK_ALL: mark_all(queue); break;
    case ITEM_INVERT: invert_marks(queue); break;
    case ITEM_SCREEN_OFF: darken_download_screen(); break;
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
    SDL_BlendMode mode;
    SDL_GetRenderDrawBlendMode(app.renderer, &mode);
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
    scrim();
    SDL_SetRenderDrawBlendMode(app.renderer, mode);
    rect(PANEL_LEFT, 0, PANEL_WIDTH, 720, theme.surface);

    const char *screen = app.screen == LIBRARY ? "Каталог" : app.screen == GAME ? "Гра" :
                         queue_side() ? "Черга" : "Збережені";
    int x = PANEL_LEFT + 24, width = PANEL_WIDTH - 48, y = 32;
    for (size_t i = 0; i < count; ++i) {
        if (i == 0 || i == nxload) {
            if (i) y += 16;
            text(app.small, i ? "NXLoad" : screen, x, y + 12, width, theme.text2);
            y += SECTION;
        }
        if (i == focus) {
            round_rect(x - 8, y + 4, width + 16, ROW - 8, 10, theme.surface2);
            focus_ring(x - 8, y + 4, width + 16, ROW - 8, 10);
        }
        int middle = y + (ROW - TTF_FontHeight(app.normal)) / 2;
        text(app.normal, label(list[i]), x + 12, middle, width - 100, i == focus ? theme.text : theme.text2);
        const char *key = glyph(list[i]);
        if (key) {
            /* ZR+X: two badges, X on the right. */
            int right = x + width, top = y + (ROW - 30) / 2;
            bool pair = !strcmp(key, "ZR+X");
            right -= draw_hint_glyph(pair ? "X" : key, right, top, theme.text2);
            if (pair) draw_hint_glyph("ZR", right - 6, top, theme.text2);
        }
        y += ROW;
    }
    draw_control_hints(app.normal, tr("A  Обрати    B  Закрити"), x, 720 - 60, width, theme.text2, HINTS_RIGHT);
}
