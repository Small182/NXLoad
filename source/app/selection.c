#define _GNU_SOURCE
#include "selection.h"

#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "fichier.h"
#include "port_ledger.h"
#include "language.h"
#include "app/history.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "app/transfer_state.h"

typedef char FileName[sizeof(((SavedFile *)0)->file)];

static DownloadRequest queue_marks[DOWNLOAD_QUEUE_LIMIT];
static size_t queue_mark_total;
static FileName saved_marks[HISTORY_LIMIT];
static size_t saved_mark_total;
static bool now_focus, on_downloads, zr_down;

/* The set waiting in M3 / M4. «Зараз» can be in it only alone. */
static DownloadRequest cancel_set[DOWNLOAD_QUEUE_LIMIT];
static size_t cancel_total;
static bool cancel_open;

/* The set waiting in M7. */
static FileName delete_set[HISTORY_LIMIT];
static size_t delete_total;
static bool delete_open;

/* Rows Y took off the queue without data, newest last; one Y is one set. */
typedef struct {
    DownloadRequest row;
    size_t place;
    unsigned set;
    bool was_now;
} Removed;
static Removed removed[DOWNLOAD_QUEUE_LIMIT];
static size_t removed_total;
static unsigned removed_set;
static bool drop_on_stop;

static const char *partial_id(const DownloadRequest *row) {
    return row->id[0] ? row->id : NULL;
}

static bool queued(const DownloadRequest *row, size_t *index) {
    for (size_t i = 0; i < app.queue_count; ++i)
        if (same_transfer(row, &app.queue[i])) {
            if (index) *index = i;
            return true;
        }
    return false;
}

static bool saved_listed(const char *file) {
    for (size_t i = 0; i < app.saved_count; ++i)
        if (!strcmp(app.saved[i].file, file)) return true;
    return false;
}

static void prune_marks(void) {
    size_t out = 0;
    for (size_t i = 0; i < queue_mark_total; ++i)
        if (queued(&queue_marks[i], NULL)) queue_marks[out++] = queue_marks[i];
    queue_mark_total = out;
    out = 0;
    for (size_t i = 0; i < saved_mark_total; ++i)
        if (saved_listed(saved_marks[i])) memmove(saved_marks[out++], saved_marks[i], sizeof(FileName));
    saved_mark_total = out;
}

bool selection_tick(u64 held) {
    bool downloads = app.screen == DOWNLOADS, left = !downloads && on_downloads;
    zr_down = held & HidNpadButton_ZR;
    if (downloads && !on_downloads) now_focus = true;
    if (left) undo_drop();
    on_downloads = downloads;
    if (downloads) prune_marks();
    return left;
}

bool zr_held(void) {
    return zr_down;
}

bool now_present(void) {
    return (app.download_busy || app.download_paused) && !app.active_transfer.app_update;
}

bool now_focused(void) {
    return now_focus && now_present();
}

void set_now_focus(bool focused) {
    now_focus = focused;
}

/* DEF-34: a row put in at `index` (a failed one, at the front): a focused row
 * at or after it keeps its focus. */
void queue_row_inserted(size_t index) {
    if (app.downloads_tab == TAB_QUEUE && !now_focus && app.queue_count > 1 && app.queue_index >= index &&
        app.queue_index + 1 < app.queue_count)
        ++app.queue_index;
}

bool queue_row_marked(size_t index) {
    if (index >= app.queue_count) return false;
    for (size_t i = 0; i < queue_mark_total; ++i)
        if (same_transfer(&queue_marks[i], &app.queue[index])) return true;
    return false;
}

bool saved_file_marked(size_t index) {
    if (index >= app.saved_count) return false;
    for (size_t i = 0; i < saved_mark_total; ++i)
        if (!strcmp(saved_marks[i], app.saved[index].file)) return true;
    return false;
}

