#define _GNU_SOURCE
#include "screen_downloads.h"

#include <stdio.h>
#include <string.h>

#include "fichier.h"
#include "language.h"
#include "app/transfer_state.h"
#include "app/view.h"
#include "ui/draw.h"
#include "ui/widgets.h"

void draw_downloads(void) {
    const int bar_width = 1148, marker_width = 172;
    rect(40, 106, 1200, 530, panel);
    unsigned stage = app.download_busy || app.download_finished ? transfer_stage() : 0;
    bool copying = app.download_busy && stage == 1 && atomic_load(&app.download.copying_port_files);
    text(app.large, app.active_transfer.app_update && (app.download_busy || app.download_finished) ?
         "Оновлення NXLoad" : stage == 2 ? "Встановлення" : copying ? "Перенесення файлів порту" :
         stage == 1 ? "Розпакування" :
         "Завантаження", 66, 128, 1100, white);
    if (app.download_busy || app.download_finished) {
        uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
        double percent = total ? SDL_min(100.0, 100.0 * have / total) : 0;
        char line[192];
        text(app.normal, tr(app.active_transfer.name), 66, 182, 825, white);
        rect(66, 225, bar_width, 8, selected);
        if (app.download_busy && stage == 1) {
            int travel = bar_width - marker_width;
            int offset = (int)(SDL_GetTicks64() / 8 % (2 * travel));
            rect(66 + SDL_min(offset, 2 * travel - offset), 225, marker_width, 8, blue);
        } else {
            rect(66, 225, (int)(bar_width * percent / 100.0), 8, blue);
        }
        if (app.download_paused) {
            if (app.download.resume_blocked || app.download.keep_queued)
                snprintf(line, sizeof(line), "%s", tr(app.download.result));
            else if (total)
                snprintf(line, sizeof(line), tr("На паузі · %.1f%% · %.1f / %.1f МіБ"),
                         percent, have / 1048576.0, total / 1048576.0);
            else strcpy(line, "На паузі · A — продовжити");
        } else if (app.download_busy && stage == 2) {
            if (total)
                snprintf(line, sizeof(line), tr("Встановлення на microSD · %.1f%% · %.1f / %.1f МіБ"),
                         percent, have / 1048576.0, total / 1048576.0);
            else strcpy(line, "Перевірка пакета…");
        } else if (copying) {
            strcpy(line, "Додавання файлів до папки switch…");
        } else if (app.download_busy && stage == 1) {
            snprintf(line, sizeof(line), tr("Розпаковано %.1f МіБ"), have / 1048576.0);
        } else if (app.download_busy && total) {
            snprintf(line, sizeof(line), tr("%.1f%%  ·  %.1f / %.1f МіБ  ·  %.1f МіБ/с"),
                     percent, have / 1048576.0, total / 1048576.0, app.speed / 1048576.0);
        } else if (app.download_busy && have) {
            snprintf(line, sizeof(line), tr("%.1f МіБ  ·  %.1f МіБ/с"), have / 1048576.0, app.speed / 1048576.0);
        } else if (app.download_busy) {
            strcpy(line, app.active_transfer.app_update ? "Отримання файлу оновлення…" : "Запит адреси файлу…");
        } else if (fichier_job_saved(&app.download)) {
            snprintf(line, sizeof(line), tr("Збережено · %.1f МіБ · середня %.1f МіБ/с"),
                     have / 1048576.0, app.download.avg_speed / 1048576.0);
        } else if (atomic_load(&app.download.installing) || atomic_load(&app.download.unpacking) ||
                   app.active_transfer.install_local || app.active_transfer.install_after_download || app.active_transfer.app_update) {
            snprintf(line, sizeof(line), "%s", tr(app.download.result));
        } else {
            snprintf(line, sizeof(line), tr("%s  ·  API HTTP %ld  ·  Файл HTTP %ld"),
                     tr(app.download.result), app.download.api_http, app.download.http);
        }
        text(app.small, line, 66, 249, app.download_busy ? 815 : bar_width, blue);
        if (app.download_busy && have < total && app.speed > 0 && app.speed_stage == stage) {
            uint64_t seconds = (uint64_t)SDL_min(359999.0, (total - have) / app.speed + 0.99);
            char eta[80];
            snprintf(eta, sizeof(eta), tr("Залишилось %02" PRIu64 ":%02" PRIu64 ":%02" PRIu64),
                     seconds / 3600, seconds / 60 % 60, seconds % 60);
            right_text(app.small, eta, 889, 249, 325, blue);
        }
        if (app.download_finished)
            text(app.small, app.download.tls_detail, 66, 270, 1148, gray);
    }
    rect(650, 298, 1, 288, selected);
    text(app.normal, "Збережені файли", 66, 293, 560, app.queue_focus ? gray : white);
    char queue_title[80];
    snprintf(queue_title, sizeof(queue_title), tr("У черзі · %zu"), app.queue_count);
    text(app.normal, queue_title, 677, 293, 537, app.queue_focus ? white : gray);
    size_t first = first_visible(app.saved_index, FILE_ROWS);
    for (size_t i = first; i < app.saved_count && i < first + FILE_ROWS; ++i)
        row(i, app.queue_focus ? SIZE_MAX : app.saved_index, 66,
            332 + (int)(i - first) * 46, 558, app.saved[i].file);
    first = first_visible(app.queue_index, FILE_ROWS);
    for (size_t i = first; i < app.queue_count && i < first + FILE_ROWS; ++i) {
        if (app.queue[i].install_after_download) {
            char label[CATALOG_TEXT];
            snprintf(label, sizeof(label), tr("↓ + Встановити · %.145s"), tr(app.queue[i].name));
            row(i, app.queue_focus ? app.queue_index : SIZE_MAX, 677,
                332 + (int)(i - first) * 46, 537, label);
        } else {
            row(i, app.queue_focus ? app.queue_index : SIZE_MAX, 677,
                332 + (int)(i - first) * 46, 537, app.queue[i].name);
        }
    }
    if (!app.saved_count) text(app.small, "Поки немає збережених файлів", 66, 342, 550, gray);
    if (!app.queue_count) text(app.small, "Черга порожня", 677, 342, 535, gray);
    const char *notice = SDL_GetTicks64() < app.deleted_until ? "Файл видалено" : app.notice;
    text(app.small, notice, 66, 608, 1148, gray);
}
