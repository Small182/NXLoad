#define _GNU_SOURCE
#include "screen_settings.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "settings.h"
#include "app/view.h"
#include "platform/wall_clock.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/input_settings.h"
#include "ui/parts.h"
#include "ui/widgets.h"

/* R6 Settings (design README §2.10, board 15-settings.png). The old header
 * stays above until R7, so the board's rows sit 24 px lower. */
#define TITLE_Y 84
#define TABS_Y 128
#define LIST_X 40
#define LIST_W 720
#define LIST_Y 180
#define ROW_H 64
#define ROW_PITCH 80
/* The footer (hints.c) starts at y 662. */
#define FOOTER_TOP 650
#define BUTTON_H 56
#define PANEL_X 784
#define PANEL_W 456
#define PANEL_H 440
#define PANEL_PAD 26

static const char *const on = "Увімкнено", *const off = "Вимкнено";

static const char *row_label(SettingRow row) {
    switch (row) {
    case SETTINGS_RAR: return "Видаляти архів після розпакування";
    case SETTINGS_NSROMS: return "NSRoms";
    case SETTINGS_ROMSHQ: return "ROMsHQ";
    case SETTINGS_ROMSNS: return "ROMsNS";
    case SETTINGS_AUTO_CATALOG: return "Оновлювати щодня";
    case SETTINGS_REFRESH_CATALOG: return "Оновити всі каталоги зараз";
    case SETTINGS_THEME: return "Тема";
    case SETTINGS_LANGUAGE: return "Мова";
    case SETTINGS_INITIAL_SORT: return "Початкове сортування";
    case SETTINGS_UPDATE: return "Перевірити оновлення";
    default: return "";
    }
}

static const char *row_value(SettingRow row) {
    switch (row) {
    case SETTINGS_RAR: return app.settings.delete_rar ? on : off;
    case SETTINGS_NSROMS: return app.settings.source_enabled[CATALOG_NSROMS] ? on : off;
    case SETTINGS_ROMSHQ: return app.settings.source_enabled[CATALOG_ROMSHQ] ? on : off;
    case SETTINGS_ROMSNS: return app.settings.source_enabled[CATALOG_ROMSNS] ? on : off;
    case SETTINGS_AUTO_CATALOG: return app.settings.auto_catalog ? on : off;
    /* «Темна» is the OLED theme: theme_oled's background is #000000. */
    case SETTINGS_THEME: return app.settings.light_theme ? "Світла" : "OLED";
    case SETTINGS_LANGUAGE: return app.settings.english ? "English" : "Українська";
    case SETTINGS_INITIAL_SORT: return sort_names[app.settings.default_sort_newest ? SORT_ADDED : SORT_RATING];
    default: return "";
    }
}

/* The explanation in the right panel: one or two paragraphs. Each says what
 * the code does (checked in R6: the archive stays in «Збережені»; a source
 * switched off leaves the game pages only, the catalogue and search keep its
 * games; queued items do not read the source switches; the daily update
 * runs for every catalogue, at start and while NXLoad is open). */
static void row_help(SettingRow row, const char **first, const char **second) {
    *second = NULL;
    switch (row) {
    case SETTINGS_RAR:
        *first = "Після розпакування архів видаляється з microSD. Вимкни, щоб він лишився в «Збережених».";
        break;
    case SETTINGS_NSROMS:
        *first = "Каталог ігор із сайту NSRoms. Якщо вимкнути, його файли зникнуть зі сторінок ігор.";
        *second = "Те, що вже стоїть у черзі, не зупиниться.";
        break;
    case SETTINGS_ROMSHQ:
        *first = "Каталог ігор із сайту ROMsHQ. Якщо вимкнути, його файли зникнуть зі сторінок ігор.";
        *second = "Те, що вже стоїть у черзі, не зупиниться.";
        break;
    case SETTINGS_ROMSNS:
        *first = "Каталог ігор із сайту ROMsNS. Якщо вимкнути, його файли зникнуть зі сторінок ігор.";
        *second = "Те, що вже стоїть у черзі, не зупиниться.";
        break;
    case SETTINGS_AUTO_CATALOG:
        *first = "Раз на добу NXLoad сам оновлює всі каталоги: під час запуску або поки він відкритий. "
                 "Без цього працює каталог з кешу.";
        break;
    case SETTINGS_REFRESH_CATALOG:
        *first = "Завантажує всі три каталоги заново. Під час завантаження гри чекає, поки воно скінчиться.";
        break;
    case SETTINGS_THEME:
        *first = "OLED — чорне тло, що береже екран і батарею. Світла — для яскравого світла.";
        break;
    case SETTINGS_LANGUAGE:
        *first = "Мова написів NXLoad. Назви й описи ігор лишаються мовою каталогу.";
        break;
    case SETTINGS_INITIAL_SORT:
        *first = "Порядок ігор у каталозі, коли відкриваєш NXLoad.";
        break;
    case SETTINGS_UPDATE:
        *first = "Шукає нову збірку NXLoad. Знайдену можна встановити зараз або пізніше.";
        break;
    default:
        *first = "";
        break;
    }
}