static void set_queue_mark(size_t index, bool marked) {
    for (size_t i = 0; i < queue_mark_total; ++i)
        if (same_transfer(&queue_marks[i], &app.queue[index])) {
            if (!marked) queue_marks[i] = queue_marks[--queue_mark_total];
            return;
        }
    if (marked && queue_mark_total < DOWNLOAD_QUEUE_LIMIT) queue_marks[queue_mark_total++] = app.queue[index];
}

static void set_saved_mark(size_t index, bool marked) {
    for (size_t i = 0; i < saved_mark_total; ++i)
        if (!strcmp(saved_marks[i], app.saved[index].file)) {
            if (!marked) memmove(saved_marks[i], saved_marks[--saved_mark_total], sizeof(FileName));
            return;
        }
    if (marked && saved_mark_total < HISTORY_LIMIT) strcpy(saved_marks[saved_mark_total++], app.saved[index].file);
}

void toggle_mark(bool queue_side, size_t index) {
    prune_marks();
    if (queue_side && index < app.queue_count) set_queue_mark(index, !queue_row_marked(index));
    else if (!queue_side && index < app.saved_count) set_saved_mark(index, !saved_file_marked(index));
}

void mark_all(bool queue_side) {
    prune_marks();
    size_t count = queue_side ? app.queue_count : app.saved_count;
    bool all = count && (queue_side ? queue_mark_total : saved_mark_total) == count;
    for (size_t i = 0; i < count; ++i) {
        if (queue_side) set_queue_mark(i, !all);
        else set_saved_mark(i, !all);
    }
}

bool all_marked(bool queue_side) {
    prune_marks();
    size_t count = queue_side ? app.queue_count : app.saved_count;
    return count && (queue_side ? queue_mark_total : saved_mark_total) == count;
}

void invert_marks(bool queue_side) {
    prune_marks();
    size_t count = queue_side ? app.queue_count : app.saved_count;
    bool flip[DOWNLOAD_QUEUE_LIMIT > HISTORY_LIMIT ? DOWNLOAD_QUEUE_LIMIT : HISTORY_LIMIT];
    for (size_t i = 0; i < count; ++i) flip[i] = !(queue_side ? queue_row_marked(i) : saved_file_marked(i));
    for (size_t i = 0; i < count; ++i) {
        if (queue_side) set_queue_mark(i, flip[i]);
        else set_saved_mark(i, flip[i]);
    }
}

size_t queue_mark_count(void) {
    size_t n = 0;
    for (size_t i = 0; i < app.queue_count; ++i) n += queue_row_marked(i);
    return n;
}

static bool saved_path(const char *file, char path[320]) {
    if (!file[0] || strchr(file, '/') || !strcmp(file, ".") || !strcmp(file, "..")) return false;
    int bytes = snprintf(path, 320, NXLOAD_DOWNLOAD_DIR "/%s", file);
    return bytes > 0 && bytes < 320;
}

static uint64_t file_bytes(const char *file) {
    char path[320];
    struct stat info;
    return saved_path(file, path) && !stat(path, &info) && S_ISREG(info.st_mode) ? (uint64_t)info.st_size : 0;
}

size_t saved_mark_count(uint64_t *bytes) {
    size_t n = 0;
    if (bytes) *bytes = 0;
    for (size_t i = 0; i < app.saved_count; ++i)
        if (saved_file_marked(i)) {
            ++n;
            if (bytes) *bytes += app.saved[i].bytes;
        }
    return n;
}

uint64_t row_data_bytes(const DownloadRequest *row) {
    if (row->app_update || row->unpack || row->install_local) return 0;
    return fichier_partial_bytes(row->url, partial_id(row));
}

/* «завантажено» under a queued row is drawn every frame but read from microSD
 * once: the sizes are kept until Downloads opens again, a transfer starts,
 * stops or pauses, or the queue changes length (a queued row's partial files
 * change only then). Keyed by the row, so a reorder keeps them. */
typedef struct {
    uint64_t key, bytes;
} ShownBytes;
static ShownBytes shown_bytes[DOWNLOAD_QUEUE_LIMIT];
static size_t shown_count;
static size_t shown_queue_count = (size_t)-1;
static bool shown_busy, shown_paused;

