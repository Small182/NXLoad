#define _GNU_SOURCE
#include "screen_downloads.h"

#include <stdio.h>
#include <string.h>

#include "fichier.h"
#include "install.h"
#include "install_plan.h"
#include "language.h"
#include "app/auto_retry.h"
#include "app/file_name.h"
#include "app/history.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "app/selection.h"
#include "app/transfer_state.h"
#include "app/units.h"
#include "platform/log.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/toast.h"
#include "ui/widgets.h"
#include "ui/layout.h"
#include "ui/parts.h"

/* «Завантаження» (design README §2.7, boards 06, 07, 09): one tab at a time,
 * «Черга» (the «Зараз» card and the rows after it) or «Збережені» (the files
 * on microSD under the card's bar). Every size goes through app/units.h. */

#define LEFT 40
#define WIDTH 1200
#define TABS_Y CONTENT_TOP
#define CARD_Y 148
#define CARD_H 196
#define ROW_H LIST_ROW_H
#define ROW_PITCH LIST_ROW_PITCH
#define SAVED_TOP 206
#define SAVED_ROWS 6
#define BAR_X 140
#define BAR_W 680
#define SIZE_ROOM 120

bool downloads_failed(void) {
    return app.download_paused && !app.active_transfer.app_update &&
           (app.download.resume_blocked || app.download.keep_queued);
}

size_t downloads_other_sources(void) {
    const DownloadRequest *r = &app.active_transfer;
    /* RETRY-1: during the countdown A starts the same source again. */
    return downloads_failed() && !retry_waiting() && r->game_key[0] && r->catalog ? r->alternatives : 0;
}

const char *downloads_a_word(void) {
    if (app.download_paused)
        return !downloads_failed() ? "Продовжити" : downloads_other_sources() ? "Інше джерело" : "Повторити";
    if (network_download_active() && !app.active_transfer.app_update) return "Пауза";
    return NULL;
}

static bool network_row(const DownloadRequest *row) {
    return !row->unpack && !row->install_local && !row->app_update;
}

/* The format of a row's file, when its address or its name says it. */
static void row_format(const DownloadRequest *row, FileName *name) {
    char file[256];
    const char *slash = strrchr(row->url, '/');
    const char *start = slash ? slash + 1 : row->url;
    /* Only the name before «?» or «#», cut to the buffer: a bounded copy,
     * so gcc sees no truncated %s (-Wformat-truncation). */
    size_t length = strcspn(start, "?#");
    if (length >= sizeof(file)) length = sizeof(file) - 1;
    memcpy(file, start, length);
    file[length] = '\0';
    parse_file_name(file, name);
    if (!name->format[0]) parse_file_name(row->name, name);
}

static bool archive_format(const FileName *name) {
    return !strcmp(name->format, "RAR") || !strcmp(name->format, "ZIP");
}

/* What the row does when its turn comes: its last stage (pipeline.c). */
static const char *row_action(const DownloadRequest *row, const FileName *name) {
    if (row->unpack) return "розпакувати";
    if (row->install_local || row->install_after_download)
        return !row->install_local && queue_delete_nsp(row) ? "встановити й видалити" : "встановити";
    if (archive_format(name) && !row->homebrew_port) return "розпакувати";
    return "завантажити";
}

static int row_kind(const DownloadRequest *row, const FileName *name) {
    return row->kind ? row->kind : (int)name->kind;
}

/* Kind words of a queue row (FileKind order; an archive has none). */
static const char *const row_kinds[] = {"", "Base", "Update", "DLC", ""};

/* The row's marks, «Update · NSP», «DLC», «NSP» or empty (NXLDQ004 kind and
 * format; an older row falls back to what its file name says). */
static void row_marks(const DownloadRequest *row, const FileName *name, char *out, size_t size) {
    static const char *const formats[] = {"", "NSP", "XCI", "NSZ", ""};
    int kind = row_kind(row, name);
    const char *word = kind >= 0 && kind <= FILE_KIND_ARCHIVE ? row_kinds[kind] : "";
    const char *format = row->format && row->format < QUEUE_FORMAT_ARCHIVE ? formats[row->format] : name->format;
    snprintf(out, size, "%s%s%s", word, word[0] && format[0] ? " · " : "", format);
}

/* «Ферма мрії · Update v1.2.0» when the row knows its game and kind, else
 * the name it was queued with. */
static void row_title(const DownloadRequest *row, const FileName *name, char *out, size_t size) {
    int kind = row_kind(row, name);
    if (!row->game_title[0] || kind < FILE_KIND_BASE || kind > FILE_KIND_DLC) {
        snprintf(out, size, "%s", tr(row->name));
        return;
    }
    snprintf(out, size, "%.96s · %s%s%.23s", row->game_title, row_kinds[kind], row->version[0] ? " " : "", row->version);
}