/* «2 980 ігор»: groups of three, the Ukrainian plural. */
static void games_count(size_t count, char *out, size_t size) {
    char digits[32], grouped[48];
    snprintf(digits, sizeof(digits), "%zu", count);
    size_t length = strlen(digits), at = 0;
    for (size_t i = 0; i < length && at + 2 < sizeof(grouped); ++i) {
        if (i && (length - i) % 3 == 0) grouped[at++] = ' ';
        grouped[at++] = digits[i];
    }
    grouped[at] = 0;
    size_t tens = count % 100, ones = count % 10;
    const char *form = tens >= 11 && tens <= 14 ? "%s ігор" : ones == 1 ? "%s гра" :
                       ones >= 2 && ones <= 4 ? "%s гри" : "%s ігор";
    snprintf(out, size, tr(form), grouped);
}

/* «сьогодні о 09:12», «учора о 09:12» or «05.12.2026»; false if unknown. */
static bool when_text(time_t when, char *out, size_t size) {
    WallTime at, today, yesterday;
    time_t now = time(NULL);
    if (!wall_clock(when, &at)) return false;
    if (wall_clock(now, &today) && wall_same_day(&at, &today))
        snprintf(out, size, tr("сьогодні о %02d:%02d"), at.hour, at.minute);
    else if (wall_clock(now - 24 * 60 * 60, &yesterday) && wall_same_day(&at, &yesterday))
        snprintf(out, size, tr("учора о %02d:%02d"), at.hour, at.minute);
    else
        snprintf(out, size, "%02d.%02d.%04d", at.day, at.month, at.year);
    return true;
}

/* The update result in people's words (host-error-texts.md §4: the HTTP or
 * cURL code stays, small, after the words). */
static void failure_reason(const char *notice, char *out, size_t size) {
    const char *code = strstr(notice, "HTTP ");
    if (!code) code = strstr(notice, "cURL ");
    if (strstr(notice, "TLS") || strstr(notice, "X.509"))
        snprintf(out, size, "%s", tr("сайт не пройшов перевірку сертифіката"));
    else if (code && code[0] == 'c')
        snprintf(out, size, tr("сайт не відповідає · %s"), code);
    else if (code)
        snprintf(out, size, tr("сторінка недоступна · %s"), code);
    else
        snprintf(out, size, "%s", tr(notice));
}

/* The grey second line of a source row (only what the app keeps: the saved
 * catalogue's time and size, this run's update result); false: none. */
static bool source_line(CatalogSource source, char *out, size_t size, bool *alert) {
    *alert = false;
    const char *notice = app.index_notice[source];
    bool running = app.index_busy && app.index_job.source == source;
    char when[48], games[48], reason[CATALOG_TEXT + 64];
    if (notice[0] && !running) {
        if (!strcmp(notice, "Каталог завантажився. Кеш на microSD недоступний.")) {
            snprintf(out, size, "%s", tr("Оновлено, але не збережено на microSD"));
        } else {
            *alert = true;
            failure_reason(notice, reason, sizeof(reason));
            if (when_text(app.settings.catalog_checked[source], when, sizeof(when)))
                snprintf(out, size, tr("Не вдалося %s · %s"), when, reason);
            else
                snprintf(out, size, tr("Не вдалося · %s"), reason);
        }
        return true;
    }
    size_t count = app.catalogs[source].count;
    bool known_when = when_text(app.catalogs[source].saved_at, when, sizeof(when));
    if (count) games_count(count, games, sizeof(games));
    if (known_when && count) snprintf(out, size, tr("Оновлено %s · %s"), when, games);
    else if (count) snprintf(out, size, "%s", games);
    else return false;
    return true;
}

static bool row_line(SettingRow row, char *out, size_t size, bool *alert) {
    *alert = false;
    switch (row) {
    case SETTINGS_NSROMS: return source_line(CATALOG_NSROMS, out, size, alert);
    case SETTINGS_ROMSHQ: return source_line(CATALOG_ROMSHQ, out, size, alert);
    case SETTINGS_ROMSNS: return source_line(CATALOG_ROMSNS, out, size, alert);
    case SETTINGS_AUTO_CATALOG:
        snprintf(out, size, "%s", tr("Раз на добу, сам, поки NXLoad відкритий"));
        return true;
    default: return false;
    }
}

