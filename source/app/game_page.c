#define _GNU_SOURCE
#include "game_page.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "catalog.h"
#include "game_info.h"
#include "trailers.h"
#include "app/transfer_state.h"
#include "app/view.h"
#include "ui/draw.h"
#include "platform/thread.h"

static void catalog_worker(void *arg) { catalog_request(arg); }
static void gallery_worker(void *arg) { load_game_gallery(arg); }
static void trailer_worker(void *arg) { load_game_trailers(arg); }

bool use_romsns_page_media(void) {
    // The ROMsNS page is the only available metadata source for titles
    // exclusive to ROMsNS. Homebrew ports also use that page by design.
    return app.settings.source_enabled[CATALOG_ROMSNS] &&
           app.game_sources[CATALOG_ROMSNS].page[0] &&
           (app.romsns_only ||
            romsns_is_homebrew_port(&app.game_sources[CATALOG_ROMSNS]));
}

void request_game_files(void) {
    if (app.screen != GAME || app.game_tab == GAME_OVERVIEW) return;
    if (app.game_tab == GAME_MEDIA && use_romsns_page_media()) return;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        if (app.game_tab == GAME_MEDIA && source != CATALOG_ROMSHQ) continue;
        if (!app.settings.source_enabled[source] || app.files_loaded[source] || app.catalog_busy[source] ||
            !app.game_sources[source].page[0]) continue;
        CatalogJob *job = &app.pending[source];
        memset(job, 0, sizeof(*job));
        atomic_init(&job->cancel, false);
        job->game = app.game_sources[source];
        job->source = (CatalogSource)source;
        app.catalog_busy[source] = start_worker(&app.catalog_thread[source], catalog_worker, job);
        if (!app.catalog_busy[source]) {
            app.files_loaded[source] = true;
            strcpy(app.file_errors[source], "Не вдалося запустити запит");
        }
    }
}

static void size_worker(void *unused) {
    (void)unused;
    catalog_probe_size(&app.size_job.file, &app.size_job.cancel);
}

static bool same_file(const GameFile *a, const GameFile *b) {
    return a->source == b->source && !strcmp(a->id, b->id) && !strcmp(a->url, b->url);
}

void pump_file_sizes(void) {
    if (app.size_job.busy) {
        if (R_FAILED(waitSingle(waiterForThread(&app.size_job.thread), 0))) return;
        threadWaitForExit(&app.size_job.thread);
        threadClose(&app.size_job.thread);
        app.size_job.busy = false;
        if (!atomic_load(&app.size_job.cancel) && !strcmp(app.size_job.page, app.active_game.page)) {
            for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
                GameDetails *details = &app.details[source];
                for (size_t i = 0; i < details->count; ++i) {
                    GameFile *file = &details->files[i];
                    if (!same_file(file, &app.size_job.file)) continue;
                    if (app.size_job.file.size[0]) strcpy(file->size, app.size_job.file.size);
                    file->size_checked = true;
                }
            }
        }
    }
    if (app.screen != GAME || app.game_tab != GAME_FILES || network_download_active()) return;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        if (!app.settings.source_enabled[source]) continue;
        GameDetails *details = &app.details[source];
        for (size_t i = 0; i < details->count; ++i) {
            GameFile *file = &details->files[i];
            if (file->size_checked || !catalog_can_probe_size(file)) continue;
            file->size_checked = true;
            app.size_job.file = *file;
            strcpy(app.size_job.page, app.active_game.page);
            atomic_store(&app.size_job.cancel, false);
            app.size_job.busy = start_worker(&app.size_job.thread, size_worker, NULL);
            return;
        }
    }
}