static void draw_tabs(void) {
    char queue[64], saved[64];
    snprintf(queue, sizeof(queue), tr("Черга · %zu"), app.queue_count + (now_present() ? 1 : 0));
    snprintf(saved, sizeof(saved), tr("Збережені · %zu"), app.saved_count);
    /* HIST-1: «Історія» has no count: it is a record, not work to do. */
    int x = LEFT, middle = TABS_Y + 15;
    layout_box("glyph@f", x, TABS_Y, hint_glyph_width("L"), 30);
    x += draw_hint_glyph("L", x + hint_glyph_width("L"), TABS_Y, theme.text2) + 22;
    const char *labels[DOWNLOADS_TAB_COUNT] = {queue, saved, tr("Історія")};
    for (int i = 0; i < DOWNLOADS_TAB_COUNT; ++i) {
        bool active = i == app.downloads_tab;
        int width = width_of(app.normal, labels[i]);
        layout_box("tab@f", x, TABS_Y, width, 39);
        text(app.normal, labels[i], x, middle - TTF_FontHeight(app.normal) / 2, width + 2,
             active ? theme.text : theme.text2);
        if (active) rect(x, TABS_Y + 36, width, 3, theme.accent);
        x += width + (i + 1 < DOWNLOADS_TAB_COUNT ? 36 : 22);
    }
    draw_hint_glyph("R", x + hint_glyph_width("R"), TABS_Y, theme.text2);
}

/* «Позначено 2 · 4,0 ГБ» ending at `right`, the count in accent. */
static void draw_marked(int right, int y, size_t count, const char *size) {
    if (!count) return;
    char head[48], tail[48] = "";
    snprintf(head, sizeof(head), tr("Позначено %zu"), count);
    if (size) snprintf(tail, sizeof(tail), " · %s", size);
    int tail_width = width_of(app.small, tail), head_width = width_of(app.small, head);
    text(app.small, tail, right - tail_width, y, tail_width + 2, theme.text2);
    text(app.small, head, right - tail_width - head_width, y, head_width + 2, theme.accent);
}

/* The A box with its word, top right of the card; returns its width. */
static int card_action_width(const char *word) {
    return 24 + hint_glyph_width("A") + 12 + width_of(app.normal, tr(word)) + 24;
}

static void draw_card_action(int right, int y, const char *word, SDL_Color fill) {
    const char *label = tr(word);
    int glyph = hint_glyph_width("A"), width = card_action_width(word);
    round_rect(right - width, y, width, 60, CORNER, fill);
    layout_box("button@r", right - width, y, width, 60);
    draw_hint_glyph("A", right - width + 24 + glyph, y + 15, theme.text);
    text(app.normal, label, right - width + 24 + glyph + 12, y + 30 - TTF_FontHeight(app.normal) / 2,
         width_of(app.normal, label) + 2, theme.text);
}

/* This transfer's stages only: done is a filled dot, the current one an
 * accent dot with accent text, the next a hollow ring with grey text. */
static void draw_stages(int x, int middle, SDL_Color current_ink) {
    const DownloadRequest *now = &app.active_transfer;
    FileName name;
    row_format(now, &name);
    const char *stages[4];
    size_t count = 0, current = 0;
    unsigned stage = transfer_stage();
    bool network = network_row(now), archive = archive_format(&name) || app.download.stage_archive;
    if (network) {
        stages[count++] = "Адреса";
        /* «Завантаження» is the screen's own name in English («Downloads»). */
        stages[count++] = language_english() ? "Download" : "Завантаження";
    }
    if (now->unpack || (network && archive && (now->install_after_download || !now->homebrew_port)))
        stages[count++] = "Розпакування";
    if (now->install_local || now->install_after_download) stages[count++] = "Встановлення";
    if (!count) return;
    uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
    if (network && stage == 0) current = app.download_busy && !have && !total ? 0 : 1;
    else if (stage == 1) current = network ? 2 : 0;
    else if (stage == 2) current = count - 1;
    if (current >= count) current = count - 1;
    for (size_t i = 0; i < count; ++i) {
        if (i) {
            rect(x, middle, 24, 1, theme.text3);
            x += 36;
        }
        SDL_Color ink = i < current ? theme.text : i == current ? current_ink : theme.text3;
        icon_circle(x + 4, middle, 4, i <= current ? 4 : 1, ink);
        const char *label = tr(stages[i]);
        int width = width_of(app.small, label);
        text(app.small, label, x + 16, middle - TTF_FontHeight(app.small) / 2, width + 2,
             i == current ? current_ink : theme.text2);
        x += 16 + width + 12;
    }
}

/* The row's format alone, «NSP» or empty (row_marks without the kind). */
static const char *row_format_text(const DownloadRequest *row, const FileName *name) {
    switch (row->format) {
    case QUEUE_FORMAT_NSP: return "NSP";
    case QUEUE_FORMAT_XCI: return "XCI";
    case QUEUE_FORMAT_NSZ: return "NSZ";
    default: return name->format;
    }
}

/* DEF-35: «Залишилось …» held steady (app/units.h eta_hold) for the card
 * and the screen-off card alike: one hold, keyed by the transfer and its
 * stage, on the frame clock. */
static EtaHold eta_shown;

