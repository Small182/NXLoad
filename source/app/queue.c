#define _GNU_SOURCE
#include "queue.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "app/auto_retry.h"
#include "app/file_name.h"
#include "app/history.h"
#include "app/pipeline.h"
#include "app/queue_file.h"
#include "app/selection.h"
#include "app/saved.h"
#include "app/update_flow.h"
#include "platform/log.h"
#include "platform/thread.h"
#include "ui/toast.h"

static void launch_next_transfer(void);

/* DEF-34: the first queued row that did not fail (queue_count when none). */
static size_t next_runnable(void) {
    size_t i = 0;
    while (i < app.queue_count && app.queue[i].failed) ++i;
    return i;
}

size_t queue_runnable(void) {
    size_t n = 0;
    for (size_t i = 0; i < app.queue_count; ++i) n += !app.queue[i].failed;
    return n;
}

void continue_queue(void) {
    if (!app.download_busy) {
        // Install the staged updater before processing any queued downloads.
        // Their original order and paused state are already saved on microSD.
        if (app.update_ready) app.close = true;
        else if (!app.download_paused && next_runnable() < app.queue_count) launch_next_transfer();
    }
}

/* DEF-32: what a log line names (never more of a URL than its host). */
static const char *source_name(const DownloadRequest *r) {
    if (r->app_update) return "update";
    if (r->unpack) return "unpack";
    if (r->install_local) return "install";
    switch (r->source) {
    case FILE_DLARCHIVE: return "dlarchive";
    case FILE_ROMSHQ_SIGNED: return "romshq";
    case FILE_DATANODES: return "datanodes";
    case FILE_1FICHIER: return "1fichier";
    }
    return "?";
}

static const char *kind_name(uint8_t kind) {
    switch (kind) {
    case FILE_KIND_BASE: return "base";
    case FILE_KIND_UPDATE: return "update";
    case FILE_KIND_DLC: return "dlc";
    case FILE_KIND_ARCHIVE: return "archive";
    }
    return "file";
}

static void url_host(const char *url, char *host, size_t capacity) {
    const char *start = strstr(url, "://");
    if (!start) {
        snprintf(host, capacity, "local");
        return;
    }
    start += 3;
    /* User info («user:pass@host»): skip it, «@» only before the path. */
    size_t authority = strcspn(start, "/?#");
    const char *at = memchr(start, '@', authority);
    if (at) start = at + 1;
    size_t n = strcspn(start, "/?#:");
    snprintf(host, capacity, "%.*s", (int)(n < capacity - 1 ? n : capacity - 1), start);
}

static void take_queued(size_t index) {
    --app.queue_count;
    memmove(&app.queue[index], &app.queue[index + 1],
            (app.queue_count - index) * sizeof(app.queue[0]));
    if (app.queue_index && app.queue_index >= app.queue_count) --app.queue_index;
}

void remove_queued(size_t index) {
    take_queued(index);
    log_info("queue: removed, %zu queued", app.queue_count);
}

void start_active_transfer(void) {
    const DownloadRequest *request = &app.active_transfer;
    FichierJob *job = &app.download;
    char host[33];
    url_host(request->url, host, sizeof(host));
    log_info("transfer %s: %s, %s, %s, %llu MiB", app.download_paused ? "resume" : "start",
             source_name(request), host, kind_name(request->kind), (unsigned long long)(request->bytes >> 20));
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
    atomic_init(&job->install_part, 0);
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
    job->port_owner = request->port_owner;
    job->app_update = request->app_update;
    job->delete_rar = app.settings.delete_rar;
    job->delete_nsp = queue_delete_nsp(request);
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
    size_t next = next_runnable();
    if (next >= app.queue_count) return;
    /* Focus follows the item: the focused row that starts takes it to «Зараз». */
    if (app.downloads_tab == TAB_QUEUE && app.queue_index == next) set_now_focus(true);
    app.active_transfer = app.queue[next];
    take_queued(next);
    start_active_transfer();
}

/* DEF-34: why a row failed, kept in memory only and found by the transfer
 * (url, id, source and kind of step): after a restart a failed row has no
 * reason and says «Не вдалося · A — повторити». The text is the job's own
 * result, copied (the job's buffer is reused) and translated when drawn. */
static struct {
    uint32_t key;
    char text[160];
} failed_reasons[DOWNLOAD_QUEUE_LIMIT];
static size_t failed_reason_next;

