#define _GNU_SOURCE
#include "jobs.h"

#include <stdint.h>
#include <string.h>
#include <time.h>

#include "catalog.h"
#include "novelty.h"
#include "settings.h"
#include "platform/thread.h"
#include "app/app.h"
#include "app/auto_retry.h"
#include "app/game_page.h"
#include "app/queue.h"
#include "app/transfer_state.h"
#include "app/update_flow.h"
#include "app/view.h"


static void index_worker(void *arg) { catalog_build_index(arg); }

static void start_next_index(void) {
    if (app.index_busy || !app.refresh_waiting) return;
    CatalogSource source = CATALOG_NSROMS;
    if ((app.refresh_waiting & (1u << CATALOG_ROMSNS)) && !app.catalogs[CATALOG_ROMSNS].count)
        source = CATALOG_ROMSNS;
    else
        while (!(app.refresh_waiting & (1u << source))) ++source;
    app.refresh_waiting &= ~(1u << source);
    CatalogIndexJob *job = &app.index_job;
    memset(job, 0, sizeof(*job));
    atomic_init(&job->cancel, false);
    atomic_init(&job->paused, app.download_busy);
    atomic_init(&job->published, 0);
    atomic_init(&job->page, 0);
    atomic_init(&job->pages, 0);
    job->source = source;
    app.show_partial_index = app.catalogs[source].count == 0;
    app.index_notice[source][0] = 0;
    app.index_busy = start_worker(&app.index_thread, index_worker, job);
    if (!app.index_busy) {
        strcpy(app.index_notice[source], "Не вдалося запустити оновлення");
    } else {
        time_t now = time(NULL);
        if (now > 0) {
            app.settings.catalog_checked[source] = now;
            save_settings(&app.settings);
        }
    }
}

void refresh_catalogs(void) {
    app.refresh_waiting |= (1u << CATALOG_SOURCE_COUNT) - 1;
    if (app.index_busy) app.refresh_waiting &= ~(1u << app.index_job.source);
    start_next_index();
}

static void refresh_novelty_scores(void) {
    for (size_t i = 0; i < app.entry_count; ++i)
        app.novelty_scores[i] =
            novelty_rank(&app.novelty, app.catalogs, &app.entries[i]);
}

static void remake_catalog(void) {
    char keep[CATALOG_URL] = {0};
    if (app.game_count) strcpy(keep, game_at(app.game_index)->page);
    app.entry_count = merge_catalogs(app.catalogs, app.entries);
    refresh_novelty_scores();
    rebuild_view(keep[0] ? keep : NULL);
}

static void schedule_daily_catalogs(time_t now) {
    if (!app.settings.auto_catalog) return;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        if (app.index_busy && app.index_job.source == (CatalogSource)source) continue;
        time_t cached = app.catalogs[source].saved_at;
        time_t checked = app.settings.catalog_checked[source];
        if (daily_check_due(now, cached) && daily_check_due(now, checked))
            app.refresh_waiting |= 1u << source;
    }
}

void open_catalogs(void) {
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        catalog_read_cache(&app.catalogs[source], (CatalogSource)source);
    // Catalogs already on this device form a baseline. A later completed
    // index refresh can then identify entries newly added to the catalog.
    novelty_sync(&app.novelty, app.catalogs, (1u << CATALOG_SOURCE_COUNT) - 1);
    remake_catalog();
    schedule_daily_catalogs(time(NULL));
    start_next_index();
}

void pump_index(void) {
    if (!app.index_busy) {
        start_next_index();
        return;
    }
    CatalogIndexJob *job = &app.index_job;
    CatalogIndex *index = &app.catalogs[job->source];
    bool game_request = app.gallery_busy || !app.gallery_requested;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        game_request |= app.catalog_busy[source];
    game_request &= app.screen == GAME;
    atomic_store(&job->paused, app.download_busy || game_request);
    size_t published = atomic_load(&job->published);
    bool romsns_batch_ready = job->source != CATALOG_ROMSNS || !index->count ||
                             published >= index->count + CATALOG_PAGE_GAMES;
    if (app.show_partial_index && published > index->count && romsns_batch_ready) {
        size_t from = index->count;
        memcpy(index->games + from, job->index.games + from, (published - from) * sizeof(Game));
        index->count = published;
        remake_catalog();
    }
    if (R_FAILED(waitSingle(waiterForThread(&app.index_thread), 0))) return;
    threadWaitForExit(&app.index_thread);
    threadClose(&app.index_thread);
    app.index_busy = false;
    if (job->complete) {
        char keep[CATALOG_URL] = {0};
        if (app.game_count) strcpy(keep, game_at(app.game_index)->page);
        memcpy(index->games, job->index.games, job->index.count * sizeof(Game));
        index->count = job->index.count;
        index->saved_at = job->index.saved_at;
        novelty_sync(&app.novelty, app.catalogs, 1u << job->source);
        app.entry_count = merge_catalogs(app.catalogs, app.entries);
        refresh_novelty_scores();
        rebuild_view(keep[0] ? keep : NULL);
    } else if (app.show_partial_index && published > index->count) {
        memcpy(index->games + index->count, job->index.games + index->count,
               (published - index->count) * sizeof(Game));
        index->count = published;
        remake_catalog();
    }
    strcpy(app.index_notice[job->source], job->error);
}

void finish_jobs(void) {
    // Order matters: a finished download clears download_busy, so the speed
    // update skips that frame and the queue starts the next transfer (or
    // closes for a staged update) in the same frame.
    finish_update_check();
    finish_catalog_jobs();
    finish_download();
    retry_pump(SDL_GetTicks64());
    update_download_speed();
    continue_queue();
}

void pump_daily_checks(uint64_t ticks) {
    if (ticks < app.background_check_at) return;
    app.background_check_at = ticks + 60000;
    schedule_daily_catalogs(time(NULL));
}