static void shown_eta(char *out, size_t size, uint64_t have, uint64_t total, unsigned stage) {
    uint64_t key = 1469598103934665603u ^ stage;
    for (const char *c = app.active_transfer.url; *c; ++c) key = (key ^ (unsigned char)*c) * 1099511628211u;
    uint64_t seconds = (uint64_t)SDL_min(359999.0, (total - have) / app.speed + 0.99);
    format_eta(out, size, eta_hold(&eta_shown, key, seconds, SDL_GetTicks64()));
}

/* DEF-31, spec v2 line 185: the screen-off picture. Black, and on it a small
 * card in low ink that moves every 30 s so no pixel stays lit for long: the
 * title, kind and percent, a bar in the download colour, speed and time left
 * when known, the queued count. With nothing running, one status line. The
 * spot comes from the frame clock (desktop shots stay the same on every run)
 * and keeps the card on the column grid inside the content zone. */
#define OFF_W 384
#define OFF_H 168

static void screen_off_spot(int height, int *x, int *y) {
    uint64_t spot = SDL_GetTicks64() / 30000;
    *x = 40 + (int)(spot * 5 % 9) * 102;
    *y = CONTENT_TOP + (int)(spot * 3 % 7) * ((CONTENT_BOTTOM - CONTENT_TOP - height) / 6);
}

void draw_screen_off(void) {
    const Theme *ink = &theme_oled;
    bool running = app.download_busy && !app.download_paused;
    int x, y;
    if (!running) {
        char status[96];
        snprintf(status, sizeof(status), "%s",
                 tr(downloads_failed() ? "Не вдалося" : app.download_paused ? "На паузі" : "Завантажень немає"));
        if (app.queue_count) {
            char queued[48];
            snprintf(queued, sizeof(queued), tr("%zu у черзі"), app.queue_count);
            snprintf(status + strlen(status), sizeof(status) - strlen(status), " · %s", queued);
        }
        screen_off_spot(TTF_FontHeight(app.small) + 2 * LAYOUT_INSET_CARD, &x, &y);
        layout_box("card", x, y, OFF_W, TTF_FontHeight(app.small) + 2 * LAYOUT_INSET_CARD);
        text(app.small, status, x + LAYOUT_INSET_CARD, y + LAYOUT_INSET_CARD, OFF_W - 2 * LAYOUT_INSET_CARD, ink->text2);
        return;
    }
    screen_off_spot(OFF_H, &x, &y);
    layout_box("card", x, y, OFF_W, OFF_H);
    const int left = x + LAYOUT_INSET_CARD, width = OFF_W - 2 * LAYOUT_INSET_CARD, small = TTF_FontHeight(app.small);
    char title[160] = "Оновлення NXLoad", line[128] = "", piece[64];
    if (!app.active_transfer.app_update) {
        FileName name;
        row_format(&app.active_transfer, &name);
        row_title(&app.active_transfer, &name, title, sizeof(title));
        /* The kind once: the title has it when it names the game. */
        int kind = row_kind(&app.active_transfer, &name);
        if (app.active_transfer.game_title[0] && kind >= FILE_KIND_BASE && kind <= FILE_KIND_DLC)
            snprintf(line, sizeof(line), "%s", row_format_text(&app.active_transfer, &name));
        else
            row_marks(&app.active_transfer, &name, line, sizeof(line));
    }
    int top = y + LAYOUT_INSET_CARD;
    text(app.normal, title, left, top, width, ink->text2);
    top += TTF_FontHeight(app.normal) + 8;
    uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
    if (total) {
        format_percent(piece, sizeof(piece), SDL_min(100.0, 100.0 * have / total));
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", line[0] ? " · " : "", piece);
    }
    text(app.small, line, left, top, width, ink->text2);
    top += small + 12;
    rect(left, top, width, 6, ink->track);
    if (total) rect(left, top, (int)(width * SDL_min(1.0, (double)have / total)), 6, ink->download);
    top += 6 + 12;
    line[0] = '\0';
    unsigned stage = transfer_stage();
    if (app.speed > 0 && app.speed_stage == stage) {
        format_speed(line, sizeof(line), app.speed);
        if (total && have < total) {
            char eta[48];
            shown_eta(eta, sizeof(eta), have, total, stage);
            snprintf(piece, sizeof(piece), tr("Залишилось %s"), eta);
            snprintf(line + strlen(line), sizeof(line) - strlen(line), " · %s", piece);
        }
    }
    if (app.queue_count) {
        snprintf(piece, sizeof(piece), tr("%zu у черзі"), app.queue_count);
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", line[0] ? " · " : "", piece);
    }
    text(app.small, line, left, top, width, ink->text2);
}

/* The grey line under the bar: «42 % · 1,8 з 4,2 ГБ · 6,4 МБ/с · DLArchive · NSP»,
 * «Залишилось ≈ 6 хв» on the right while the speed is known. */