static uint32_t row_key(const DownloadRequest *r) {
    uint32_t hash = 2166136261u;
    for (const char *p = r->url; *p; ++p) hash = (hash ^ (uint8_t)*p) * 16777619u;
    hash = (hash ^ 0x1fu) * 16777619u;
    for (const char *p = r->id; *p; ++p) hash = (hash ^ (uint8_t)*p) * 16777619u;
    hash ^= (uint32_t)r->source << 24 ^ (uint32_t)r->unpack << 20 ^ (uint32_t)r->install_local << 16;
    return hash ? hash : 1;
}

static void keep_failed_reason(const DownloadRequest *r, const char *text) {
    uint32_t key = row_key(r);
    size_t slot = DOWNLOAD_QUEUE_LIMIT;
    for (size_t i = 0; i < DOWNLOAD_QUEUE_LIMIT && slot == DOWNLOAD_QUEUE_LIMIT; ++i)
        if (failed_reasons[i].key == key) slot = i;
    if (slot == DOWNLOAD_QUEUE_LIMIT) {
        slot = failed_reason_next;
        failed_reason_next = (failed_reason_next + 1) % DOWNLOAD_QUEUE_LIMIT;
    }
    failed_reasons[slot].key = key;
    snprintf(failed_reasons[slot].text, sizeof(failed_reasons[slot].text), "%s", text ? text : "");
}

const char *failed_row_reason(const DownloadRequest *row) {
    uint32_t key = row_key(row);
    for (size_t i = 0; i < DOWNLOAD_QUEUE_LIMIT; ++i)
        if (failed_reasons[i].key == key && failed_reasons[i].text[0]) return failed_reasons[i].text;
    return NULL;
}

/* DEF-34: the item that ended in a failure stays as the queue's first row,
 * marked failed; the queue goes on past it. A full queue keeps the old way
 * (the item leaves, its toast says why). */
static bool keep_failed_row(void) {
    if (app.queue_count == DOWNLOAD_QUEUE_LIMIT) return false;
    keep_failed_reason(&app.active_transfer, app.download.result);
    DownloadRequest row = app.active_transfer;
    row.failed = 1;
    memmove(&app.queue[1], &app.queue[0], app.queue_count * sizeof(app.queue[0]));
    app.queue[0] = row;
    ++app.queue_count;
    queue_row_inserted(0);
    log_info("queue: failed row kept, %zu queued", app.queue_count);
    return true;
}

/* The failed row goes back to the front, plain, its old reason gone (a new
 * failure brings its own); the caller starts it or saves the queue. */
static void rearm_row(size_t index) {
    DownloadRequest row = app.queue[index];
    row.failed = 0;
    const uint32_t key = row_key(&row);
    for (size_t i = 0; i < DOWNLOAD_QUEUE_LIMIT; ++i)
        if (failed_reasons[i].key == key) failed_reasons[i].text[0] = 0;
    /* While NXLoad updates itself, queue[0] is the parked download that
     * comes back after the update: the row goes right after it. */
    const size_t at = app.update_parked_download && index > 0 ? 1 : 0;
    memmove(&app.queue[at + 1], &app.queue[at], (index - at) * sizeof(app.queue[0]));
    app.queue[at] = row;
    app.queue_index = at;
    log_info("queue: failed row back, %s", source_name(&row));
}

bool retry_failed_row(size_t index) {
    if (index >= app.queue_count || !app.queue[index].failed) return false;
    rearm_row(index);
    if (!app.download_busy && !app.download_paused) {
        launch_next_transfer();
        return true;
    }
    if (!save_download_queue()) strcpy(app.notice, "Не вдалося зберегти чергу завантажень");
    return false;
}

bool same_transfer(const DownloadRequest *a, const DownloadRequest *b) {
    return a->source == b->source && a->unpack == b->unpack && a->install_local == b->install_local && a->app_update == b->app_update &&
           !strcmp(a->url, b->url) && !strcmp(a->id, b->id);
}

int transfer_queued(const DownloadRequest *request) {
    if ((app.download_busy || app.download_paused) && same_transfer(request, &app.active_transfer)) return 2;
    /* A failed row does not count: adding its file again re-arms it (enqueue). */
    for (size_t i = 0; i < app.queue_count; ++i)
        if (!app.queue[i].failed && same_transfer(request, &app.queue[i])) return 1;
    return 0;
}

/* Failed rows still count towards the limit: a full queue with one of them
 * says how to make room. */
const char *queue_full_text(void) {
    for (size_t i = 0; i < app.queue_count; ++i)
        if (app.queue[i].failed) return "Черга повна. Прибери рядки з помилкою (Y)";
    return "Черга заповнена";
}