static uint64_t row_key(const DownloadRequest *row) {
    uint64_t hash = 1469598103934665603ull;
    const char *parts[2] = {row->url, row->id};
    for (int p = 0; p < 2; ++p) {
        for (const char *c = parts[p]; *c; ++c) hash = (hash ^ (unsigned char)*c) * 1099511628211ull;
        hash = (hash ^ 0xff) * 1099511628211ull;
    }
    return hash;
}

void forget_shown_bytes(void) {
    shown_count = 0;
    shown_queue_count = (size_t)-1;
}

uint64_t shown_row_bytes(const DownloadRequest *row) {
    if (shown_queue_count != app.queue_count || shown_busy != app.download_busy ||
        shown_paused != app.download_paused) {
        shown_count = 0;
        shown_queue_count = app.queue_count;
        shown_busy = app.download_busy;
        shown_paused = app.download_paused;
    }
    /* A queued row on the same partial files as «Зараз» grows with it while
     * the download runs: show the transfer's own count, read without microSD. */
    if (app.download_busy && transfer_stage() == 0 && !row->app_update && !row->unpack &&
        !row->install_local && !strcmp(row->url, app.active_transfer.url) &&
        !strcmp(row->id, app.active_transfer.id))
        return atomic_load(&app.download.received);
    uint64_t key = row_key(row);
    for (size_t i = 0; i < shown_count; ++i)
        if (shown_bytes[i].key == key) return shown_bytes[i].bytes;
    uint64_t bytes = row_data_bytes(row);
    if (shown_count < DOWNLOAD_QUEUE_LIMIT) shown_bytes[shown_count++] = (ShownBytes){key, bytes};
    return bytes;
}

/* The set Y acts on: the marked rows, else «Зараз» when it has the focus (or
 * the queue is empty), else the focused row. */
static size_t queue_set(DownloadRequest *out, bool *has_now) {
    size_t n = 0;
    *has_now = false;
    for (size_t i = 0; i < app.queue_count; ++i)
        if (queue_row_marked(i)) out[n++] = app.queue[i];
    if (n) return n;
    if (now_present() && (now_focus || !app.queue_count)) {
        out[0] = app.active_transfer;
        *has_now = true;
        return 1;
    }
    if (app.queue_count) {
        out[0] = app.queue[app.queue_index < app.queue_count ? app.queue_index : 0];
        return 1;
    }
    return 0;
}

/* «Зараз» is a local unpack or install, or past its download: Y cancels it
 * as before. Unpack rolls back only what it wrote; install undoes only the
 * content it registered; the saved file stays. */
static bool now_is_local(void) {
    return app.active_transfer.unpack || app.active_transfer.install_local ||
           (app.download_busy && transfer_stage() != 0);
}

bool queue_y_hits_now(void) {
    DownloadRequest set[DOWNLOAD_QUEUE_LIMIT];
    bool has_now;
    queue_set(set, &has_now);
    return has_now;
}

size_t queue_set_preview(bool *with_data) {
    DownloadRequest set[DOWNLOAD_QUEUE_LIMIT];
    bool has_now;
    size_t n = queue_set(set, &has_now);
    *with_data = false;
    if (has_now && now_is_local()) return n;
    /* Drawn every frame: the kept sizes, not microSD (Y itself reads it again). */
    for (size_t i = 0; i < n && !*with_data; ++i) *with_data = shown_row_bytes(&set[i]) != 0;
    return n;
}

static void push_removed(const DownloadRequest *row, size_t place, bool was_now) {
    if (removed_total == DOWNLOAD_QUEUE_LIMIT) {
        memmove(&removed[0], &removed[1], (DOWNLOAD_QUEUE_LIMIT - 1) * sizeof(removed[0]));
        --removed_total;
    }
    removed[removed_total++] = (Removed){.row = *row, .place = place, .set = removed_set, .was_now = was_now};
}

static void stop_now_cancelled(void) {
    app.download_paused = false;
    app.download_finished = true;
    app.download.result = "Download cancelled";
    app.speed = 0;
    app.header_status_at = 0;
}