static void draw_progress_line(int x, int y, int right, unsigned stage, bool copying) {
    uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
    char line[256] = "", piece[64], have_text[32], total_text[32];
    bool speed_known = app.download_busy && app.speed > 0 && app.speed_stage == stage;
    if (total) {
        format_percent(piece, sizeof(piece), SDL_min(100.0, 100.0 * have / total));
        int width = width_of(app.small, piece);
        text(app.small, piece, x, y, width + 2, theme.text);
        x += width;
        format_bytes(have_text, sizeof(have_text), have);
        format_bytes(total_text, sizeof(total_text), total);
        size_t lead = (size_t)snprintf(line, sizeof(line), " · ");
        snprintf(line + lead, sizeof(line) - lead, tr("%s з %s"), have_text, total_text);
    } else if (copying) {
        snprintf(line, sizeof(line), "%s", tr("Додавання файлів до папки switch…"));
    } else if (app.download_busy && stage == 2) {
        snprintf(line, sizeof(line), "%s", tr("Перевірка пакета…"));
    } else if (have) {
        format_bytes(line, sizeof(line), have);
    } else if (app.download_busy && stage == 0) {
        snprintf(line, sizeof(line), "%s",
                 tr(app.active_transfer.app_update ? "Отримання файлу оновлення…" : "Запит адреси файлу…"));
    }
    if (speed_known) {
        format_speed(piece, sizeof(piece), app.speed);
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", line[0] ? " · " : "", piece);
    }
    FileName name;
    row_format(&app.active_transfer, &name);
    if (network_row(&app.active_transfer))
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", line[0] ? " · " : "",
                 host_label(app.active_transfer.source));
    if (name.format[0])
        snprintf(line + strlen(line), sizeof(line) - strlen(line), "%s%s", line[0] ? " · " : "", name.format);
    int eta_room = 0;
    if (speed_known && have < total) {
        char eta[48];
        shown_eta(eta, sizeof(eta), have, total, stage);
        snprintf(piece, sizeof(piece), tr("Залишилось %s"), eta);
        eta_room = width_of(app.small, piece) + 2;
        right_text(app.small, piece, right - eta_room, y, eta_room, theme.text2);
        eta_room += 24;
    }
    text(app.small, line, x, y, right - eta_room - x, theme.text2);
}

/* «Зараз»: the transfer that runs or is paused, or the error card (F1) when
 * it stopped on an error. Gone as soon as nothing runs: no stale card. */