static const char *refresh_state(char *out, size_t size) {
    if (!app.index_busy && !app.refresh_waiting) return NULL;
    unsigned page = app.index_busy ? atomic_load(&app.index_job.page) : 0;
    unsigned pages = app.index_busy ? atomic_load(&app.index_job.pages) : 0;
    if (app.download_busy) snprintf(out, size, "%s", tr("Чекаю, поки скінчиться завантаження"));
    else if (pages) snprintf(out, size, tr("Оновлюю · %u / %u"), page, pages);
    else snprintf(out, size, "%s", tr("Оновлюю…"));
    return out;
}

/* README §2.10: «Остання версія», «Вийшла 1.0.6 · A Оновити», «Не вдалося
 * перевірити · немає мережі»; other notices as they are. */
static const char *update_state(char *out, size_t size, bool *alert) {
    *alert = false;
    const UpdateBuild *build = &app.update_check.build;
    if (app.update_ready) return tr("Оновлення встановиться після черги");
    if (app.update_checking || (app.download_busy && app.active_transfer.app_update))
        return tr("Перевіряю…");
    if (build->id[0] && !app.update_notice[0]) {
        snprintf(out, size, tr("Вийшла %s · A Оновити"), build->version[0] ? build->version : build->id);
        return out;
    }
    if (!app.update_notice[0]) return NULL;
    if (!strcmp(app.update_notice, "Вже встановлено актуальну збірку NXLoad")) return tr("Остання версія");
    if (app.update_check.error && !strcmp(app.update_notice, app.update_check.error)) {
        *alert = true;
        if (strstr(app.update_notice, "cURL")) return tr("Не вдалося перевірити · немає мережі");
        snprintf(out, size, tr("Не вдалося перевірити · %s"), tr(app.update_notice));
        return out;
    }
    return tr(app.update_notice);
}

static void draw_tabs(void) {
    static const char *const names[SETTINGS_TABS] = {"Завантаження", "Каталоги", "Вигляд", "Про NXLoad"};
    int x = LIST_X + draw_hint_glyph("L", LIST_X + hint_glyph_width("L"), TABS_Y, theme.text2) + 14;
    for (size_t i = 0; i < SETTINGS_TABS; ++i) {
        bool current = i == app.settings_tab;
        int w = width_of(app.normal, tr(names[i]));
        text(app.normal, names[i], x, TABS_Y + 1, w + 4, current ? theme.text : theme.text2);
        if (current) rect(x, TABS_Y + 36, w, 3, theme.accent);
        x += w + 24;
    }
    draw_hint_glyph("R", x - 10 + hint_glyph_width("R"), TABS_Y, theme.text2);
}

static void draw_switch_row(SettingRow row, int y, bool focused) {
    SDL_Color fill = focused ? theme.surface2 : theme.surface;
    round_rect(LIST_X, y, LIST_W, ROW_H, 12, fill);
    if (focused) focus_ring(LIST_X, y, LIST_W, ROW_H, 12);
    char line[CATALOG_TEXT + 128];
    bool alert = false, second = row_line(row, line, sizeof(line), &alert);
    int right = LIST_X + LIST_W - 20;
    const char *value = tr(row_value(row));
    int value_w = width_of(app.normal, value);
    if (focused && settings_row_is_switch(row)) {
        /* ‹ › around the value, only on the focused row. */
        draw_hint_glyph("→", right, y + (ROW_H - 30) / 2, theme.text2);
        right -= hint_glyph_width("→") + 12;
    }
    right_text(app.normal, value, right - value_w, y + (ROW_H - TTF_FontHeight(app.normal)) / 2, value_w,
               focused ? theme.text : theme.text2);
    if (focused && settings_row_is_switch(row))
        draw_hint_glyph("←", right - value_w - 12, y + (ROW_H - 30) / 2, theme.text2);
    int label_w = right - value_w - 60 - (LIST_X + 20);
    if (second) {
        text(app.normal, row_label(row), LIST_X + 20, y + 6, label_w, theme.text);
        text(app.small, line, LIST_X + 20, y + 36, LIST_W - 40 - value_w - 60, alert ? theme.error : theme.text2);
    } else {
        text(app.normal, row_label(row), LIST_X + 20, y + (ROW_H - TTF_FontHeight(app.normal)) / 2, label_w,
             theme.text);
    }
}

