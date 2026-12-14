#ifndef NXLOAD_APP_AUTO_RETRY_H
#define NXLOAD_APP_AUTO_RETRY_H

#include <stdbool.h>
#include <stdint.h>

#include "fichier.h"
#include "app/app.h"

/*
 * RETRY-1: after a temporary network failure the paused transfer starts again
 * by itself. Only failures that fichier.c keeps through keep_failure() with a
 * network cause (no connection, 408, 429, 5xx) qualify: not a microSD write
 * error, not a refused resume (resume_blocked), not a final answer, not a local
 * unpack or install step, not the app update, never the user's own pause.
 *
 * The pauses grow by RETRY_STEP_S from RETRY_FIRST_S up to RETRY_MAX_S, for
 * RETRY_ATTEMPTS attempts (10+20+30+40+50+60*5 s = 7.5 min); a rate limit
 * (429) starts at RETRY_RATE_LIMIT_FIRST_S. An attempt that receives data
 * starts the count again. The main loop starts the attempt on the frame clock
 * (retry_pump): no thread of its own and no sleep in the worker; the attempt
 * resumes the kept .part with its journal. Main thread only.
 */
#define RETRY_ATTEMPTS 10u
#define RETRY_FIRST_S 10u
#define RETRY_STEP_S 10u
#define RETRY_MAX_S 60u
#define RETRY_RATE_LIMIT_FIRST_S 30u

/* The result text once the last attempt has failed (through tr()). */
#define RETRY_GAVE_UP_TEXT "Не вдалося після 10 спроб · A — повторити"

/* The pause before attempt `attempt` (1-based), in seconds. */
unsigned retry_delay_s(unsigned attempt, bool rate_limit);
/* The count after an attempt ended: 0 = no retry (and no count), 1..10 =
 * the attempt to schedule, RETRY_GIVE_UP = all ten were spent. `by_retry`:
 * the attempt was one of ours; `got_data`: it received bytes. */
#define RETRY_GIVE_UP (RETRY_ATTEMPTS + 1u)
unsigned retry_next(unsigned attempt, bool by_retry, bool got_data, bool wanted);

/* Whether the transfer that just ended may start again by itself: `paused`
 * is the state finish_download() gave it. */
bool retry_wanted(const FichierJob *job, const DownloadRequest *request, bool paused);

/* finish_download(), once the worker has ended and download_paused is set:
 * schedule the next attempt (logged with `host`), or give up. Returns true
 * when it gave up: the caller turns the item into a failed one. */
bool retry_after_finish(uint64_t now, const char *host);

/* finish_jobs(), each frame: start the attempt that is due, unless a dialog
 * is open (it waits until the dialog closes). */
void retry_pump(uint64_t now);

/* A countdown is running for the active (paused) transfer. */
bool retry_waiting(void);
/* Whole seconds until the attempt (rounded up), and its number. */
unsigned retry_seconds_left(uint64_t now);
unsigned retry_attempt(void);

/* Y during the countdown: no more attempts; the item stays paused and A
 * starts it again. Nothing is deleted. */
void retry_stop(void);

#endif