/* R4 tabs: one tab at a time, and the tab never changes by itself. The
 * screen opens on the tab last used in this run; the first time on «Черга»
 * when it has anything, else on «Збережені». */
static bool tab_known;

void choose_downloads_tab(void) {
    if (!tab_known) app.downloads_tab = app.queue_count || now_present() ? TAB_QUEUE : TAB_SAVED;
    tab_known = true;
}

void set_downloads_tab(DownloadsTab tab) {
    app.downloads_tab = tab < DOWNLOADS_TAB_COUNT ? (uint8_t)tab : TAB_QUEUE;
    tab_known = true;
}

/* Y took «Зараз» away: focus goes to the first queue row; with none the
 * «Черга» tab shows its empty state (R4: no jump to «Збережені»). */
static void focus_after_now(void) {
    now_focus = false;
    app.queue_index = 0;
}

/* Focus never rests on a stale row. When Y or a dialog empties the queue,
 * it goes to «Зараз» if present, else the tab shows its empty state; a list
 * that keeps rows gets its index clamped. */
static void focus_off_empty(void) {
    if (app.queue_count && app.queue_index >= app.queue_count) app.queue_index = app.queue_count - 1;
    if (!app.queue_count) app.queue_index = 0;
    if (app.saved_count && app.saved_index >= app.saved_count) app.saved_index = app.saved_count - 1;
    if (now_focused() || app.downloads_tab != TAB_QUEUE || app.queue_count) return;
    if (now_present()) now_focus = true;
}

bool queue_y(char *toast, size_t size) {
    toast[0] = 0;
    bool has_now;
    size_t n = queue_set(cancel_set, &has_now);
    if (!n) return false;
    if (has_now && now_is_local()) {
        if (app.download_busy) {
            atomic_store(&app.download.pause_requested, false);
            atomic_store(&app.download.cancelled, true);
        }
        return false;
    }
    for (size_t i = 0; i < n; ++i)
        if (row_data_bytes(&cancel_set[i])) {
            cancel_total = n;
            cancel_open = true;
            return true;
        }
    ++removed_set;
    if (has_now) {
        push_removed(&app.active_transfer, 0, true);
        if (app.download_busy) {
            /* Stopped as a pause, so a part file made in this instant stays
             * on microSD; finish_download() then takes it off the card. */
            atomic_store(&app.download.pause_requested, true);
            atomic_store(&app.download.cancelled, true);
            drop_on_stop = true;
        } else {
            stop_now_cancelled();
        }
        focus_after_now();
    } else {
        for (size_t i = app.queue_count; i-- > 0;)
            for (size_t k = 0; k < n; ++k)
                if (same_transfer(&cancel_set[k], &app.queue[i])) {
                    push_removed(&app.queue[i], i, false);
                    remove_queued(i);
                    break;
                }
        focus_off_empty();
    }
    save_download_queue();
    if (n == 1) snprintf(toast, size, tr("Прибрано: %.150s"), tr(cancel_set[0].name));
    else snprintf(toast, size, tr("Прибрано з черги: %zu"), n);
    return false;
}

/* M3 over «Зараз» asks about a download in progress. The transfer keeps
 * going while it asks; once it is past the download (complete, installing,
 * gone) there is no part left to cancel, so the question goes away instead
 * of staying on screen with a hold A that would do nothing. */
static void drop_stale_cancel(void) {
    if (!cancel_open || cancel_total != 1) return;
    const DownloadRequest *row = &cancel_set[0];
    if (queued(row, NULL)) return;
    if (now_present() && same_transfer(row, &app.active_transfer) &&
        (app.download_paused || network_download_active()))
        return;
    cancel_open = false;
}

bool cancel_dialog_open(void) {
    drop_stale_cancel();
    return cancel_open;
}

/* HIST-1 «Очистити історію»: the hold-A dialog over «Історія». */
static bool clear_open;

void clear_history_ask(void) {
    clear_open = history_count() > 0;
}

