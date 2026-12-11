#define _GNU_SOURCE
#include "covers.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <SDL2/SDL_image.h>

#include "cover_cache.h"
#include "app/grid.h"
#include "app/transfer_state.h"
#include "app/view.h"
#include "platform/thread.h"

static pthread_mutex_t cover_cache_lock = PTHREAD_MUTEX_INITIALIZER;

static SDL_Surface *decode_cover(const unsigned char *bytes, size_t count, bool screenshot) {
    if (!bytes || !count) return NULL;
    SDL_RWops *src = SDL_RWFromConstMem(bytes, (int)count);
    SDL_Surface *image = src ? IMG_Load_RW(src, 1) : NULL;
    if (!image) return NULL;

    SDL_Surface *scaled = NULL;
    double factor = SDL_min((screenshot ? 1280.0 : 320.0) / image->w,
                            (screenshot ? 720.0 : 320.0) / image->h);
    if (factor < 1.0) {
        int w = SDL_max(1, (int)(factor * image->w));
        int h = SDL_max(1, (int)(factor * image->h));
        scaled = SDL_CreateRGBSurfaceWithFormat(0, w, h, 32, SDL_PIXELFORMAT_RGBA32);
        if (scaled && SDL_BlitScaled(image, NULL, scaled, NULL) < 0) {
            SDL_FreeSurface(scaled);
            scaled = NULL;
        }
    }
    if (!scaled) return image;
    SDL_FreeSurface(image);
    return scaled;
}

static void cover_worker(void *arg) {
    CoverJob *job = arg;
    size_t count = 0;
    if (job->screenshot) {
        unsigned char *bytes = load_gallery_image(job->url, &job->cancel, &count,
                                                  &job->screenshot_status);
        if (!atomic_load(&job->cancel)) job->image = decode_cover(bytes, count, true);
        free(bytes);
        return;
    }

    unsigned char *bytes = cover_cache_read(job->url, &count);
    if (bytes) {
        if (!atomic_load(&job->cancel)) {
            job->image = decode_cover(bytes, count, false);
            if (!job->image) {
                pthread_mutex_lock(&cover_cache_lock);
                cover_cache_discard(job->url);
                pthread_mutex_unlock(&cover_cache_lock);
            }
        }
        free(bytes);
    }
    if (job->image || atomic_load(&job->cancel)) return;
    if (!job->connection) job->connection = curl_easy_init();
    if (!job->connection) return;
    job->from_network = true;
    bytes = catalog_fetch_thumbnail_status(job->connection, job->url, &job->cancel,
                                           &count, &job->cover_status);
    if (!atomic_load(&job->cancel)) {
        job->image = decode_cover(bytes, count, false);
        if (job->image) {
            pthread_mutex_lock(&cover_cache_lock);
            cover_cache_write(job->url, bytes, count);
            pthread_mutex_unlock(&cover_cache_lock);
        }
    }
    free(bytes);
}

static CachedCover *lookup_cover(const char *url, bool displayed) {
    if (!url[0]) return NULL;
    for (size_t i = 0; i < COVER_SLOTS; ++i) {
        CachedCover *entry = &app.covers[i];
        if (strcmp(entry->url, url)) continue;
        uint64_t now = SDL_GetTicks64();
        if (entry->texture && displayed) entry->last_used = now;
        else if (!entry->texture && now - entry->last_used >= 30000) {
            entry->url[0] = 0;
            return NULL;
        }
        return entry;
    }
    return NULL;
}

static CachedCover *find_cover(const char *url) {
    return lookup_cover(url, true);
}

static void cover_urls(const Game *game, const CatalogMetadata *metadata, const char *urls[3]) {
    urls[0] = metadata ? metadata->eshop_icon : "";
    urls[1] = metadata ? metadata->cover : "";
    urls[2] = game->cover;
}

static bool cover_pending(const char *url) {
    for (size_t i = 0; i < COVER_WORKERS; ++i)
        if (app.cover_jobs[i].busy && !strcmp(app.cover_jobs[i].url, url)) return true;
    return false;
}

static const char *missing_cover(const Game *game, const CatalogMetadata *metadata) {
    const char *urls[3];
    cover_urls(game, metadata, urls);
    for (size_t i = 0; i < 3; ++i) {
        if (!urls[i][0]) continue;
        CachedCover *cover = lookup_cover(urls[i], false);
        if (cover && cover->texture) return NULL;
        if (!cover) return cover_pending(urls[i]) ? NULL : urls[i];
    }
    return NULL;
}

/* The slot lookup_cover would return for url, without its effects: reads no
 * clock and writes nothing. The draw code uses only the peeks; the lookups
 * that mark a cover used ran in the touch_* functions below, called by
 * prepare_frame() before drawing. */