static void draw_now(void) {
    bool failed = downloads_failed(), focused = app.downloads_tab == TAB_QUEUE && now_focused();
    SDL_Color fill = mix(focused ? theme.surface2 : theme.surface, theme.error, failed ? 12 : 0);
    round_rect(LEFT, CARD_Y, WIDTH, CARD_H, CORNER, fill);
    layout_box("card", LEFT, CARD_Y, WIDTH, CARD_H);
    if (failed) ring(LEFT, CARD_Y, WIDTH, CARD_H, CORNER, 1, theme.error);
    if (focused) focus_ring(LEFT, CARD_Y, WIDTH, CARD_H, CORNER);
    /* Accent and error text only on background or surface; the raised card takes text. */
    SDL_Color strong = focused ? theme.text : theme.accent, alarm = focused ? theme.text : theme.error;
    const int x = LEFT + LAYOUT_INSET_CARD, right = LEFT + WIDTH - LAYOUT_INSET_CARD, small = TTF_FontHeight(app.small);
    const char *word = downloads_a_word();
    int action_room = 0;
    if (word) {
        draw_card_action(right, CARD_Y + 20, word, focused ? theme.surface : theme.surface2);
        action_room = card_action_width(word) + 24;
    }
    unsigned stage = transfer_stage();
    bool copying = app.download_busy && stage == 1 && atomic_load(&app.download.copying_port_files);
    if (failed) {
        icon_circle(x + 9, CARD_Y + 30, 9, 2, alarm);
        rect(x + 8, CARD_Y + 24, 2, 8, alarm);
        rect(x + 8, CARD_Y + 34, 2, 2, alarm);
        char state[96] = "Не вдалося";
        int state_room = 300;
        if (retry_waiting()) {
            snprintf(state, sizeof(state), tr("Повтор через %u с · спроба %u з %u"),
                     retry_seconds_left(SDL_GetTicks64()), retry_attempt(), RETRY_ATTEMPTS);
            state_room = right - x - 26 - action_room;
        }
        text(app.small, state, x + 26, CARD_Y + 30 - small / 2, state_room, alarm);
    } else {
        const char *state = app.download_paused ? "на паузі" : stage == 2 ? "встановлюється" :
                            stage == 1 ? "розпаковується" : "завантажується";
        // INST-1: a package of several parts names the one installing: «Частина 2 з 3 · Оновлення v65536».
        char part[96];
        const uint64_t packed = atomic_load(&app.download.install_part);
        if (!app.download_paused && stage == 2 && INSTALL_PART_COUNT(packed) > 1) {
            const unsigned type = INSTALL_PART_TYPE(packed);
            const uint32_t version = INSTALL_PART_VERSION(packed);
            int used = snprintf(part, sizeof(part), tr("Частина %u з %u"), INSTALL_PART_NUMBER(packed),
                                INSTALL_PART_COUNT(packed));
            if (used > 0 && (size_t)used < sizeof(part))
                snprintf(part + used, sizeof(part) - (size_t)used, " · %s", tr(type == PLAN_META_APPLICATION ? "Гра" :
                         type == PLAN_META_PATCH ? "Оновлення" : "DLC"));
            if (version && type != PLAN_META_APPLICATION) {
                size_t length = strlen(part);
                snprintf(part + length, sizeof(part) - length, " v%u", (unsigned)version);
            }
            state = part;
        }
        char head[48];
        snprintf(head, sizeof(head), "%s · ", tr("Зараз"));
        int head_width = width_of(app.small, head);
        text(app.small, head, x, CARD_Y + 30 - small / 2, head_width + 2, theme.text2);
        text(app.small, state, x + head_width, CARD_Y + 30 - small / 2, 300,
             app.download_paused ? theme.text2 : strong);
    }
    char title[160] = "Оновлення NXLoad", marks[32] = "";
    int title_x = x;
    if (!app.active_transfer.app_update) {
        FileName name;
        row_format(&app.active_transfer, &name);
        row_marks(&app.active_transfer, &name, marks, sizeof(marks));
        row_title(&app.active_transfer, &name, title, sizeof(title));
        int width = pill(x, CARD_Y + 50 + TTF_FontHeight(app.normal) / 2, marks,
                         focused ? theme.surface : theme.surface2, theme.text2);
        if (width) title_x += width + 16;
    }
    text(app.normal, title, title_x, CARD_Y + 50, right - title_x - action_room, theme.text);
    if (failed) {
        /* When A opens another source, the result's own «· A — повторити» would
           name A for what A does not do: the retry is under + then. */
        char result[256];
        snprintf(result, sizeof(result), "%s", tr_result(app.download.result));
        char *hint = downloads_other_sources() ? strstr(result, " · A — ") : NULL;
        if (hint) *hint = '\0';
        text(app.normal, result, x, CARD_Y + 96, right - x, theme.text);
        /* The HTTP codes only when the host gave them. */
        char detail[96] = "";
        if (app.download.api_http) snprintf(detail, sizeof(detail), "API HTTP %ld", app.download.api_http);
        if (app.download.http)
            snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), tr("%sфайл HTTP %ld"),
                     detail[0] ? " · " : "", app.download.http);
        size_t others = downloads_other_sources();
        if (others) {
            static const char *const forms[] = {"ще %zu джерело", "ще %zu джерела", "ще %zu джерел"};
            char more[48];
            snprintf(more, sizeof(more), tr(forms[plural_form(others)]), others);
            snprintf(detail + strlen(detail), sizeof(detail) - strlen(detail), "%s%s", detail[0] ? " · " : "", more);
        }
        text(app.small, detail, x, CARD_Y + 134, right - x, theme.text3);
        return;
    }
    draw_stages(x, CARD_Y + 104, strong);
    /* The bar: progress, or a moving marker while unpacking has no total. */
    uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
    const int bar_y = CARD_Y + 132, bar_w = right - x, marker = 172;
    rect(x, bar_y, bar_w, 8, theme.track);
    if (app.download_busy && stage == 1 && !total) {
        int travel = bar_w - marker, offset = (int)(SDL_GetTicks64() / 8 % (2 * travel));
        rect(x + SDL_min(offset, 2 * travel - offset), bar_y, marker, 8, theme.download);
    } else if (total) {
        rect(x, bar_y, (int)(bar_w * SDL_min(1.0, (double)have / total)), 8,
             app.download_paused ? theme.text3 : theme.download);
    }
    draw_progress_line(x, CARD_Y + 154, right, stage, copying);
}

static void draw_queue_row(size_t i, int y, size_t number, bool focused) {
    const DownloadRequest *row = &app.queue[i];
    round_rect(LEFT, y, WIDTH, ROW_H, CORNER, focused ? theme.surface2 : theme.surface);
    layout_box("row/list", LEFT, y, WIDTH, ROW_H);
    if (focused) focus_ring(LEFT, y, WIDTH, ROW_H, CORNER);
    int middle = y + ROW_H / 2, x = LEFT + 20;
    mark_box(x, middle, queue_row_marked(i));
    char label[24];
    snprintf(label, sizeof(label), "%zu", number);
    text(app.normal, label, x + 44, middle - TTF_FontHeight(app.normal) / 2, 40, theme.text2);
    x += 96;
    FileName name;
    row_format(row, &name);
    char marks[32], title[160];
    row_marks(row, &name, marks, sizeof(marks));
    row_title(row, &name, title, sizeof(title));
    int width = pill(x, middle, marks, focused ? theme.surface : theme.surface2, theme.text2);
    if (width) x += width + 16;
    /* «DataNodes · 1,1 ГБ · встановити»: no size when the page did not know it. */
    char right[128], size_text[32] = "";
    if (row->bytes) format_bytes(size_text, sizeof(size_text), row->bytes);
    snprintf(right, sizeof(right), "%s%s%s%s%s", network_row(row) ? host_label(row->source) : "",
             network_row(row) ? " · " : "", size_text, size_text[0] ? " · " : "", tr(row_action(row, &name)));
    int right_width = SDL_min(width_of(app.small, right) + 2, 420);
    right_text(app.small, right, LEFT + WIDTH - 20 - right_width, middle - TTF_FontHeight(app.small) / 2,
               right_width, theme.text2);
    int room = LEFT + WIDTH - 20 - right_width - 24 - x;
    uint64_t data = shown_row_bytes(row);
    SDL_Color ink = focused ? theme.text : theme.text2;
    if (row->failed) {
        /* DEF-34: a failed row: the error mark and why, on one line under
         * the title; after a restart the reason is not known. */
        SDL_Color alarm = focused ? theme.text : theme.error;
        int line_y = y + 36, mark_y = line_y + TTF_FontHeight(app.small) / 2;
        const char *reason = failed_row_reason(row);
        text(app.normal, title, x, y + 6, room, ink);
        icon_circle(x + 7, mark_y, 7, 2, alarm);
        rect(x + 6, mark_y - 4, 2, 5, alarm);
        rect(x + 6, mark_y + 2, 2, 2, alarm);
        text(app.small, reason ? tr_result(reason) : tr("Не вдалося · A — повторити"), x + 22, line_y, room - 22,
             alarm);
    } else if (data) {
        char size[32], line[64];
        format_bytes(size, sizeof(size), data);
        snprintf(line, sizeof(line), tr("завантажено %s"), size);
        text(app.normal, title, x, y + 6, room, ink);
        text(app.small, line, x, y + 36, room, theme.text2);
    } else {
        text(app.normal, title, x, middle - TTF_FontHeight(app.normal) / 2, room, ink);
    }
}

