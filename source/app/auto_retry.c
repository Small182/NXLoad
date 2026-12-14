#define _GNU_SOURCE
#include "auto_retry.h"

#include <stdatomic.h>
#include <string.h>

#include "platform/log.h"
#include "app/queue.h"
#include "ui/layers.h"

_Static_assert(RETRY_ATTEMPTS == 10, "RETRY_GAVE_UP_TEXT names the attempt count");

/* The countdown of the active transfer. `key` names that transfer, so a
 * countdown never starts another one (the active item changed: a parked
 * update, «Інше джерело», a failed row started by hand). */
static struct {
    uint64_t key;
    uint64_t due;
    unsigned attempt; /* attempts scheduled since the count last started */
    bool waiting;     /* `due` is set and not yet reached or started */
    bool fired;       /* the running attempt was started by retry_pump() */
} retry;

static uint64_t transfer_key(const DownloadRequest *request) {
    uint64_t hash = 1469598103934665603ull;
    for (const char *p = request->url; *p; ++p) hash = (hash ^ (unsigned char)*p) * 1099511628211ull;
    hash = (hash ^ 0x1f) * 1099511628211ull;
    for (const char *p = request->id; *p; ++p) hash = (hash ^ (unsigned char)*p) * 1099511628211ull;
    return hash ^ request->source;
}

unsigned retry_delay_s(unsigned attempt, bool rate_limit) {
    if (!attempt) attempt = 1;
    unsigned first = rate_limit ? RETRY_RATE_LIMIT_FIRST_S : RETRY_FIRST_S;
    unsigned steps = attempt - 1;
    if (steps > RETRY_MAX_S / RETRY_STEP_S) return RETRY_MAX_S;
    unsigned delay = first + steps * RETRY_STEP_S;
    return delay < RETRY_MAX_S ? delay : RETRY_MAX_S;
}

unsigned retry_next(unsigned attempt, bool by_retry, bool got_data, bool wanted) {
    if (!wanted) return 0;
    /* A start by hand (A, the queue, a restart) begins a new count, and so
     * does an attempt that received data. */
    if (!by_retry || got_data) attempt = 0;
    return attempt >= RETRY_ATTEMPTS ? RETRY_GIVE_UP : attempt + 1;
}

bool retry_wanted(const FichierJob *job, const DownloadRequest *request, bool paused) {
    return paused && job->keep_queued && job->keep_network && !job->resume_blocked &&
           !atomic_load(&job->pause_requested) && !atomic_load(&job->cancelled) &&
           !request->app_update && !request->unpack && !request->install_local;
}

bool retry_after_finish(uint64_t now, const char *host) {
    const FichierJob *job = &app.download;
    const bool fired = retry.fired;
    retry.fired = false;
    retry.waiting = false;
    const unsigned spent = retry.attempt;
    retry.attempt = retry_next(spent, fired, atomic_load(&job->transferred) > 0,
                               retry_wanted(job, &app.active_transfer, app.download_paused));
    if (!retry.attempt) return false;
    if (retry.attempt == RETRY_GIVE_UP) {
        log_info("auto-retry: gave up after %u attempts, curl %d, HTTP %ld, %s", spent, job->curl_code,
                 job->http, host);
        retry.attempt = 0;
        return true;
    }
    const unsigned delay = retry_delay_s(retry.attempt, job->http == 429);
    retry.key = transfer_key(&app.active_transfer);
    retry.due = now + (uint64_t)delay * 1000u;
    retry.waiting = true;
    log_info("auto-retry: attempt %u of %u in %u s, curl %d, HTTP %ld, %s", retry.attempt, RETRY_ATTEMPTS,
             delay, job->curl_code, job->http, host);
    return false;
}

bool retry_waiting(void) {
    return retry.waiting && app.download_paused && !app.download_busy && !app.active_transfer.app_update &&
           retry.key == transfer_key(&app.active_transfer);
}

/* A dialog asks the user something: the attempt waits until it closes. */
static bool dialog_open(void) {
    static const enum layer dialogs[] = {LAYER_UPDATING, LAYER_CONFIRM_EXIT, LAYER_CONFIRM_INSTALL,
                                         LAYER_UPDATE_DIALOG, LAYER_CHOOSE_DOWNLOAD, LAYER_DELETE_FILE};
    return top_layer(dialogs, LAYERS_OF(dialogs)) != LAYER_SCREEN;
}

void retry_pump(uint64_t now) {
    if (!retry.waiting) return;
    if (!retry_waiting()) {
        /* The transfer the countdown was for is no longer the paused one. */
        if (!app.download_busy) retry.waiting = false;
        return;
    }
    /* A staged NXLoad update installs first; while the update downloads,
     * the parked item is not the app's to start. */
    if (now < retry.due || dialog_open() || app.close || app.update_ready || app.update_parked_download) return;
    retry.waiting = false;
    retry.fired = true;
    start_active_transfer();
    if (!app.download_busy) retry.fired = false;
}

unsigned retry_seconds_left(uint64_t now) {
    if (!retry_waiting() || now >= retry.due) return 0;
    return (unsigned)((retry.due - now + 999) / 1000);
}

unsigned retry_attempt(void) { return retry.attempt; }

void retry_stop(void) {
    if (retry.waiting) log_info("auto-retry: stopped by the user at attempt %u", retry.attempt);
    retry.waiting = false;
    retry.attempt = 0;
}
