#define _GNU_SOURCE
#include "screen_settings.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "settings.h"
#include "app/view.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/widgets.h"

void draw_settings(void) {
    static const char *const labels[] = {
        "Дія з файлом за замовчуванням", "Видаляти архів після розпакування",
        "Видаляти NSP після встановлення", "Щоденне оновлення каталогів",
        "Початкове сортування", "Джерело NSRoms", "Джерело ROMsHQ", "Джерело ROMsNS", "Тема", "Мова",
        "Оновити каталоги зараз", "Перевірити оновлення NXLoad",
    };
    const char *const on = "Увімкнено", *const off = "Вимкнено";
    const char *const values[] = {
        app.settings.install_default ? "Завантажити й встановити" : "Завантажити",
        app.settings.delete_rar ? on : off, app.settings.delete_nsp ? on : off,
        app.settings.auto_catalog ? on : off,
        sort_names[app.settings.default_sort_newest ? SORT_ADDED : SORT_RATING],
        app.settings.source_enabled[CATALOG_NSROMS] ? on : off,
        app.settings.source_enabled[CATALOG_ROMSHQ] ? on : off,
        app.settings.source_enabled[CATALOG_ROMSNS] ? on : off,
        app.settings.light_theme ? "Світла" : "Темна",
        app.settings.english ? "English" : "Українська", "", "", /* as-is */
    };
    text(app.large, "Налаштування", 195, 89, 920, theme.text);
    size_t first = first_visible(app.settings_row, SETTINGS_VISIBLE);
    for (size_t i = first; i < SETTINGS_ROWS && i < first + SETTINGS_VISIBLE; ++i) {
        int y = SETTINGS_Y + (int)(i - first) * SETTINGS_STEP;
        /* R3 item 6: a 32 px box in the 41 px pitch, so the ring (6 px out)
         * keeps 3 px off both neighbours; the texts and the pitch stay. */
        if (i == app.settings_row) focus_box(180, y + 3, 920, 32);
        else rect(180, y + 3, 920, 32, theme.surface);
        text(app.normal, labels[i], 195, y + 9, 560, theme.text);
        if (*values[i])
            right_text(app.small, values[i], 755, y + 12, 330, i == app.settings_row ? theme.text : theme.text2);
    }
    if (app.index_busy || app.refresh_waiting) {
        char status[128];
        unsigned page = app.index_busy ? atomic_load(&app.index_job.page) : 0;
        unsigned pages = app.index_busy ? atomic_load(&app.index_job.pages) : 0;
        if (app.download_busy) strcpy(status, "Оновлення каталогів чекає завершення завантаження");
        else if (pages) snprintf(status, sizeof(status), tr("Оновлення каталогів · %u / %u"), page, pages);
        else strcpy(status, "Оновлення каталогів…");
        text(app.small, status, 195, 566, 895, theme.text2);
    } else {
        char status[CATALOG_SOURCE_COUNT * (CATALOG_TEXT + 20)] = {0};
        char *next = status;
        for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
            if (!app.index_notice[source][0]) continue;
            size_t remaining = sizeof(status) - (size_t)(next - status);
            int written = snprintf(next, remaining, "%s%s · %s",
                                   next == status ? "" : "    ", source_name(source), tr(app.index_notice[source]));
            if (written < 0 || (size_t)written >= remaining) break;
            next += written;
        }
        text(app.small, status, 195, 566, 895, theme.text2);
    }
    const char *update = app.update_ready ? "Оновлення очікує завершення черги" :
        app.download_busy && app.active_transfer.app_update ? "Перевірка або завантаження NXLoad…" :
        app.update_notice;
    text(app.small, update, 195, 592, 895, theme.accent);
    text(app.small, app.settings_notice, 195, 618, 895, theme.accent);
    draw_help_footer("A  Обрати    B  Назад");
}
