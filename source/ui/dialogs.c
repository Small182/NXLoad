#define _GNU_SOURCE
#include "dialogs.h"

#include <stdio.h>
#include <string.h>

#include "install.h"
#include "language.h"
#include "storage.h"
#include "updater.h"
#include "app/transfer_state.h"
#include "ui/draw.h"
#include "ui/hints.h"

static void draw_update_details(const char *version) {
    rect(140, 106, 1000, 508, panel);
    text(app.large, "Деталі оновлення", 176, 126, UPDATE_NOTES_WIDTH, white);
    text(app.small, version, 176, 178, UPDATE_NOTES_WIDTH, gray);
    if (!app.update_line_count)
        text(app.normal, "Опис оновлення недоступний", 176, UPDATE_NOTES_Y, UPDATE_NOTES_WIDTH, gray);
    for (int row = 0; row < UPDATE_NOTES_ROWS && app.update_details_scroll + row < app.update_line_count; ++row) {
        int i = app.update_details_scroll + row;
        char line[256];
        size_t length = app.update_lines[i].length;
        memcpy(line, app.update_check.details + app.update_lines[i].offset, length);
        line[length] = 0;
        text(app.small, line, 176, UPDATE_NOTES_Y + row * UPDATE_NOTES_LINE, UPDATE_NOTES_WIDTH, white);
    }
    if (app.update_line_count > UPDATE_NOTES_ROWS) {
        draw_control_hints(app.small, "↑ / ↓  Прокрутити", 176, 576, 480, gray, false);
        int height = UPDATE_NOTES_LINE * UPDATE_NOTES_ROWS;
        int thumb = SDL_max(16, height * UPDATE_NOTES_ROWS / app.update_line_count);
        int top = (height - thumb) * app.update_details_scroll / (app.update_line_count - UPDATE_NOTES_ROWS);
        rect(1107, UPDATE_NOTES_Y, 3, height, selected);
        rect(1107, UPDATE_NOTES_Y + top, 3, thumb, blue);
    }
    rect(820, 567, 278, 38, selected);
    draw_control_hints(app.small, "B  Назад", 832, 576, 250, blue, true);
}

void draw_update_dialog(void) {
    char line[112];
    const UpdateBuild *build = &app.update_check.build;
    if (build->version[0])
        snprintf(line, sizeof(line), tr("Версія %s"), build->version);
    else
        snprintf(line, sizeof(line), "Доступне оновлення");
    if (app.update_details_open) {
        draw_update_details(line);
        return;
    }
    rect(190, 200, 900, 305, selected);
    text(app.large, "Доступне оновлення NXLoad", 224, 230, 828, white);
    text(app.normal, line, 224, 298, 828, gray);
    text(app.small, "Оновлення встановиться автоматично після завершення черги.", 224, 343, 828, gray);
    text(app.small, app.update_target, 224, 374, 828, gray);
    draw_control_hints(app.normal, "A  Встановити", 224, 426, 262, blue, false);
    draw_control_hints(app.normal, "X  Деталі", 500, 426, 277, blue, false);
    draw_control_hints(app.normal, "B  Пізніше", 793, 426, 255, gray, false);
}

