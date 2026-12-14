#define _GNU_SOURCE
#include "input_downloads.h"

#include <stdio.h>
#include <string.h>

#include "ui/dialogs.h"
#include "ui/input.h"
#include "app/queue_file.h"
#include "app/transfer_state.h"
#include "app/auto_retry.h"
#include "app/queue.h"
#include "app/update_flow.h"
#include "app/saved.h"
#include "app/selection.h"
#include "language.h"
#include "ui/panel.h"
#include "ui/toast.h"
#include "ui/input_game.h"
#include "ui/input_library.h"
#include "ui/screen_downloads.h"
#include "app/favorites.h"
#include "app/history.h"
#include "app/view.h"

void input_download_choice(u64 buttons) {
    /* M9: B back to the page, A to «Збережені». A set A made on its own goes
     * either way; marks the user set with X stay (game_batch_cancel). */
    if (app.batch_count && add_space_is_short()) {
        enum dialog_result result = dialog_input(choose_download_dialog(), buttons);
        if (result == DIALOG_NONE || result == DIALOG_EXTRA) return;
        app.choose_download = false;
        add_space_short(false);
        game_batch_cancel();
        if (result == DIALOG_ACTION) {
            open_downloads();
            set_downloads_tab(TAB_SAVED);
        }
        return;
    }
    switch (dialog_input(choose_download_dialog(), buttons)) {
    case DIALOG_BACK:
        app.choose_download = false;
        game_batch_cancel();
        break;
    case DIALOG_ACTION:
        app.choose_download = false;
        /* R5: from the game page every marked file takes the one choice. */
        if (app.batch_count) {
            game_batch_enqueue(app.download_choice);
            break;
        }
        app.draft_transfer.install_after_download = app.download_choice == 1;
        strcpy(app.notice, enqueue_transfer(&app.draft_transfer));
        break;
    default: break;
    }
}

void input_downloads_dialog(u64 buttons) {
    if (saved_install_open()) {
        switch (dialog_input(downloads_dialog(), buttons)) {
        case DIALOG_ACTION: saved_install_confirm(); break;
        case DIALOG_BACK: saved_install_close(); break;
        default: break;
        }
        return;
    }
    if (clear_history_open()) {
        switch (dialog_input(downloads_dialog(), buttons)) {
        case DIALOG_ACTION:
            if (!clear_history_confirm()) toast_show(TOAST_ERROR, tr("Не вдалося зберегти історію"), NULL, NULL);
            break;
        case DIALOG_BACK: clear_history_close(); break;
        default: break;
        }
        return;
    }
    bool deleting = delete_dialog_open();
    switch (dialog_input(downloads_dialog(), buttons)) {
    case DIALOG_ACTION:
        if (deleting) delete_dialog_confirm();
        else cancel_dialog_confirm();
        break;
    case DIALOG_BACK:
        delete_dialog_close();
        cancel_dialog_close();
        break;
    default: break;
    }
}

/* ZL undoes only on the queue side of «Завантаження»; on the saved side it
 * opens DBI, and elsewhere it is another key. */
static bool undo_key_live(void) {
    /* ZL undoes only on the queue side of Downloads, with nothing over it. */
    return app.screen == DOWNLOADS && !app.settings_open && !panel_open() && app.downloads_tab == TAB_QUEUE;
}

static void queue_side_y(void) {
    char toast[256];
    /* RETRY-1: Y during the countdown stops the attempts; the item stays
     * paused with «A — повторити» and nothing is deleted. */
    if (retry_waiting() && queue_y_hits_now()) {
        retry_stop();
        toast_show(TOAST_INFO, tr("Автоповтор зупинено"), NULL, NULL);
        return;
    }
    if (queue_y(toast, sizeof(toast))) return;
    if (toast[0]) {
        toast_show(TOAST_INFO, toast, "ZL", tr("Повернути"));
        toast_key_when(undo_key_live);
    }
    if (app.queue_index && app.queue_index >= app.queue_count) app.queue_index = app.queue_count ? app.queue_count - 1 : 0;
}

void downloads_undo(void) {
    size_t restored = undo_restore();
    toast_clear();
    if (restored) {
        char line[96];
        snprintf(line, sizeof(line), tr("Повернуто в чергу: %zu"), restored);
        toast_show(TOAST_SUCCESS, line, NULL, NULL);
    } else if (app.queue_count == DOWNLOAD_QUEUE_LIMIT) {
        toast_show(TOAST_ERROR, tr(queue_full_text()), NULL, NULL);
    }
}

/* The game page of game_key, focused on the same kind (and version): in the
 * next source after `catalog` («Інше джерело»), or from it on (same, HIST-1
 * «Історія»). catalog is CatalogSource + 1, 0 when unknown. */
static void open_game_at(const char *game_key, uint8_t catalog, uint8_t kind, const char *version, bool same) {
    char key[CATALOG_TEXT];
    for (size_t i = 0; game_key[0] && i < app.entry_count; ++i) {
        make_favorite_key(key, entry_title(&app.entries[i]));
        if (strcmp(key, game_key)) continue;
        open_game(&app.entries[i]);
        app.game_want.pending = app.game_want.back = true;
        app.game_want.same = same;
        app.game_want.from = (uint8_t)(catalog ? catalog - 1 : 0);
        app.game_want.kind = kind;
        snprintf(app.game_want.version, sizeof(app.game_want.version), "%s", version);
        return;
    }
    toast_show(TOAST_INFO, tr("Гру не знайдено в каталозі"), NULL, NULL);
}

/* «Інше джерело» (R5b): the failed item's game page, focused on the same
 * kind (and version) in the next source; the item stays until Y. */