void yield_unpack_for_game_requests(void) {
    if (!app.download_busy || !atomic_load(&app.download.unpacking)) return;
    bool pending = app.gallery_busy || app.trailer_busy || app.size_job.busy;
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        pending |= app.catalog_busy[source];
    for (size_t i = 0; i < COVER_WORKERS; ++i)
        pending |= app.cover_jobs[i].busy && app.cover_jobs[i].screenshot;
    atomic_store(&app.download.yield_for_game_requests, app.screen == GAME && pending);
}
void pump_gallery(void) {
    GalleryJob *job = &app.gallery_job;
    bool port_media = use_romsns_page_media();
    bool romshq_site = !port_media && app.romshq_catalog_match &&
                       app.settings.source_enabled[CATALOG_ROMSHQ] &&
                       app.game_sources[CATALOG_ROMSHQ].page[0];
    bool missing_description = !app.metadata.description[0];
    if (app.gallery_busy && R_SUCCEEDED(waitSingle(waiterForThread(&app.gallery_thread), 0))) {
        threadWaitForExit(&app.gallery_thread);
        threadClose(&app.gallery_thread);
        app.gallery_busy = false;
        if (!atomic_load(&job->cancel) && !strcmp(job->page, app.active_game.page)) {
            // Do not replace a screenshot gallery already fetched by the
            // ROMsHQ details worker with an empty/fallback result.
            if (job->result.count || !app.gallery.count)
                app.gallery = job->result;
            if (job->port_description[0]) {
                strcpy(app.port_description, job->port_description);
                update_description();
            }
        }
    }
    if (app.screen == GAME &&
        (port_media || (romshq_site && missing_description) ||
         app.game_tab == GAME_MEDIA) &&
        !app.gallery_busy && !app.gallery_requested) {
        memset(job, 0, sizeof(*job));
        atomic_init(&job->cancel, false);
        strcpy(job->page, app.active_game.page);
        if (port_media) strcpy(job->romsns_page, app.game_sources[CATALOG_ROMSNS].page);
        if (romshq_site) {
            strcpy(job->romshq_page, app.game_sources[CATALOG_ROMSHQ].page);
            job->need_romshq_description = missing_description;
        }
        if (app.active_metadata && app.active_metadata->nintendo_life[0]) {
            strcpy(job->nintendo_life, app.active_metadata->nintendo_life);
            strcpy(job->title, app.active_metadata->title);
        } else {
            strcpy(job->title, app.metadata.title);
        }
        strcpy(job->heading, app.details[CATALOG_NSROMS].title[0] ?
               app.details[CATALOG_NSROMS].title : app.details[CATALOG_ROMSHQ].title);
        strcpy(job->catalog_title, app.active_game.title);
        strcpy(job->fallback_hashes, app.metadata.fallback_hashes);
        strcpy(job->title_id, app.metadata.title_id);
        job->prefer_titledb = app.download_busy && transfer_stage() != 0;
        app.gallery_requested = true;
        app.gallery_busy = start_worker(&app.gallery_thread, gallery_worker, job);
        if (!app.gallery_busy)
            strcpy(app.gallery.issue, port_media ? "Не вдалося запустити запит ROMsNS" :
                   romshq_site ? "Не вдалося запустити запит ROMsHQ" :
                   "Не вдалося запустити запит Nintendo Life");
    }
}

void pump_trailers(void) {
    TrailerJob *job = &app.trailer_job;
    if (app.trailer_busy && R_SUCCEEDED(waitSingle(waiterForThread(&app.trailer_thread), 0))) {
        threadWaitForExit(&app.trailer_thread);
        threadClose(&app.trailer_thread);
        app.trailer_busy = false;
        if (!atomic_load(&job->cancel) && !strcmp(job->page, app.active_game.page))
            app.trailers = job->result;
    }
    if (app.screen != GAME || app.game_tab != GAME_MEDIA ||
        app.trailer_busy || app.trailer_requested) return;
    memset(job, 0, sizeof(*job));
    atomic_init(&job->cancel, false);
    strcpy(job->page, app.active_game.page);
    const char *title = app.active_metadata ? app.active_metadata->title :
        app.metadata.title[0] ? app.metadata.title : app.active_game.title;
    strcpy(job->title, title);
    app.trailer_requested = true;
    app.trailer_busy = start_worker(&app.trailer_thread, trailer_worker, job);
    if (!app.trailer_busy)
        strcpy(app.trailers.issue, "Не вдалося запустити запит трейлерів");
}