/* DEF-33: the notice is the content band's last line, wholly above the
 * footer divider (it was drawn at 636 and the divider at 646 crossed it).
 * While a notice shows, a list that would reach its line gives up its last
 * rows to it, with a row gap between them. */
static const char *downloads_notice(void) {
    return SDL_GetTicks64() < app.deleted_until ? "Файл видалено" : app.notice;
}

static int notice_top(void) {
    return CONTENT_BOTTOM - TTF_FontHeight(app.small);
}

static size_t rows_above_notice(int top, size_t rows) {
    if (!downloads_notice()[0]) return rows;
    while (rows > 1 && top + (int)rows * ROW_PITCH - (ROW_PITCH - ROW_H) > notice_top() - (ROW_PITCH - ROW_H))
        --rows;
    return rows;
}

static void draw_queue(void) {
    bool now = app.download_busy || app.download_paused;
    if (now) draw_now();
    if (!now && !app.queue_count) {
        centered_text(app.normal, "Черга порожня. Файли додаються на сторінці гри", LEFT, 300, WIDTH, theme.text2);
        draw_control_hints(app.small, tr("B  Назад"), LEFT, 344, WIDTH, theme.text2, HINTS_CENTER);
        return;
    }
    if (!app.queue_count) return;
    int label_y = now ? CARD_Y + CARD_H + 16 : CARD_Y + 6, top = label_y + 30;
    size_t rows = rows_above_notice(top, now ? 3 : 6);
    text(app.small, "Далі в черзі", LEFT, label_y, 600, theme.text2);
    draw_marked(LEFT + WIDTH, label_y, queue_mark_count(), NULL);
    bool rows_focused = app.downloads_tab == TAB_QUEUE && !now_focused();
    size_t first = first_visible(app.queue_index, rows);
    for (size_t i = first; i < app.queue_count && i < first + rows; ++i)
        draw_queue_row(i, top + (int)(i - first) * ROW_PITCH, i + (now ? 2 : 1),
                       rows_focused && i == app.queue_index);
}

/* microSD: the whole card, what is used on it, and the saved files' share of
 * that in accent; «■ 14 файлів · 19,6 ГБ · вільно 118 ГБ з 256 ГБ». */
static void draw_sd_bar(uint64_t saved_bytes) {
    const int middle = CARD_Y + 22, small = TTF_FontHeight(app.small);
    bool known = app.sd_known && app.sd_capacity;
    text(app.small, "microSD", LEFT, middle - small / 2, BAR_X - LEFT - 12, theme.text2);
    rect(BAR_X, middle - 4, BAR_W, 8, theme.track);
    if (known) {
        uint64_t used = app.sd_capacity > app.sd_free ? app.sd_capacity - app.sd_free : 0;
        uint64_t saved = SDL_min(saved_bytes, used);
        int used_w = (int)((double)BAR_W * used / app.sd_capacity);
        int saved_w = (int)((double)BAR_W * saved / app.sd_capacity);
        if (saved && saved_w < 3) saved_w = SDL_min(3, used_w);
        rect(BAR_X, middle - 4, used_w - saved_w, 8, theme.text3);
        rect(BAR_X + used_w - saved_w, middle - 4, saved_w, 8, theme.accent);
    }
    static const char *const files[] = {"%zu файл", "%zu файли", "%zu файлів"};
    char legend[160], size[32];
    snprintf(legend, sizeof(legend), tr(files[plural_form(app.saved_count)]), app.saved_count);
    format_bytes(size, sizeof(size), saved_bytes);
    snprintf(legend + strlen(legend), sizeof(legend) - strlen(legend), " · %s", size);
    if (known) {
        char free_text[32], capacity[32], part[96];
        format_bytes(free_text, sizeof(free_text), app.sd_free);
        format_bytes(capacity, sizeof(capacity), app.sd_capacity);
        snprintf(part, sizeof(part), tr("вільно %s з %s"), free_text, capacity);
        snprintf(legend + strlen(legend), sizeof(legend) - strlen(legend), " · %s", part);
    }
    int room = LEFT + WIDTH - (BAR_X + BAR_W + 44);
    int width = SDL_min(width_of(app.small, legend) + 2, room);
    right_text(app.small, legend, LEFT + WIDTH - width, middle - small / 2, width, theme.text2);
    rect(LEFT + WIDTH - width - 22, middle - 7, 14, 14, theme.accent);
}