static void other_source(void) {
    const DownloadRequest *r = &app.active_transfer;
    open_game_at(r->game_key, r->catalog, r->kind, r->version, false);
}

/* HIST-1 «Історія»: A opens the entry's game page, Y takes the entry away
 * at once (a record only, no file goes), Up/Down move. */
static void input_history(u64 buttons) {
    size_t count = history_count();
    if (!count) return;
    if (buttons & HidNpadButton_Y) {
        if (!history_remove(history_focus())) toast_show(TOAST_ERROR, tr("Не вдалося зберегти історію"), NULL, NULL);
        return;
    }
    set_history_focus(move(history_focus(), count, buttons));
    if (buttons & HidNpadButton_A) {
        const HistoryEntry *entry = history_entry(history_focus());
        open_game_at(entry->game_key, entry->catalog, entry->kind, entry->version, true);
    }
}

/* R4 tabs, HIST-1 three of them: L / Left one to the left, R / Right one to
 * the right, stopping at the ends (R9-d leaves horizontal moves as they
 * were: no wrap, like the settings tabs). */
static void step_tab(int step) {
    int next = (int)app.downloads_tab + step;
    if (next >= 0 && next < DOWNLOADS_TAB_COUNT) set_downloads_tab((DownloadsTab)next);
}

void input_downloads(u64 buttons) {
    bool queue_side = app.downloads_tab == TAB_QUEUE;
    if (buttons & HidNpadButton_B) {
        app.screen = app.previous;
        return;
    }
    if (app.downloads_tab == TAB_HISTORY) {
        if (buttons & (left_buttons | HidNpadButton_L)) step_tab(-1);
        else if (buttons & (right_buttons | HidNpadButton_R)) step_tab(1);
        else input_history(buttons);
        return;
    }
    if ((buttons & HidNpadButton_A) && queue_side) {
        /* DEF-34: A on a failed row: back to the front, started at once when
         * the line is free, else next. */
        if (!now_focused() && app.queue_index < app.queue_count && app.queue[app.queue_index].failed) {
            if (!retry_failed_row(app.queue_index)) toast_show(TOAST_INFO, tr("Буде наступним у черзі"), NULL, NULL);
            return;
        }
        if (downloads_other_sources()) {
            other_source();
            return;
        }
        if (app.download_paused) {
            start_active_transfer();
            return;
        }
        if (network_download_active() && !app.active_transfer.app_update) {
            atomic_store(&app.download.pause_requested, true);
            atomic_store(&app.download.cancelled, true);
            app.notice[0] = 0;
            return;
        }
    }
    /* An empty «Збережені» has no file for A, X, Y or ZL to act on. */
    bool no_file = !queue_side && !app.saved_count;
    if (no_file) buttons &= ~(u64)(HidNpadButton_A | HidNpadButton_X | HidNpadButton_Y | HidNpadButton_ZL);
    if (buttons & HidNpadButton_Y) {
        if (queue_side) {
            queue_side_y();
        } else {
            char toast[96];
            if (!saved_y(toast, sizeof(toast)) && toast[0]) toast_show(TOAST_ERROR, toast, NULL, NULL);
        }
        return;
    }
    if (buttons & HidNpadButton_X) {
        if (zr_held()) mark_all(queue_side);
        else if (queue_side && !now_focused() && app.queue_count) toggle_mark(true, app.queue_index);
        else if (!queue_side) toggle_mark(false, app.saved_index);
        return;
    }
    if (buttons & HidNpadButton_ZL) {
        if (queue_side) {
            downloads_undo();
        } else if (queue_runnable() || app.download_busy) {
            toast_show(TOAST_INFO, tr("DBI відкриється, коли черга порожня"), NULL, NULL);
        } else {
            offer_installer(app.saved[app.saved_index].file, NULL);
        }
        return;
    }
    /* R4 tabs: «Черга», «Збережені», «Історія» left to right. */
    if (buttons & (left_buttons | HidNpadButton_L)) step_tab(-1);
    else if (buttons & (right_buttons | HidNpadButton_R)) step_tab(1);
    if (app.downloads_tab == TAB_HISTORY) return;
    queue_side = app.downloads_tab == TAB_QUEUE;
    if (queue_side && now_focused()) {
        /* The header takes no focus (R1-3). «Зараз» is the first row: a
         * fresh Up wraps to the last queued file (R9-d). */
        if ((buttons & up_buttons) && app.queue_count && !held_repeat()) {
            set_now_focus(false);
            app.queue_index = app.queue_count - 1;
        } else if ((buttons & down_buttons) && app.queue_count) {
            set_now_focus(false);
            app.queue_index = 0;
        }
        return;
    }
    /* Up from the first queued file goes to «Зараз»; a fresh Down from the
     * last one wraps to it (R9-d). Without «Зараз», move() wraps. */
    if (queue_side && now_present() &&
        (((buttons & up_buttons) && !app.queue_index) ||
         ((buttons & down_buttons) && app.queue_index + 1 >= app.queue_count && !held_repeat()))) {
        set_now_focus(true);
        return;
    }
    if (queue_side) app.queue_index = move(app.queue_index, app.queue_count, buttons);
    else app.saved_index = move(app.saved_index, app.saved_count, buttons);
    if ((buttons & HidNpadButton_A) && !queue_side && app.saved_count) {
        const char *selected_file = app.saved[app.saved_index].file;
        /* M5: the marked packages, else the focused one; an archive opens
         * the unpack choice as before; NSZ and others go to DBI. */
        if (saved_install_start()) return;
        if (saved_archive(selected_file)) start_saved(selected_file, true);
        else if (!app.download_busy && !queue_runnable()) offer_installer(selected_file, "Цей формат встановлює DBI");
        else strcpy(app.notice, "DBI можна відкрити після завершення черги");
    }
}