bool clear_history_open(void) {
    return clear_open;
}

void clear_history_close(void) {
    clear_open = false;
}

bool clear_history_confirm(void) {
    clear_open = false;
    return history_clear();
}

bool downloads_dialog_open(void) {
    drop_stale_cancel();
    return cancel_open || delete_open || clear_open;
}

void cancel_dialog_close(void) {
    cancel_open = false;
}

/* A queued row's partial file is also «Зараз»'s when both download the same
 * URL and ID; then it is not this row's to delete. */
static bool shares_now_partial(const DownloadRequest *row) {
    return now_present() && !strcmp(row->url, app.active_transfer.url) &&
           !strcmp(row->id, app.active_transfer.id);
}

void cancel_dialog_confirm(void) {
    for (size_t k = 0; k < cancel_total; ++k) {
        const DownloadRequest *row = &cancel_set[k];
        size_t index;
        if (now_present() && same_transfer(row, &app.active_transfer)) {
            if (app.download_paused) {
                fichier_discard_partial(app.active_transfer.url, partial_id(&app.active_transfer));
                stop_now_cancelled();
            } else if (network_download_active()) {
                /* The worker stops and deletes the partial files itself. */
                atomic_store(&app.download.pause_requested, false);
                atomic_store(&app.download.cancelled, true);
            }
            /* Past the download by now: the file is complete, nothing to cancel. */
            focus_after_now();
        } else if (queued(row, &index)) {
            if (!shares_now_partial(row)) {
                fichier_discard_partial(row->url, partial_id(row));
                forget_shown_bytes();
            }
            remove_queued(index);
        }
    }
    cancel_open = false;
    focus_off_empty();
    save_download_queue();
}

size_t cancel_set_count(void) {
    return cancel_total;
}

size_t cancel_data_count(uint64_t *bytes) {
    size_t n = 0;
    *bytes = 0;
    for (size_t i = 0; i < cancel_total; ++i) {
        uint64_t have = row_data_bytes(&cancel_set[i]);
        if (have) {
            ++n;
            *bytes += have;
        }
    }
    return n;
}

const char *cancel_first_name(void) {
    return cancel_total ? cancel_set[0].name : "";
}

bool cancel_has_now(uint64_t *have, uint64_t *total) {
    if (cancel_total != 1 || !now_present() || !same_transfer(&cancel_set[0], &app.active_transfer)) return false;
    *have = atomic_load(&app.download.received);
    *total = atomic_load(&app.download.total);
    return true;
}

size_t undo_count(void) {
    return removed_total;
}

size_t undo_restore(void) {
    if (!removed_total) return 0;
    unsigned set = removed[removed_total - 1].set;
    size_t first = removed_total;
    while (first && removed[first - 1].set == set) --first;
    size_t restored = 0;
    /* Removed from the highest place down, so put back from the lowest up. */
    for (size_t k = removed_total; k-- > first;) {
        Removed *r = &removed[k];
        bool stopping_now = r->was_now && drop_on_stop && same_transfer(&r->row, &app.active_transfer);
        if (queued(&r->row, NULL) || app.queue_count == DOWNLOAD_QUEUE_LIMIT) continue;
        if (!stopping_now && now_present() && same_transfer(&r->row, &app.active_transfer)) continue;
        size_t place = r->place < app.queue_count ? r->place : app.queue_count;
        memmove(&app.queue[place + 1], &app.queue[place], (app.queue_count - place) * sizeof(app.queue[0]));
        app.queue[place] = r->row;
        ++app.queue_count;
        ++restored;
    }
    removed_total = first;
    if (restored) save_download_queue();
    return restored;
}

void undo_drop(void) {
    removed_total = 0;
}

bool take_drop_on_stop(void) {
    bool drop = drop_on_stop;
    drop_on_stop = false;
    return drop;
}

static bool file_in_use(const char *file) {
    char path[320];
    return saved_path(file, path) && app.download_busy &&
           (app.active_transfer.unpack || app.active_transfer.install_local) &&
           !strcmp(path, app.active_transfer.url);
}