void finish_catalog_jobs(void) {
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        Thread *thread = &app.catalog_thread[source];
        if (!app.catalog_busy[source] || R_FAILED(waitSingle(waiterForThread(thread), 0))) continue;
        threadWaitForExit(thread);
        threadClose(thread);
        app.catalog_busy[source] = false;
        CatalogJob *job = &app.pending[source];
        if (!atomic_load(&job->cancel) &&
            (app.screen == GAME || (app.screen == DOWNLOADS && app.previous == GAME)) &&
            !strcmp(job->game.page, app.game_sources[source].page)) {
            app.files_loaded[source] = true;
            app.details[source] = job->details;
            strcpy(app.file_errors[source], job->error);
            if (app.settings.source_enabled[source] && source == CATALOG_ROMSHQ &&
                job->details.screenshot_count && !app.gallery.count && !use_romsns_page_media()) {
                // Continue the website request when it is still needed to
                // fill the missing description, even if screenshots arrive.
                if (app.gallery_busy && !app.gallery_job.need_romshq_description)
                    atomic_store(&app.gallery_job.cancel, true);
                app.screenshot_index = 0;
                app.gallery.count = job->details.screenshot_count;
                memcpy(app.gallery.screenshots, job->details.screenshots,
                       app.gallery.count * sizeof(app.gallery.screenshots[0]));
                app.gallery.from_romshq = true;
                app.gallery_requested = true;
            }
            if (job->details.cover_url[0])
                strcpy(app.active_game.cover, job->details.cover_url);
            if (!app.metadata.title[0] &&
                read_game_metadata(&app.metadata, app.active_game.title, job->details.title))
                update_description();
        }
    }
}

bool guess_romshq_page(Game *game, const char *title) {
    char slug[CATALOG_TEXT];
    size_t used = 0;
    bool dash = false;
    for (const unsigned char *p = (const unsigned char *)title; *p; ++p) {
        unsigned char c = *p;
        // Trademark and registered marks do not belong to a game URL slug.
        if (c == 0xe2 && p[1] == 0x84 && p[2] == 0xa2) { p += 2; continue; }
        if (c == 0xc2 && p[1] == 0xae) { ++p; continue; }
        if (c >= 128) return false; // Do not invent slugs for non-ASCII titles.
        if (isalnum(c)) {
            if (used + 2 >= sizeof(slug)) return false;
            if (dash && used) slug[used++] = '-';
            slug[used++] = (char)tolower(c);
            dash = false;
        } else if (c != 39 && c != 96) {
            dash = true;
        }
    }
    if (used < 3) return false;
    slug[used] = 0;
    snprintf(game->page, sizeof(game->page), "https://romshq.com/game/%s", slug);
    snprintf(game->title, sizeof(game->title), "%s", title);
    return true;
}

size_t file_rows(FileRow rows[CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 2)]) {
    size_t count = 0;
    for (unsigned i = 0; i < CATALOG_SOURCE_COUNT; ++i) {
        if (!app.settings.source_enabled[i]) continue;
        CatalogSource source = (CatalogSource)i;
        rows[count++] = (FileRow){true, NULL, source_name(source)};
        const GameDetails *details = &app.details[source];
        if (details->count) {
            for (size_t j = 0; j < details->count; ++j)
                rows[count++] = (FileRow){false, &details->files[j], details->files[j].title};
        } else {
            const char *status = !app.game_sources[source].page[0] ? "Гри немає в каталозі" :
                !app.files_loaded[source] ? "Перевірка файлів…" :
                app.file_errors[source][0] ? app.file_errors[source] : "Файлів немає";
            rows[count++] = (FileRow){false, NULL, status};
        }
    }
    return count;
}

void update_description(void) {
    SDL_DestroyTexture(app.description);
    app.description = NULL;
    app.description_scroll = 0;
    const char *summary = app.show_original ? app.metadata.original : app.metadata.description;
    if (app.port_description[0] &&
        (use_romsns_page_media() ||
         (app.romshq_catalog_match && !*summary)))
        summary = app.port_description;
    if (!*summary) return;
    SDL_Surface *paragraph = TTF_RenderUTF8_Blended_Wrapped(app.normal, summary, theme.text2, 750);
    if (!paragraph) return;
    app.description = SDL_CreateTextureFromSurface(app.renderer, paragraph);
    SDL_FreeSurface(paragraph);
}