static const char *enqueue(const DownloadRequest *request, bool jump) {
    if ((app.download_busy || app.download_paused) && same_transfer(request, &app.active_transfer))
        return "Цей файл уже обробляється";
    size_t i = 0;
    while (i < app.queue_count && !same_transfer(request, &app.queue[i])) ++i;
    if (i < app.queue_count) {
        if (!app.queue[i].failed) return "Цей файл уже в черзі";
        /* The file of a failed row: the row comes back as A on it does
         * (first, started when the queue is idle). */
        rearm_row(i);
    } else {
        if (app.queue_count == DOWNLOAD_QUEUE_LIMIT) return queue_full_text();
        app.queue[app.queue_count++] = *request;
        log_info("queue: added %s, %zu queued", source_name(request), app.queue_count);
    }
    if (app.download_busy || app.download_paused) {
        if (!save_download_queue()) return "Не вдалося зберегти чергу завантажень";
        return "Додано до черги";
    }
    bool app_update = request->app_update;
    if (!app_update) set_downloads_tab(TAB_QUEUE);
    launch_next_transfer();
    if (!app_update && jump) {
        app.notice[0] = 0;
        if (app.screen != DOWNLOADS) app.previous = app.screen;
        app.screen = DOWNLOADS;
    }
    return "";
}

const char *enqueue_transfer(const DownloadRequest *request) {
    return enqueue(request, true);
}

const char *enqueue_transfer_here(const DownloadRequest *request) {
    return enqueue(request, false);
}

void choose_transfer(const DownloadRequest *request) {
    app.draft_transfer = *request;
    /* R6: no settings row for install_default any more: focus on row 1. */
    app.download_choice = 0;
    app.choose_download = true;
}

void keep_local_stage(void) {
    DownloadRequest *request = &app.active_transfer;
    FichierJob *job = &app.download;
    if (request->app_update || request->unpack || request->install_local) return;
    // The worker sets a stage flag only after the file is saved under job->path
    // (pipeline.c returns before any stage otherwise), so the flag is the proof:
    // job->result may already hold the stage's error. The atomic load orders the
    // reads of path and stage_archive after it.
    if (!atomic_load(&job->unpacking) && !atomic_load(&job->installing)) return;
    if (!job->path[0]) return;
    snprintf(request->url, sizeof(request->url), "%s", job->path);
    request->id[0] = 0;
    request->source = 0;
    request->unpack = job->stage_archive;
    request->install_local = !job->stage_archive;
    // name, install_after_download, homebrew_port and port_owner stay. The
    // worker no longer reads job->url or job->dlarchive_id at this stage.
    if (!save_download_queue()) strcpy(app.notice, "Не вдалося зберегти чергу завантажень");
}

/* A finished step that leaves a file installed, unpacked or saved: the
 * results pipeline.c and fichier.c set on success (§2.11 «Готово»). */
static bool finished_well(const FichierJob *job) {
    static const char *const good[] = {"Встановлено на microSD", "Архів розпаковано", "Розпаковано ·",
                                       "Порт встановлено", "Файл збережено"};
    if (!job->result || atomic_load(&job->cancelled)) return false;
    if (fichier_job_saved(job)) return true;
    for (size_t i = 0; i < sizeof(good) / sizeof(good[0]); ++i)
        if (!strncmp(job->result, good[i], strlen(good[i])) ||
            !strncmp(job->result, tr(good[i]), strlen(tr(good[i])))) return true; // INST-1: install.c translates its summary
    return false;
}

/* HIST-1: how the transfer that just ended ended, once, in the history
 * (not a pause, not NXLoad's own update: the caller checks). A download
 * that went on to unpack or install is one entry with the end result. */
static void record_history(bool gave_up) {
    const char *result = app.download.result;
    HistoryResult how = atomic_load(&app.download.cancelled) || !strcmp(result, "Download cancelled")
                            ? HISTORY_CANCELLED
                        : finished_well(&app.download) ? HISTORY_DONE
                        : gave_up                      ? HISTORY_GAVE_UP
                                                       : HISTORY_FAILED;
    uint64_t bytes = app.active_transfer.bytes;
    if (!bytes) bytes = atomic_load(&app.download.total);
    if (!bytes && how == HISTORY_DONE) bytes = atomic_load(&app.download.received);
    if (!history_add(&app.active_transfer, how, result, bytes, time(NULL)))
        log_error("history: %s not recorded", source_name(&app.active_transfer));
}