const CachedCover *cover_peek_url(const char *url) {
    if (!url[0]) return NULL;
    for (size_t i = 0; i < COVER_SLOTS; ++i)
        if (!strcmp(app.covers[i].url, url)) return &app.covers[i];
    return NULL;
}

/* cover_texture's answer, as a pure lookup. */
SDL_Texture *cover_peek(const Game *game, const CatalogMetadata *metadata) {
    const char *urls[3];
    cover_urls(game, metadata, urls);
    for (size_t i = 0; i < 3; ++i) {
        const CachedCover *cover = cover_peek_url(urls[i]);
        if (cover && cover->texture) return cover->texture;
    }
    return NULL;
}

static SDL_Texture *cover_texture(const Game *game, const CatalogMetadata *metadata) {
    const char *urls[3];
    cover_urls(game, metadata, urls);
    for (size_t i = 0; i < 3; ++i) {
        CachedCover *cover = find_cover(urls[i]);
        if (cover && cover->texture) return cover->texture;
    }
    return NULL;
}

/* The cover lookups a frame makes, in the order the draw code used to make
 * them: each marks a shown cover used (its LRU time) or drops a slot that
 * waited too long for its texture. Called by prepare_frame() before drawing. */
void touch_library_covers(void) {
    for (size_t i = grid_first(), end = grid_end(); i < end; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        cover_texture(entry_game(entry), entry->metadata);
    }
}

void touch_game_cover(void) {
    cover_texture(&app.active_game, app.active_metadata);
}

void touch_screenshot(void) {
    if (screenshot_shown()) find_cover(app.gallery.screenshots[app.screenshot_index]);
}

static bool uses_cover(const Game *game, const CatalogMetadata *metadata, const char *url) {
    const char *urls[3];
    cover_urls(game, metadata, urls);
    for (size_t i = 0; i < 3; ++i)
        if (!strcmp(url, urls[i])) return true;
    return false;
}

static bool cover_visible(const CoverJob *job) {
    if (app.screen == GAME) {
        if (app.game_layer || app.fullscreen_shot) {
            if (!job->screenshot) return false;
            size_t first = app.screenshot_index ? app.screenshot_index - 1 : 0;
            size_t end = SDL_min(app.gallery.count, app.screenshot_index + 2);
            for (size_t i = first; i < end; ++i)
                if (!strcmp(job->url, app.gallery.screenshots[i])) return true;
            return false;
        }
        return !job->screenshot && uses_cover(&app.active_game, app.active_metadata, job->url);
    }
    if (app.screen != LIBRARY || job->screenshot) return false;
    size_t first = grid_first(), end = grid_end();
    if (!app.download_busy || cover_install_active()) {
        size_t ahead = cover_install_active() ?
            GRID_COLUMNS : COVER_LOOKAHEAD;
        first = first > ahead ? first - ahead : 0;
        end = SDL_min(app.game_count, end + ahead);
    }
    for (size_t i = first; i < end; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        if (uses_cover(entry_game(entry), entry->metadata, job->url)) return true;
    }
    return false;
}


void finish_cover(CoverJob *job) {
    wait_for_thread(&job->thread);
    threadClose(&job->thread);
    job->busy = false;
    if (!atomic_load(&job->cancel)) {
        SDL_Texture *texture = job->image ? SDL_CreateTextureFromSurface(app.renderer, job->image) : NULL;
        if (!job->screenshot && app.screen == LIBRARY && !texture && cover_install_active()) {
            // Show a short diagnostic instead of silently failing throughout NSP install.
            if (job->cover_status.curl)
                snprintf(app.cover_issue, sizeof(app.cover_issue),
                         "Обкладинка · cURL %d", job->cover_status.curl);
            else if (job->cover_status.http && job->cover_status.http != 200)
                snprintf(app.cover_issue, sizeof(app.cover_issue),
                         "Обкладинка · HTTP %ld", job->cover_status.http);
            else
                snprintf(app.cover_issue, sizeof(app.cover_issue),
                         "%s", job->from_network ?
                         "Обкладинка · неможливо декодувати" :
                         "Обкладинка · помилка кешу");
            app.cover_issue_until = SDL_GetTicks64() + 5500;
        } else if (!job->screenshot && texture) {
            app.cover_issue[0] = 0;
            app.cover_issue_until = 0;
        }
        if (job->screenshot && app.screen == GAME && app.gallery.count &&
            !strcmp(job->url, app.gallery.screenshots[app.screenshot_index])) {
            const char *source = strstr(job->url, "nintendolife.com") ? "Nintendo Life" :
                                 strstr(job->url, "assets.nintendo.com") ? "Nintendo CDN" :
                                 strstr(job->url, "cdn.nintendo.net") ? "eShop CDN" : "Зображення";
            if (texture) app.gallery.issue[0] = 0;
            else if (job->screenshot_status.curl)
                snprintf(app.gallery.issue, sizeof(app.gallery.issue),
                         "%s · cURL %d", source, job->screenshot_status.curl);
            else if (job->screenshot_status.http && job->screenshot_status.http != 200)
                snprintf(app.gallery.issue, sizeof(app.gallery.issue),
                         "%s · HTTP %ld", source, job->screenshot_status.http);
            else strcpy(app.gallery.issue, "Зображення отримане, але не декодоване");
        }
        CachedCover *entry = &app.covers[0];
        for (size_t i = 0; i < COVER_SLOTS; ++i) {
            CachedCover *candidate = &app.covers[i];
            if (!candidate->url[0]) {
                entry = candidate;
                break;
            }
            if (candidate->last_used < entry->last_used) entry = candidate;
        }
        if (entry->texture) SDL_DestroyTexture(entry->texture);
        strcpy(entry->url, job->url);
        entry->texture = texture;
        entry->last_used = SDL_GetTicks64();
    }
    if (job->image) SDL_FreeSurface(job->image);
    job->image = NULL;
}

