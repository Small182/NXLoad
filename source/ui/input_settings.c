#define _GNU_SOURCE
#include "input_settings.h"

#include <string.h>

#include "ui/input.h"
#include "language.h"
#include "ui/draw.h"
#include "app/view.h"
#include "app/game_page.h"
#include "app/update_flow.h"

void toggle_settings(void) {
    app.settings_open = !app.settings_open;
    if (app.settings_open) {
        app.settings_row = 0;
        app.settings_notice[0] = 0;
    }
}

static bool *const setting_flags[SETTINGS_ROWS] = {
    [SETTINGS_DEFAULT] = &app.settings.install_default,
    [SETTINGS_RAR] = &app.settings.delete_rar,
    [SETTINGS_NSP] = &app.settings.delete_nsp,
    [SETTINGS_AUTO_CATALOG] = &app.settings.auto_catalog,
    [SETTINGS_INITIAL_SORT] = &app.settings.default_sort_newest,
    [SETTINGS_NSROMS] = &app.settings.source_enabled[CATALOG_NSROMS],
    [SETTINGS_ROMSHQ] = &app.settings.source_enabled[CATALOG_ROMSHQ],
    [SETTINGS_ROMSNS] = &app.settings.source_enabled[CATALOG_ROMSNS],
    [SETTINGS_THEME] = &app.settings.light_theme,
    [SETTINGS_LANGUAGE] = &app.settings.english,
};

static void apply_setting(size_t row) {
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

static void change_setting(size_t row, bool activate) {
    if (row == SETTINGS_REFRESH_CATALOG) {
        if (activate) {
            refresh_catalogs();
            app.settings_notice[0] = 0;
        }
        return;
    }
    if (row == SETTINGS_UPDATE) {
        if (activate) start_update_check(true);
        return;
    }
    bool *value = row < SETTINGS_ROWS ? setting_flags[row] : NULL;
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
    if (buttons & (HidNpadButton_B | HidNpadButton_Minus)) toggle_settings();
    else {
        app.settings_row = move(app.settings_row, SETTINGS_ROWS, buttons);
        if (buttons & (HidNpadButton_A | left_buttons | right_buttons))
            change_setting(app.settings_row, (buttons & HidNpadButton_A) != 0);
    }
}