static void draw_saved_row(size_t i, int y, int width, bool focused) {
    const SavedFile *file = &app.saved[i];
    round_rect(LEFT, y, width, ROW_H, CORNER, focused ? theme.surface2 : theme.surface);
    layout_box("row/list", LEFT, y, width, ROW_H);
    if (focused) focus_ring(LEFT, y, width, ROW_H, CORNER);
    int middle = y + ROW_H / 2, x = LEFT + 20;
    mark_box(x, middle, saved_file_marked(i));
    x += 44;
    FileName name;
    parse_file_name(file->file, &name);
    /* Names line up after a 64 px label column; a wider label pushes its own. */
    int pill_width = pill(x, middle, name.format, focused ? theme.surface : theme.surface2, theme.text2);
    x += SDL_max(64, pill_width) + 16;
    /* 0: refresh_saved() could not stat the file (or it is empty): no size. */
    char size[32] = "";
    if (file->bytes) format_bytes(size, sizeof(size), file->bytes);
    int size_x = LEFT + width - 20 - SIZE_ROOM;
    if (size[0]) right_text(app.normal, size, size_x, middle - TTF_FontHeight(app.normal) / 2, SIZE_ROOM, theme.text2);
    int room = size_x - 24 - x;
    char detail[128];
    file_name_detail(&name, detail, sizeof(detail));
    SDL_Color ink = focused ? theme.text : theme.text2;
    /* The middle goes, never the start or the end; the raw name is in A's dialog. */
    const char *shown = cut_middle(app.normal, name.name, room);
    if (detail[0]) {
        text(app.normal, shown, x, y + 6, room + 4, ink);
        text(app.small, detail, x, y + 36, room, theme.text3);
    } else {
        text(app.normal, shown, x, middle - TTF_FontHeight(app.normal) / 2, room + 4, ink);
    }
}

static void draw_saved(void) {
    uint64_t saved_bytes = 0, marked_bytes = 0;
    for (size_t i = 0; i < app.saved_count; ++i) saved_bytes += app.saved[i].bytes;
    draw_sd_bar(saved_bytes);
    size_t marked = saved_mark_count(&marked_bytes);
    if (marked) {
        char size[32];
        format_bytes(size, sizeof(size), marked_bytes);
        draw_marked(LEFT + WIDTH, TABS_Y + 15 - TTF_FontHeight(app.small) / 2, marked, size);
    }
    if (!app.saved_count) {
        centered_text(app.normal, "Тут з'являться завантажені файли", LEFT, 300, WIDTH, theme.text2);
        draw_control_hints(app.small, tr("L  Черга"), LEFT, 344, WIDTH, theme.text2, HINTS_CENTER);
        return;
    }
    size_t rows = rows_above_notice(SAVED_TOP, SAVED_ROWS);
    bool scroll = app.saved_count > rows;
    int width = scroll ? WIDTH - 12 : WIDTH;
    size_t first = first_visible(app.saved_index, rows);
    for (size_t i = first; i < app.saved_count && i < first + rows; ++i)
        draw_saved_row(i, SAVED_TOP + (int)(i - first) * ROW_PITCH, width, app.downloads_tab == TAB_SAVED && i == app.saved_index);
    if (scroll) {
        int track = (int)rows * ROW_PITCH - (ROW_PITCH - ROW_H);
        int thumb = SDL_max(24, track * (int)rows / (int)app.saved_count);
        int top = (int)((double)(track - thumb) * first / (app.saved_count - rows));
        rect(LEFT + WIDTH - 4, SAVED_TOP + top, 4, thumb, theme.text3);
        layout_box("scrollbar", LEFT + WIDTH - 4, SAVED_TOP, 4, track);
    }
}

/* HIST-1: the state mark of a history row, centred on (x, middle): a tick
 * (done), a ring with «!» (failed, given up) or a ring with a dash
 * (cancelled). */
static void history_mark(int x, int middle, HistoryResult result) {
    if (result == HISTORY_DONE) {
        SDL_SetRenderDrawColor(app.renderer, theme.done.r, theme.done.g, theme.done.b, theme.done.a);
        for (int d = -1; d <= 1; ++d) {
            SDL_RenderDrawLine(app.renderer, x - 6, middle + d, x - 2, middle + 4 + d);
            SDL_RenderDrawLine(app.renderer, x - 2, middle + 4 + d, x + 6, middle - 4 + d);
        }
        return;
    }
    SDL_Color ink = result == HISTORY_CANCELLED ? theme.text3 : theme.error;
    icon_circle(x, middle, 9, 2, ink);
    if (result == HISTORY_CANCELLED) {
        rect(x - 4, middle - 1, 8, 2, ink);
        return;
    }
    rect(x - 1, middle - 5, 2, 6, ink);
    rect(x - 1, middle + 3, 2, 2, ink);
}

