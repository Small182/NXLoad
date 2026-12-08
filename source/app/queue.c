#define _GNU_SOURCE
#include "queue.h"

#include <string.h>

#include "app/pipeline.h"
#include "app/queue_file.h"
#include "platform/thread.h"

static void launch_next_transfer(void);

void continue_queue(void) {
    if (!app.download_busy) {
        // Install the staged updater before processing any queued downloads.
        // Their original order and paused state are already saved on microSD.
        if (app.update_ready) app.close = true;
        else if (!app.download_paused && app.queue_count) launch_next_transfer();
    }
}

void remove_queued(size_t index) {
    --app.queue_count;
    memmove(&app.queue[index], &app.queue[index + 1],
            (app.queue_count - index) * sizeof(app.queue[0]));
    if (app.queue_index && app.queue_index >= app.queue_count) --app.queue_index;
}

void start_active_transfer(void) {
    const DownloadRequest *request = &app.active_transfer;
    FichierJob *job = &app.download;
    memset(job, 0, sizeof(*job));
    atomic_init(&job->cancelled, false);
    atomic_init(&job->pause_requested, false);
    atomic_init(&job->unpacking, false);
    atomic_init(&job->copying_port_files, false);
    atomic_init(&job->installing, false);
    atomic_init(&job->yield_for_game_requests, false);
    atomic_init(&job->update_received, false);
    atomic_init(&job->received, 0);
    atomic_init(&job->transferred, 0);
    atomic_init(&job->total, 0);
    atomic_init(&job->streams, 0);
    atomic_init(&job->waiting, 0);
    job->url = request->url;
    job->dlarchive = request->source == FILE_DLARCHIVE && !request->unpack;
    job->dlarchive_id = request->id;
    job->romshq = request->source == FILE_ROMSHQ_SIGNED && !request->unpack;
    job->romshq_id = job->romshq && request->id[0] ? request->id : NULL;
    job->datanodes = request->source == FILE_DATANODES && !request->unpack;
    job->local_unpack = request->unpack;
    job->local_install = request->install_local;
    job->install_after_download = request->install_after_download;
    job->homebrew_port = request->homebrew_port;
    job->app_update = request->app_update;
    job->delete_rar = app.settings.delete_rar;
    job->delete_nsp = app.settings.delete_nsp;
    app.speed_time = SDL_GetTicks64();
    app.previous_bytes = 0;
    app.speed = 0;
    app.speed_stage = 0;
    app.download_finished = false;
    app.download_paused = false;
    app.download_busy = start_worker(&app.download_thread, download_worker, job);
    if (!app.download_busy) {
        job->result = "Не вдалося запустити операцію";
        if (request->app_update) strcpy(app.update_notice, job->result);
        app.download_finished = true;
        app.download_paused = !request->app_update;
    }
    if (!save_download_queue()) strcpy(app.notice, "Не вдалося зберегти чергу завантажень");
}

static void launch_next_transfer(void) {
    app.active_transfer = app.queue[0];
    remove_queued(0);
    start_active_transfer();
}

static bool same_transfer(const DownloadRequest *a, const DownloadRequest *b) {
    return a->source == b->source && a->unpack == b->unpack && a->install_local == b->install_local && a->app_update == b->app_update &&
           !strcmp(a->url, b->url) && !strcmp(a->id, b->id);
}

const char *enqueue_transfer(const DownloadRequest *request) {
    if ((app.download_busy || app.download_paused) && same_transfer(request, &app.active_transfer))
        return "Цей файл уже обробляється";
    for (size_t i = 0; i < app.queue_count; ++i)
        if (same_transfer(request, &app.queue[i])) return "Цей файл уже в черзі";
    if (app.queue_count == DOWNLOAD_QUEUE_LIMIT) return "Черга заповнена";
    app.queue[app.queue_count++] = *request;
    if (app.download_busy || app.download_paused) {
        if (!save_download_queue()) return "Не вдалося зберегти чергу завантажень";
        return "Додано до черги";
    }
    bool app_update = request->app_update;
    launch_next_transfer();
    if (!app_update) {
        app.notice[0] = 0;
        if (app.screen != DOWNLOADS) app.previous = app.screen;
        app.screen = DOWNLOADS;
    }
    return "";
}

void choose_transfer(const DownloadRequest *request) {
    app.draft_transfer = *request;
    app.download_choice = app.settings.install_default ? 1 : 0;
    app.choose_download = true;
}
