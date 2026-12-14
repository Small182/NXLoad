#define _GNU_SOURCE
#include "header.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "language.h"
#include "app/app.h"
#include "app/queue.h"
#include "app/transfer_state.h"
#include "app/units.h"
#include "ui/panel.h"
#include "platform/wall_clock.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/layout.h"
#include "ui/parts.h"
#include "ui/screen_downloads.h"
#include "ui/screen_library.h"

void update_header_status(uint64_t now, bool battery_service) {
    if (now < app.header_status_at) return;
    app.header_status_at = now + 5000;

    u32 charge = 0;
    app.battery_percent = battery_service && R_SUCCEEDED(psmGetBatteryChargePercentage(&charge)) &&
                          charge <= 100 ? (int)charge : -1;

    FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");
    s64 available = 0, capacity = 0;
    app.sd_known = sd && R_SUCCEEDED(fsFsGetFreeSpace(sd, "/", &available)) &&
                   R_SUCCEEDED(fsFsGetTotalSpace(sd, "/", &capacity)) &&
                   capacity > 0 && available >= 0 && available <= capacity;
    app.sd_free = app.sd_known ? (uint64_t)available : 0;
    app.sd_capacity = app.sd_known ? (uint64_t)capacity : 0;
}

/* R7 header (board 01) in Hub's chrome (TOK-1 §5.3): a band 0–86 with a
 * 1 px line at 86 (x 30–1250). Left: the screen name (28, baseline 70) and a
 * grey counter (20) on the same baseline, or on the catalogue a banner in
 * place of the counter. Right, left to right: the downloads pill, SD, the update dot,
 * the clock, the battery. Nothing here takes focus or reacts to a button:
 * ZR, + and B do what the gear, «Пошук» and «‹ Назад» did. No frame depends
 * on ticks: the pill does not blink. */
/* The centre of the title's capitals: icons, the pill and the banner capsule
 * sit on it; words sit on the title's baseline. */
#define MIDDLE (TITLE_BASELINE - 10)
#define ON_BASELINE(font) (TITLE_BASELINE - TTF_FontAscent(font))
#define RIGHT_END 1240
#define GAP 24
#define PILL_H 44
#define PILL_EMPTY_W 80
#define PILL_BUSY_W 300

/* Whole decimal gigabytes (§3.5): «118 ГБ вільно», «SD —» when unknown. */
static void sd_status(char *out, size_t size) {
    const uint64_t gigabyte = UINT64_C(1000000000);
    if (!app.sd_known) {
        snprintf(out, size, "SD —");
        return;
    }
    snprintf(out, size, tr("%llu ГБ вільно"), (unsigned long long)(app.sd_free / gigabyte));
}

/* The battery, lying, as on the board: a body, a nub on the right, the
 * charge as a bar inside. */
static void battery_icon(int x, int middle, SDL_Color ink) {
    const int w = 26, h = 14, y = middle - h / 2;
    const int fill = (app.battery_percent * (w - 6) + 99) / 100;
    rect(x, y, w, h, ink);
    rect(x + 2, y + 2, w - 4, h - 4, theme.background);
    rect(x + 3, y + 3, fill, h - 6, ink);
    rect(x + w, y + 4, 3, h - 8, ink);
}

/* An SD card: a body with a cut top-right corner and three contacts. */
static void sd_icon(int x, int middle, SDL_Color ink) {
    const int w = 16, h = 20, y = middle - h / 2;
    rect(x, y + 4, w, h - 4, ink);
    rect(x, y, w - 5, 4, ink);
    for (int i = 0; i < 4; ++i) rect(x + w - 5 + i, y + 4 - i - 1, 1, i + 1, ink);
    rect(x + 2, y + 6, w - 4, h - 8, theme.background);
    for (int i = 0; i < 3; ++i) rect(x + 3 + i * 4, y + 2, 2, 5, ink);
}

