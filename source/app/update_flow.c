#define _GNU_SOURCE
#include "update_flow.h"

#include <string.h>
#include <unistd.h>

#include "language.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "platform/log.h"
#include "platform/thread.h"

static void update_check_worker(void *arg) { check_update(arg); }

/* Keep a paused download intact when updating NXLoad. The update worker
 * temporarily uses the single download thread, while the paused request
 * remains first in the persisted queue. */
void restore_update_parked_download(void) {
    if (!app.update_parked_download || !app.queue_count) return;
    app.active_transfer = app.queue[0];
    --app.queue_count;
    if (app.queue_count)
        memmove(&app.queue[0], &app.queue[1],
                app.queue_count * sizeof(app.queue[0]));
    app.update_parked_download = false;
    app.download_busy = false;
    app.download_paused = true;
    app.download_finished = true;
    atomic_store(&app.download.received, app.update_parked_received);
    atomic_store(&app.download.total, app.update_parked_total);
    app.download.result = "Download paused";
    app.speed = 0;
}

void finish_update_check(void) {
    if (app.update_checking && R_SUCCEEDED(waitSingle(waiterForThread(&app.update_thread), 0))) {
        threadWaitForExit(&app.update_thread);
        threadClose(&app.update_thread);
        app.update_checking = false;
        app.update_offered = app.update_check.build.id[0] != 0;
        app.update_details_open = false;
        if (app.update_check.error) log_error("update check: failed, %.*s", log_cut(app.update_check.error, 60), app.update_check.error);
        else log_info("update check: %s", app.update_offered ? "new build offered" : "up to date");
        snprintf(app.update_notice, sizeof(app.update_notice), "%s",
                 app.update_check.error ? app.update_check.error : app.update_offered ?
                 "Доступне оновлення NXLoad" : "Вже встановлено актуальну збірку NXLoad");
    }
}

void start_update_check(bool manual) {
    if (app.update_ready || app.update_checking || app.update_offered ||
        (app.download_busy && app.active_transfer.app_update)) return;
    for (size_t i = 0; i < app.queue_count; ++i)
        if (app.queue[i].app_update) return;
    if (!app.update_target[0] || access(app.update_target, R_OK)) {
        if (manual) strcpy(app.update_notice, "Для оновлення запусти NXLoad.nro з microSD");
        return;
    }
    atomic_init(&app.update_check.cancelled, false);
    app.update_checking = start_worker(&app.update_thread, update_check_worker, &app.update_check);
    strcpy(app.update_notice, app.update_checking ? "Перевірка оновлення NXLoad…" :
           "Не вдалося запустити перевірку оновлення");
}

void respond_to_update(bool install) {
    app.update_offered = false;
    app.update_details_open = false;
    if (!install) {
        app.update_notice[0] = 0;
        return;
    }
    if (app.queue_count == DOWNLOAD_QUEUE_LIMIT) {
        strcpy(app.update_notice, "Черга заповнена. Перевір оновлення пізніше.");
        return;
    }
    DownloadRequest request = {.name = "Оновлення NXLoad", .app_update = true,
                               .update = app.update_check.build, .delete_nsp = QUEUE_DELETE_KEEP};
    strcpy(request.url, app.update_target);
    if (app.download_paused && !app.download_busy) {
        // A paused download must not stall an accepted application update.
        // Park it at the front of the queue without touching its .part files.
        app.update_parked_received = atomic_load(&app.download.received);
        app.update_parked_total = atomic_load(&app.download.total);
        if (app.queue_count)
            memmove(&app.queue[1], &app.queue[0],
                    app.queue_count * sizeof(app.queue[0]));
        app.queue[0] = app.active_transfer;
        ++app.queue_count;
        app.update_parked_download = true;
        app.download_paused = false;
        app.active_transfer = request;
        start_active_transfer();
        if (!app.download_busy) {
            snprintf(app.update_notice, sizeof(app.update_notice), "%s",
                     tr_result(app.download.result));
            restore_update_parked_download();
            save_download_queue();
            snprintf(app.notice, sizeof(app.notice), "%s", app.update_notice);
        } else {
            strcpy(app.update_notice, "Завантаження оновлення NXLoad…");
        }
        app.settings_open = false;
        open_downloads();
        return;
    }
    const char *message = enqueue_transfer(&request);
    if (app.download_busy || *message) {
        app.settings_open = false;
        open_downloads();
        snprintf(app.update_notice, sizeof(app.update_notice), "%s",
                 *message ? tr(message) : "Завантаження оновлення NXLoad…");
        if (*message)
            snprintf(app.notice, sizeof(app.notice), "%s", tr(message));
    }
}