static const char *next_cover(bool *screenshot) {
    *screenshot = false;
    if (app.screen == GAME) {
        if (!app.game_layer && !app.fullscreen_shot)
            return missing_cover(&app.active_game, app.active_metadata);
        if (!app.gallery.count) return NULL;
        *screenshot = true;
        size_t shots[] = {app.screenshot_index, app.screenshot_index + 1,
                          app.screenshot_index ? app.screenshot_index - 1 : SIZE_MAX};
        size_t limit = network_download_active() ? 1 : sizeof(shots) / sizeof(*shots);
        for (size_t i = 0; i < limit; ++i) {
            if (shots[i] >= app.gallery.count) continue;
            const char *image = app.gallery.screenshots[shots[i]];
            if (!lookup_cover(image, false) && !cover_pending(image)) return image;
        }
        return NULL;
    }
    if (app.screen != LIBRARY || !app.game_count) return NULL;
    const CatalogEntry *selected_entry = &app.entries[app.rows[app.game_index]];
    const char *url = missing_cover(entry_game(selected_entry), selected_entry->metadata);
    if (url) return url;
    size_t first = grid_first(), end = grid_end();
    for (size_t i = first; i < end; ++i) {
        const CatalogEntry *entry = &app.entries[app.rows[i]];
        url = missing_cover(entry_game(entry), entry->metadata);
        if (url) return url;
    }
    uint64_t now = SDL_GetTicks64();
    bool installing = cover_install_active();
    if ((app.download_busy && !installing) || now < app.prefetch_at) return NULL;
    // Avoid competing with NSP writes: prefetch just the nearest row,
    // whereas an idle catalog keeps its normal two-screen lookahead.
    size_t limit = installing ? GRID_COLUMNS : COVER_LOOKAHEAD;
    for (size_t distance = 0; distance < limit; ++distance) {
        size_t positions[] = {end + distance, distance < first ? first - 1 - distance : SIZE_MAX};
        for (size_t direction = 0; direction < 2; ++direction) {
            if (positions[direction] >= app.game_count) continue;
            const CatalogEntry *entry = &app.entries[app.rows[positions[direction]]];
            url = missing_cover(entry_game(entry), entry->metadata);
            if (url) return url;
        }
    }
    app.prefetch_at = now + 250;
    return NULL;
}

bool pump_covers(void) {
    bool finished = false;
    for (size_t i = 0; i < COVER_WORKERS; ++i) {
        CoverJob *job = &app.cover_jobs[i];
        if (!job->busy) continue;
        if (!cover_visible(job)) atomic_store(&job->cancel, true);
        if (!finished && R_SUCCEEDED(waitSingle(waiterForThread(&job->thread), 0))) {
            finish_cover(job);
            finished = true;
        }
    }
    if (app.gallery_busy && !app.gallery.count) return finished;
    bool installing = cover_install_active();
    unsigned active = 0;
    for (size_t i = 0; i < COVER_WORKERS; ++i)
        if (app.cover_jobs[i].busy && !atomic_load(&app.cover_jobs[i].cancel)) ++active;
    for (size_t i = 0; i < COVER_WORKERS; ++i) {
        // The first slot may be winding down a cancelled task from another
        // screen. Choose any idle worker, limiting total live requests.
        if (installing && active) break;
        CoverJob *job = &app.cover_jobs[i];
        if (job->busy) continue;
        const char *url = next_cover(&job->screenshot);
        if (!url) break;
        strcpy(job->url, url);
        atomic_init(&job->cancel, false);
        job->image = NULL;
        job->from_network = false;
        job->screenshot_status = (CatalogFetchStatus){0};
        job->cover_status = (CatalogFetchStatus){0};
        job->busy = start_worker(&job->thread, cover_worker, job);
        if (job->busy) ++active;
    }
    return finished;
}