/* A down arrow over a tray: the downloads icon of the pill. */
static void download_icon(int x, int middle, SDL_Color ink) {
    const int top = middle - 11;
    rect(x + 8, top, 4, 12, ink);
    for (int i = 0; i < 7; ++i) rect(x + 3 + i, top + 8 + i, 14 - 2 * i, 2, ink);
    rect(x, top + 17, 3, 6, ink);
    rect(x + 17, top + 17, 3, 6, ink);
    rect(x, top + 20, 20, 3, ink);
}

/* What the pill shows. Empty: nothing runs, nothing waits. */
typedef struct {
    bool busy;
    char name[CATALOG_TEXT];
    char state[48];
    SDL_Color ink;
    double share; /* 0..1 of the bar; < 0: no bar fill */
} Pill;

static void pill_state(Pill *pill) {
    memset(pill, 0, sizeof(*pill));
    pill->share = -1;
    bool now = app.download_busy || app.download_paused;
    /* DEF-34: failed rows are not downloads to come; with only them left
     * the header shows none. */
    size_t total = (now ? 1 : 0) + queue_runnable();
    if (!total) return;
    pill->busy = true;
    const DownloadRequest *first = &app.active_transfer;
    for (size_t i = 0; !now && i < app.queue_count; ++i)
        if (!app.queue[i].failed) {
            first = &app.queue[i];
            break;
        }
    /* An NXLoad update is never shown as a game download. */
    if (first->app_update) snprintf(pill->name, sizeof(pill->name), "%s", tr("Оновлення NXLoad"));
    else snprintf(pill->name, sizeof(pill->name), "%s", first->game_title[0] ? first->game_title : first->name);
    char head[24];
    snprintf(head, sizeof(head), "1/%zu", total);
    if (downloads_failed()) {
        snprintf(pill->state, sizeof(pill->state), "%s · %s", head, tr("помилка"));
        pill->ink = theme.error;
        pill->share = 0;
        return;
    }
    uint64_t have = atomic_load(&app.download.received), size = atomic_load(&app.download.total);
    if (now && size) pill->share = SDL_min(1.0, (double)have / (double)size);
    if (app.download_paused || !now) {
        snprintf(pill->state, sizeof(pill->state), "%s · %s", head, tr("пауза"));
        pill->ink = theme.text2;
        if (!now) snprintf(pill->state, sizeof(pill->state), "%s", head);
        return;
    }
    pill->ink = theme.download;
    if (pill->share >= 0) {
        char percent[16];
        format_percent(percent, sizeof(percent), pill->share * 100.0);
        snprintf(pill->state, sizeof(pill->state), "%s · %s", head, percent);
    } else {
        snprintf(pill->state, sizeof(pill->state), "%s", head);
    }
}

/* The downloads pill whose right edge is `right`; returns its left edge. */
static int draw_pill(int right) {
    Pill pill;
    pill_state(&pill);
    const int w = pill.busy ? PILL_BUSY_W : PILL_EMPTY_W, x = right - w, y = MIDDLE - PILL_H / 2;
    round_rect(x, y, w, PILL_H, PILL_H / 2, theme.surface);
    layout_box("chip@fr", x, y, w, PILL_H);
    ring(x, y, w, PILL_H, PILL_H / 2, 1, theme.line);
    const int pad = pill.busy ? 12 : 8;
    int glyph = draw_hint_glyph("ZR", x + pad + hint_glyph_width("ZR"), MIDDLE - 15, theme.text2);
    if (!pill.busy) {
        download_icon(right - 8 - 20, MIDDLE, theme.text);
        return x;
    }
    const int left = x + 12 + glyph + 10, inner_right = right - 18;
    const int small = TTF_FontHeight(app.small), text_y = MIDDLE - 3 - small / 2;
    int state_w = width_of(app.small, pill.state);
    right_text(app.small, pill.state, inner_right - state_w, text_y, state_w + 2, pill.ink);
    text(app.small, pill.name, left, text_y, inner_right - state_w - 10 - left, theme.text);
    /* The 4 px bar under them, inside the capsule. */
    const int bar_y = MIDDLE + 10, bar_w = inner_right - left;
    rect(left, bar_y, bar_w, 4, theme.track);
    if (pill.share > 0) rect(left, bar_y, (int)(bar_w * pill.share), 4, pill.ink);
    return x;
}