static void draw_button_row(SettingRow row, int y, bool focused) {
    char buffer[192];
    bool alert = false;
    const char *state = row == SETTINGS_REFRESH_CATALOG ? refresh_state(buffer, sizeof(buffer)) :
                        update_state(buffer, sizeof(buffer), &alert);
    const char *label = tr(row_label(row));
    int w = SDL_max(width_of(app.normal, label), state ? width_of(app.small, state) : 0) + 48;
    w = SDL_min(w, LIST_W);
    int h = state ? ROW_H : BUTTON_H;
    round_rect(LIST_X, y, w, h, 12, focused ? theme.surface2 : theme.surface);
    if (focused) focus_ring(LIST_X, y, w, h, 12);
    if (state) {
        text(app.normal, label, LIST_X + 24, y + 6, w - 48, theme.text);
        text(app.small, state, LIST_X + 24, y + 36, w - 48, alert ? theme.error : theme.text2);
    } else {
        text(app.normal, label, LIST_X + 24, y + (h - TTF_FontHeight(app.normal)) / 2, w - 48, theme.text);
    }
}

/* Splits a paragraph into lines of the panel's width; returns the y below. */
static int draw_paragraph(const char *paragraph, int x, int y, int width) {
    char words[512], line[256] = {0};
    snprintf(words, sizeof(words), "%s", tr(paragraph));
    const int step = 28;
    for (char *word = strtok(words, " "); word; word = strtok(NULL, " ")) {
        char candidate[256];
        snprintf(candidate, sizeof(candidate), "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && width_of(dialog_body_font, candidate) > width) {
            text(dialog_body_font, line, x, y, width, theme.text2);
            y += step;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", candidate);
        }
    }
    if (line[0]) {
        text(dialog_body_font, line, x, y, width, theme.text2);
        y += step;
    }
    return y;
}

static void draw_panel(SettingRow row) {
    round_rect(PANEL_X, LIST_Y, PANEL_W, PANEL_H, 16, theme.surface);
    int x = PANEL_X + PANEL_PAD, width = PANEL_W - 2 * PANEL_PAD;
    text(app.normal, row_label(row), x, LIST_Y + 24, width, theme.text);
    const char *first, *second;
    row_help(row, &first, &second);
    int y = draw_paragraph(first, x, LIST_Y + 68, width);
    if (second) draw_paragraph(second, x, y + 12, width);
    if (settings_row_is_switch(row))
        draw_control_hints(app.small, "← / →  або   A  перемикає", x, LIST_Y + PANEL_H - 52, width,
                           theme.text3, HINTS_LEFT);
}

void draw_settings(void) {
    char version[64];
    text(dialog_title_font, "Налаштування", LIST_X, TITLE_Y, 400, theme.text);
    snprintf(version, sizeof(version), "NXLoad %s", NXLOAD_VERSION);
    text(app.normal, version, LIST_X + width_of(dialog_title_font, tr("Налаштування")) + 18, TITLE_Y + 6, 300,
         theme.text2);
    draw_tabs();

    const SettingRow *rows;
    size_t count = settings_tab_rows(app.settings_tab, &rows);
    int y = LIST_Y;
    if (app.settings_tab == SETTINGS_TAB_ABOUT) {
        /* The version line: not focusable. */
        round_rect(LIST_X, y, LIST_W, ROW_H, 12, theme.surface);
        text(app.normal, "Версія", LIST_X + 20, y + (ROW_H - TTF_FontHeight(app.normal)) / 2, 300, theme.text);
        right_text(app.normal, NXLOAD_VERSION, LIST_X + LIST_W - 320, y + (ROW_H - TTF_FontHeight(app.normal)) / 2,
                   300, theme.text2);
        y += ROW_PITCH;
    }
    for (size_t i = 0; i < count; ++i) {
        bool focused = i == app.settings_row;
        if (settings_row_is_switch(rows[i])) {
            draw_switch_row(rows[i], y, focused);
            y += ROW_PITCH;
        } else {
            draw_button_row(rows[i], y, focused);
            y += ROW_PITCH;
        }
    }
    /* R6: today's tabs (at most five rows) fit the room; a longer tab gets the
     * shared bar between the list and the panel, the list itself not scrolled. */
    draw_scrollbar(LIST_X + LIST_W + 10, LIST_Y, FOOTER_TOP - LIST_Y, y - (ROW_PITCH - ROW_H) - LIST_Y, 0);
    if (app.settings_notice[0]) text(app.small, app.settings_notice, LIST_X, y + 4, LIST_W, theme.error);
    draw_panel(settings_focused_row());

    /* Only the hints that act: L R between tabs (more than one tab), ← → on
     * a switch, A on a switch or a button. */
    SettingRow focused = settings_focused_row();
    draw_help_footer(settings_row_is_switch(focused) ?
                     "L / R  Вкладки    ← / →  Змінити    B  Закрити    A  Перемкнути" :
                     "L / R  Вкладки    B  Закрити    A  Обрати");
}