void finish_download(void) {
    if (app.download_busy) keep_local_stage();
    if (app.download_busy && R_SUCCEEDED(waitSingle(waiterForThread(&app.download_thread), 0))) {
        threadWaitForExit(&app.download_thread);
        threadClose(&app.download_thread);
        // A stage that started after the check above and has already ended.
        keep_local_stage();
        app.download_busy = false;
        app.download_finished = true;
        // If the operation has already finished, there is nothing left to interrupt.
        app.confirm_exit = false;
        bool finished_update = app.active_transfer.app_update;
        app.download_paused = (atomic_load(&app.download.pause_requested) ||
                               app.download.resume_blocked || app.download.keep_queued) &&
                              !app.active_transfer.app_update;
        app.header_status_at = 0;
        if (app.download_paused) {
            app.speed = 0;
            if (atomic_load(&app.download.pause_requested) && !app.download.keep_queued)
                app.download.result = "Download paused";
        }
        if (take_drop_on_stop() && app.download_paused) {
            /* Y took this transfer off before it had data: it stopped as a
             * pause so nothing was deleted, and now it leaves the card. */
            app.download_paused = false;
            app.download.result = "Download cancelled";
        }
        bool gave_up = false;
        if (!finished_update) {
            char host[33];
            url_host(app.active_transfer.url, host, sizeof(host));
            gave_up = retry_after_finish(SDL_GetTicks64(), host);
            if (gave_up) {
                app.download.result = RETRY_GAVE_UP_TEXT;
                /* DEF-34: it becomes a failed row; in a full queue there is
                 * no room for one, so it stays paused, as it was before. */
                if (app.queue_count < DOWNLOAD_QUEUE_LIMIT) app.download_paused = false;
            }
        }
        {
            const char *result = app.download.result ? app.download.result : "";
            const char *state = app.download_paused ? "paused" :
                                !strcmp(result, "Download cancelled") ? "cancelled" :
                                finished_well(&app.download) ? "done" : "failed";
            /* The result text only for a failure (a «Готово» says nothing new). */
            const char *why = strcmp(state, "failed") ? "" : result;
            log_info("transfer %s: %s, %llu MiB%s%.*s", state, source_name(&app.active_transfer),
                     (unsigned long long)(atomic_load(&app.download.received) >> 20), *why ? ", " : "",
                     log_cut(why, 40), why);
        }
        if (app.download.update_staged) {
            app.update_ready = true;
            strcpy(app.staged_update_sha, app.active_transfer.update.sha);
        }
        if (app.active_transfer.app_update) {
            snprintf(app.update_notice, sizeof(app.update_notice), "%s", tr_result(app.download.result));
            if (app.update_parked_download) {
                const bool failed = !app.download.update_staged;
                restore_update_parked_download();
                if (failed)
                    snprintf(app.notice, sizeof(app.notice), "%s", app.update_notice);
            }
        }
        /* DEF-34: a final failure (or the attempts ran out) waits as a failed
         * row. Not one whose file DBI is offered for: that dialog is its end. */
        const bool offer_dbi = app.download.dbi_file[0] && !atomic_load(&app.download.cancelled);
        const bool ended = !finished_update && !app.download_paused && app.download.result;
        const bool failed_row = ended && !offer_dbi && !atomic_load(&app.download.cancelled) &&
                                strcmp(app.download.result, "Download cancelled") &&
                                !finished_well(&app.download) && keep_failed_row();
        if (ended) record_history(gave_up);
        if (!save_download_queue())
            strcpy(app.notice, "Не вдалося зберегти чергу завантажень");
        if (offer_dbi)
            offer_installer(app.download.dbi_file, app.download.result);
        refresh_saved();
        /* The card leaves on this frame (no stale «Зараз»): a toast tells how it ended. */
        if (!finished_update && !app.download_paused && app.download.result &&
            strcmp(app.download.result, "Download cancelled")) {
            char line[256];
            if (finished_well(&app.download)) {
                snprintf(line, sizeof(line), tr("Готово: %.200s"), tr(app.active_transfer.name));
                toast_show(TOAST_SUCCESS, line, NULL, NULL);
            } else {
                toast_show(TOAST_ERROR, tr_result(app.download.result), NULL, NULL);
            }
        }
        /* RETRY-1: no toast per attempt; the one above when they run out.
         * DEF-34: «Попереднє» tells how the item that ended last ended, also
         * the queue's last one; not a failed row's reason, which its row
         * shows. A pause is not an end. */
        if (failed_row) app.notice[0] = 0;
        else if (ended)
            snprintf(app.notice, sizeof(app.notice), tr("Попереднє: %.170s"), tr_result(app.download.result));
    }
}