/* The left side: the screen name and its counter (or the catalogue banner). */
static void draw_title(int room_right) {
    const bool settings = app.settings_open, library = app.screen == LIBRARY && !settings;
    const char *name = settings ? "Налаштування" : library ? "Каталог" : "NXLoad";
    char counter[48] = "";
    if (settings) snprintf(counter, sizeof(counter), "NXLoad %s", NXLOAD_VERSION);
    else if (!library) snprintf(counter, sizeof(counter), "%s", NXLOAD_VERSION);
    else if (app.game_count) snprintf(counter, sizeof(counter), "%zu / %zu", app.game_index + 1, app.game_count);
    const int body_h = TTF_FontHeight(app.normal);
    name = tr(name);
    int name_w = width_of(app.large, name);
    text(app.large, name, TITLE_X, ON_BASELINE(app.large), name_w + 4, theme.text);
    /* GRID-1: the title leads the left flow (the banner follows it). */
    layout_box("text@f", TITLE_X, ON_BASELINE(app.large), name_w, TTF_FontHeight(app.large));
    int x = TITLE_X + name_w + 16;
    char banner[256];
    SDL_Color ink;
    if (library && library_banner(banner, sizeof(banner), &ink)) {
        /* The capsule when it fits; beside a busy pill the plain words, then
         * the small font, so «NSRoms не відповідає» stays whole. */
        int room = room_right - x, body_w = width_of(app.normal, banner);
        if (body_w + 32 <= room) {
            round_rect(x, MIDDLE - 18, body_w + 32, 36, 18, theme.surface);
            layout_box("chip@f", x, MIDDLE - 18, body_w + 32, 36);
            text(app.normal, banner, x + 16, MIDDLE - body_h / 2, body_w + 4, ink);
        } else if (body_w <= room) {
            text(app.normal, banner, x, ON_BASELINE(app.normal), room, ink);
        } else if (room > 48) {
            text(app.small, banner, x, ON_BASELINE(app.small), room, ink);
        }
        return;
    }
    if (counter[0]) text(app.normal, counter, x, ON_BASELINE(app.normal), room_right - x, theme.text2);
}

void draw_header(void) {
    rect(LINE_LEFT, HEADER_LINE_Y, LINE_WIDTH, 1, theme.line);
    int right = RIGHT_END;
    const int text_y = ON_BASELINE(app.normal);
    char label[48];
    if (app.battery_percent >= 0) {
        format_percent(label, sizeof(label), app.battery_percent);
        int w = width_of(app.normal, label);
        right_text(app.normal, label, right - w, text_y, w + 2, theme.text);
        right -= w + 8 + 29;
        battery_icon(right, MIDDLE, theme.text);
        right -= GAP;
    }
    WallTime at;
    if (wall_clock(time(NULL), &at)) {
        snprintf(label, sizeof(label), "%02d:%02d", at.hour, at.minute);
        int w = width_of(app.normal, label);
        right_text(app.normal, label, right - w, text_y, w + 2, theme.text);
        right -= w + GAP;
    }
    if (update_known() || app.update_ready) {
        icon_circle(right - 5, MIDDLE, 5, 5, theme.accent);
        right -= 10 + GAP;
    }
    sd_status(label, sizeof(label));
    int w = width_of(app.normal, label);
    right_text(app.normal, label, right - w, text_y, w + 2, app.sd_known ? theme.text : theme.text2);
    right -= w + 10 + 16;
    sd_icon(right, MIDDLE, theme.text2);
    /* GRID-1: the status (SD to the battery) leads the right flow, the pill
     * follows it; recorded as one box. */
    layout_box("text@fr", right, text_y, RIGHT_END - right, TTF_FontHeight(app.normal));
    right -= GAP;
    int pill_left = draw_pill(right);
    draw_title(pill_left - GAP);
}
