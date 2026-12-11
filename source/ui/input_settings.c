#define _GNU_SOURCE
#include "input_settings.h"

#include <string.h>

#include "ui/input.h"
#include "language.h"
#include "ui/draw.h"
#include "app/view.h"
#include "app/game_page.h"
#include "app/update_flow.h"

/* R6: the rows of each tab, in the order of the board (15-settings.png). */
static const SettingRow tab_rows[SETTINGS_TABS][SETTINGS_TAB_ROWS] = {
    [SETTINGS_TAB_DOWNLOADS] = {SETTINGS_RAR},
    [SETTINGS_TAB_CATALOGS] = {SETTINGS_NSROMS, SETTINGS_ROMSHQ, SETTINGS_ROMSNS, SETTINGS_AUTO_CATALOG,
                               SETTINGS_REFRESH_CATALOG},
    [SETTINGS_TAB_LOOK] = {SETTINGS_THEME, SETTINGS_LANGUAGE, SETTINGS_INITIAL_SORT},
    [SETTINGS_TAB_ABOUT] = {SETTINGS_UPDATE},
};
static const size_t tab_counts[SETTINGS_TABS] = {1, 5, 3, 1};

size_t settings_tab_rows(size_t tab, const SettingRow **rows) {
    if (tab >= SETTINGS_TABS) tab = 0;
    *rows = tab_rows[tab];
    return tab_counts[tab];
}

SettingRow settings_focused_row(void) {
    const SettingRow *rows;
    size_t count = settings_tab_rows(app.settings_tab, &rows);
    return rows[app.settings_row < count ? app.settings_row : 0];
}

void toggle_settings(void) {
    app.settings_open = !app.settings_open;
    if (app.settings_open) {
        app.settings_tab = SETTINGS_TAB_DOWNLOADS;
        app.settings_row = 0;
        app.settings_notice[0] = 0;
    }
}

static bool *const setting_flags[SETTINGS_ROWS] = {
    [SETTINGS_RAR] = &app.settings.delete_rar,
    [SETTINGS_AUTO_CATALOG] = &app.settings.auto_catalog,
    [SETTINGS_INITIAL_SORT] = &app.settings.default_sort_newest,
    [SETTINGS_NSROMS] = &app.settings.source_enabled[CATALOG_NSROMS],
    [SETTINGS_ROMSHQ] = &app.settings.source_enabled[CATALOG_ROMSHQ],
    [SETTINGS_ROMSNS] = &app.settings.source_enabled[CATALOG_ROMSNS],
    [SETTINGS_THEME] = &app.settings.light_theme,
    [SETTINGS_LANGUAGE] = &app.settings.english,
};

bool settings_row_is_switch(SettingRow row) {
    return row < SETTINGS_ROWS && setting_flags[row];
}

static void apply_setting(SettingRow row) {
    app.settings_notice[0] = 0;
    app.background_check_at = 0;
    apply_theme();
    set_english(app.settings.english);
    if (row == SETTINGS_INITIAL_SORT) {
        SortMode initial = app.settings.default_sort_newest ?
            SORT_ADDED : SORT_RATING;
        for (size_t i = 0; i < GENRE_COUNT; ++i)
            app.genre_sort[i] = initial;
        app.sort = initial;
        rebuild_view(NULL);
    }
    if (row >= SETTINGS_NSROMS && row <= SETTINGS_ROMSNS) {
        app.file_index = 0;
        app.file_scroll = 0;
    }
    if (row == SETTINGS_ROMSNS && (app.romsns_only ||
        romsns_is_homebrew_port(&app.game_sources[CATALOG_ROMSNS])) &&
        (app.screen == GAME || (app.screen == DOWNLOADS && app.previous == GAME))) {
        if (app.gallery_busy) atomic_store(&app.gallery_job.cancel, true);
        app.gallery_requested = false;
        app.screenshot_index = 0;
        app.port_description[0] = 0;
        memset(&app.gallery, 0, sizeof(app.gallery));
        update_description();
    }
}

static void change_setting(SettingRow row, bool activate) {
    if (row == SETTINGS_REFRESH_CATALOG) {
        if (activate) {
            refresh_catalogs();
            app.settings_notice[0] = 0;
        }
        return;
    }
    if (row == SETTINGS_UPDATE) {
        if (!activate) return;
        /* «Вийшла … · A Оновити»: an update found earlier and put off with
         * «Пізніше» opens M6 again; otherwise A checks. */
        if (app.update_check.build.id[0] && !app.update_offered && !app.update_ready &&
            !app.update_checking && !app.update_notice[0])
            app.update_offered = true;
        else
            start_update_check(true);
        return;
    }
    bool *value = setting_flags[row];
    if (!value) return;
    *value = !*value;
    if (save_settings(&app.settings)) {
        apply_setting(row);
    } else {
        *value = !*value;
        strcpy(app.settings_notice, "Не вдалося зберегти налаштування на microSD");
    }
}

void input_settings(u64 buttons) {
    if (buttons & HidNpadButton_B) {
        toggle_settings();
        return;
    }
    if (buttons & (HidNpadButton_L | HidNpadButton_R)) {
        size_t tab = app.settings_tab;
        if ((buttons & HidNpadButton_L) && tab > 0) --tab;
        else if ((buttons & HidNpadButton_R) && tab + 1 < SETTINGS_TABS) ++tab;
        if (tab != app.settings_tab) {
            app.settings_tab = tab;
            app.settings_row = 0;
            app.settings_notice[0] = 0;
        }
        return;
    }
    const SettingRow *rows;
    size_t count = settings_tab_rows(app.settings_tab, &rows);
    app.settings_row = move(app.settings_row, count, buttons);
    if (buttons & (HidNpadButton_A | left_buttons | right_buttons))
        change_setting(rows[app.settings_row], (buttons & HidNpadButton_A) != 0);
}