static void draw_update_spinner(int x, int y) {
    static const SDL_FPoint directions[] = {
        {0, -1}, {0.5f, -0.866f}, {0.866f, -0.5f}, {1, 0}, {0.866f, 0.5f}, {0.5f, 0.866f},
        {0, 1}, {-0.5f, 0.866f}, {-0.866f, 0.5f}, {-1, 0}, {-0.866f, -0.5f}, {-0.5f, -0.866f},
    };
    static const int triangles[] = {0, 1, 2, 0, 2, 3};
    const size_t segments = sizeof(directions) / sizeof(*directions);
    const size_t head = SDL_GetTicks64() / UPDATE_SPINNER_FRAME_MS % segments;
    for (size_t i = 0; i < segments; ++i) {
        unsigned age = (unsigned)((head + segments - i) % segments);
        unsigned bright = 100 - 6 * age;
        SDL_Color color = {
            (white.r * bright + panel.r * (100 - bright)) / 100,
            (white.g * bright + panel.g * (100 - bright)) / 100,
            (white.b * bright + panel.b * (100 - bright)) / 100, 255,
        };
        float dx = directions[i].x, dy = directions[i].y;
        float inner_x = x + 24 * dx, inner_y = y + 24 * dy;
        float outer_x = x + 37 * dx, outer_y = y + 37 * dy;
        SDL_Vertex spoke[] = {
            {.position = {inner_x - 3 * dy, inner_y + 3 * dx}, .color = color},
            {.position = {outer_x - 3 * dy, outer_y + 3 * dx}, .color = color},
            {.position = {outer_x + 3 * dy, outer_y - 3 * dx}, .color = color},
            {.position = {inner_x + 3 * dy, inner_y - 3 * dx}, .color = color},
        };
        SDL_RenderGeometry(app.renderer, NULL, spoke, 4, triangles, 6);
        icon_circle((int)(inner_x + 0.5f), (int)(inner_y + 0.5f), 3, 3, color);
        icon_circle((int)(outer_x + 0.5f), (int)(outer_y + 0.5f), 3, 3, color);
    }
}

void draw_update_progress(void) {
    rect(0, 0, 1280, 720, background);
    rect(190, 216, 900, 268, panel);
    text(app.large, "Оновлення NXLoad", 224, 245, 828, white);
    if (update_waiting_for_install()) {
        centered_text(app.normal, "Очікуйте встановлення", 224, 323, 828, blue);
        draw_update_spinner(640, 410);
        return;
    }
    text(app.normal, "Завантаження оновлення NXLoad…", 224, 323, 828, gray);
    uint64_t total = atomic_load(&app.download.total);
    if (!total) return;
    uint64_t have = atomic_load(&app.download.received);
    double progress = SDL_min(1.0, (double)have / total);
    rect(224, 382, 828, 8, selected);
    rect(224, 382, (int)(828 * progress), 8, blue);
    char line[96];
    snprintf(line, sizeof(line), tr("%.1f%%  ·  %.1f / %.1f МіБ  ·  %.1f МіБ/с"),
             100 * progress, have / 1048576.0, total / 1048576.0, app.speed / 1048576.0);
    text(app.small, line, 224, 405, 828, gray);
}

void draw_exit_confirmation(void) {
    rect(190, 200, 900, 305, selected);
    text(app.large, tr("Вийти з NXLoad?"), 224, 230, 828, white);
    text(app.normal, tr(app.confirm_exit_installing ?
         "Встановлення буде перервано." : "Розпакування буде перервано."),
         224, 299, 828, white);
    text(app.small, tr("Незавершену операцію не можна буде продовжити з цього місця."),
         224, 355, 828, gray);
    draw_control_hints(app.normal, "A  Вийти", 224, 425, 396, blue, false);
    draw_control_hints(app.normal, "B  Скасувати", 656, 425, 390, gray, false);
}

void draw_installer_dialog(void) {
    bool busy = app.download_busy || app.queue_count;
    rect(190, 200, 900, 305, selected);
    text(app.large, "Відкрити встановлювач DBI?", 224, 230, 828, white);
    text(app.normal, app.installer_file, 224, 298, 828, white);
    text(app.small, app.installer_reason, 224, 336, 828, gray);
    char guide[148];
    snprintf(guide, sizeof(guide), "%s%s", tr("У DBI відкрий Browse SD Card → "), NXLOAD_DOWNLOAD_RELATIVE);
    const char *hint = busy ? "DBI можна відкрити після завершення черги" :
                       app.installer_error ? app.installer_error : guide;
    text(app.small, hint, 224, app.installer_reason[0] ? 377 : 355, 828, gray);
    draw_control_hints(app.normal, "A  Відкрити DBI", 224, 425, 396, busy ? gray : blue, false);
    draw_control_hints(app.normal, "B  Назад", 656, 425, 390, gray, false);
}