bool saved_y(char *toast, size_t size) {
    toast[0] = 0;
    delete_total = 0;
    for (size_t i = 0; i < app.saved_count; ++i)
        if (saved_file_marked(i)) strcpy(delete_set[delete_total++], app.saved[i].file);
    if (!delete_total && app.saved_index < app.saved_count)
        strcpy(delete_set[delete_total++], app.saved[app.saved_index].file);
    if (!delete_total) return false;
    if (delete_busy_count() == delete_total) {
        snprintf(toast, size, "%s", tr("Файл зараз обробляється"));
        delete_total = 0;
        return false;
    }
    delete_open = true;
    return true;
}

bool delete_dialog_open(void) {
    return delete_open;
}

void delete_dialog_close(void) {
    delete_open = false;
}

static void forget_saved(const char *file) {
    size_t out = 0;
    for (size_t i = 0; i < app.saved_count; ++i)
        if (strcmp(app.saved[i].file, file)) app.saved[out++] = app.saved[i];
    app.saved_count = out;
    if (app.saved_index && app.saved_index >= app.saved_count) app.saved_index = app.saved_count ? app.saved_count - 1 : 0;
}

void delete_dialog_confirm(void) {
    size_t failed = 0, deleted = 0;
    for (size_t k = 0; k < delete_total; ++k) {
        const char *file = delete_set[k];
        char path[320];
        if (file_in_use(file) || !saved_listed(file) || !saved_path(file, path)) continue;
        if (unlink(path)) {
            ++failed;
            continue;
        }
        port_owner_remove_sidecar(path); /* DEF-1b: the owner sidecar goes with its archive */
        ++deleted;
        for (size_t i = app.queue_count; i > 0; --i)
            if ((app.queue[i - 1].unpack || app.queue[i - 1].install_local) &&
                !strcmp(path, app.queue[i - 1].url)) remove_queued(i - 1);
        forget_saved(file);
    }
    delete_open = false;
    delete_total = 0;
    prune_marks();
    focus_off_empty();
    if (failed) {
        strcpy(app.notice, "Не вдалося видалити файл");
    } else if (deleted) {
        app.notice[0] = 0;
        app.deleted_until = SDL_GetTicks64() + 3000;
    }
    app.header_status_at = 0;
    /* As 1.0.5.6: the queue file is rewritten only when a file went away. */
    if (deleted) save_download_queue();
}

size_t delete_set_count(uint64_t *bytes) {
    size_t n = 0;
    *bytes = 0;
    for (size_t k = 0; k < delete_total; ++k)
        if (!file_in_use(delete_set[k])) {
            ++n;
            *bytes += file_bytes(delete_set[k]);
        }
    return n;
}

const char *delete_set_name(size_t index) {
    for (size_t k = 0; k < delete_total; ++k)
        if (!file_in_use(delete_set[k]) && !index--) return delete_set[k];
    return NULL;
}

size_t delete_busy_count(void) {
    size_t n = 0;
    for (size_t k = 0; k < delete_total; ++k) n += file_in_use(delete_set[k]);
    return n;
}

size_t delete_queue_rows(void) {
    size_t n = 0;
    for (size_t k = 0; k < delete_total; ++k) {
        char path[320];
        if (file_in_use(delete_set[k]) || !saved_path(delete_set[k], path)) continue;
        for (size_t i = 0; i < app.queue_count; ++i)
            n += (app.queue[i].unpack || app.queue[i].install_local) && !strcmp(path, app.queue[i].url);
    }
    return n;
}

bool sd_space(uint64_t *available, uint64_t *capacity) {
    FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");
    s64 free_bytes = 0, total = 0;
    if (!sd || R_FAILED(fsFsGetFreeSpace(sd, "/", &free_bytes)) || R_FAILED(fsFsGetTotalSpace(sd, "/", &total)) ||
        total <= 0 || free_bytes < 0 || free_bytes > total)
        return false;
    *available = (uint64_t)free_bytes;
    *capacity = (uint64_t)total;
    return true;
}