/* «Ферма мрії · Update v1.2.0» when the entry knows its game and kind, else
 * the name it was queued with. */
static void history_title(const HistoryEntry *entry, char *out, size_t size) {
    if (!entry->game_title[0] || entry->kind < FILE_KIND_BASE || entry->kind > FILE_KIND_DLC) {
        snprintf(out, size, "%s", entry->name);
        return;
    }
    snprintf(out, size, "%.*s · %s%s%.23s", log_cut(entry->game_title, 96), entry->game_title,
             row_kinds[entry->kind], entry->version[0] ? " " : "", entry->version);
}

/* What happened, in the row's second line («Скасовано», the failure). */
static const char *history_result_text(const HistoryEntry *entry) {
    switch (entry->result) {
    case HISTORY_DONE: return tr("Завершено");
    case HISTORY_CANCELLED: return tr("Скасовано");
    case HISTORY_GAVE_UP: return tr("Не вдалося після 10 спроб");
    default: return entry->reason[0] ? tr_result(entry->reason) : tr("Не вдалося");
    }
}

static void draw_history_row(const HistoryEntry *entry, int y, int width, bool focused) {
    round_rect(LEFT, y, width, ROW_H, CORNER, focused ? theme.surface2 : theme.surface);
    layout_box("row/list", LEFT, y, width, ROW_H);
    if (focused) focus_ring(LEFT, y, width, ROW_H, CORNER);
    int middle = y + ROW_H / 2, x = LEFT + 20;
    history_mark(x + 10, middle, (HistoryResult)entry->result);
    x += 44;
    char size[32] = "";
    if (entry->bytes) format_bytes(size, sizeof(size), entry->bytes);
    int size_x = LEFT + width - 20 - SIZE_ROOM;
    if (size[0]) right_text(app.normal, size, size_x, middle - TTF_FontHeight(app.normal) / 2, SIZE_ROOM, theme.text2);
    int room = size_x - 24 - x;
    char title[CATALOG_TEXT + 64], when[48] = "";
    history_title(entry, title, sizeof(title));
    text(app.normal, cut_middle(app.normal, title, room), x, y + 6, room + 4, focused ? theme.text : theme.text2);
    /* «сьогодні о 14:05 · Скасовано»: the failure in the error colour. */
    bool failed = entry->result == HISTORY_FAILED || entry->result == HISTORY_GAVE_UP;
    if (when_text((time_t)entry->at, true, when, sizeof(when))) strcat(when, " · ");
    int when_width = SDL_min(width_of(app.small, when), room);
    text(app.small, when, x, y + 36, when_width + 2, theme.text3);
    text(app.small, history_result_text(entry), x + when_width, y + 36, room - when_width,
         failed ? (focused ? theme.text : theme.error) : theme.text3);
}

static void draw_history(void) {
    size_t count = history_count();
    if (!count) {
        centered_text(app.normal, "Історія порожня", LEFT, 300, WIDTH, theme.text2);
        return;
    }
    /* Where the other tabs have the card or the microSD bar: how full the
     * record is (the oldest entry leaves at the cap). */
    char line[64];
    snprintf(line, sizeof(line), tr("Записів: %zu з %d"), count, DOWNLOAD_HISTORY_LIMIT);
    text(app.small, line, LEFT, CARD_Y + 22 - TTF_FontHeight(app.small) / 2, 600, theme.text2);
    size_t rows = rows_above_notice(SAVED_TOP, SAVED_ROWS), focus = history_focus();
    bool scroll = count > rows;
    int width = scroll ? WIDTH - 12 : WIDTH;
    size_t first = first_visible(focus, rows);
    for (size_t i = first; i < count && i < first + rows; ++i)
        draw_history_row(history_entry(i), SAVED_TOP + (int)(i - first) * ROW_PITCH, width, i == focus);
    if (scroll) {
        int track = (int)rows * ROW_PITCH - (ROW_PITCH - ROW_H);
        int thumb = SDL_max(24, track * (int)rows / (int)count);
        int top = (int)((double)(track - thumb) * first / (count - rows));
        rect(LEFT + WIDTH - 4, SAVED_TOP + top, 4, thumb, theme.text3);
        layout_box("scrollbar", LEFT + WIDTH - 4, SAVED_TOP, 4, track);
    }
}

void draw_downloads(void) {
    draw_tabs();
    if (app.downloads_tab == TAB_QUEUE) draw_queue();
    else if (app.downloads_tab == TAB_SAVED) draw_saved();
    else draw_history();
    const char *notice = downloads_notice();
    /* The notice stops before the toast stack (§2.11). */
    int notice_width = toast_visible() ? SDL_min(WIDTH, toast_left(TOAST_RIGHT) - LEFT - 18) : WIDTH;
    text(app.small, notice, LEFT, notice_top(), notice_width, theme.text2);
}
