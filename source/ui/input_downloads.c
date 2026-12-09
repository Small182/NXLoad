#define _GNU_SOURCE
#include "input_downloads.h"

#include <string.h>

#include "ui/dialogs.h"
#include "ui/input.h"
#include "app/queue_file.h"
#include "app/transfer_state.h"
#include "app/queue.h"
#include "app/saved.h"

void input_download_choice(u64 buttons) {
    switch (dialog_input(choose_download_dialog(), buttons)) {
    case DIALOG_BACK: app.choose_download = false; break;
    case DIALOG_ACTION:
        app.choose_download = false;
        app.draft_transfer.install_after_download = app.download_choice == 1;
        strcpy(app.notice, enqueue_transfer(&app.draft_transfer));
        break;
    default: break;
    }
}

void input_delete_file(u64 buttons) {
    switch (dialog_input(delete_file_dialog(), buttons)) {
    case DIALOG_ACTION: delete_saved_file(); break;
    case DIALOG_BACK: app.delete_file[0] = 0; break;
    default: break;
    }
}

void input_downloads(u64 buttons) {
    if (buttons & HidNpadButton_B) {
        app.top_focus = TOP_NONE;
        app.screen = app.previous;
        return;
    }
    if ((buttons & HidNpadButton_A) && (app.queue_focus || !app.saved_count)) {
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
    if ((buttons & HidNpadButton_Y) && app.download_paused) {
        fichier_discard_partial(app.active_transfer.url, app.active_transfer.id[0] ?
                                app.active_transfer.id : NULL);
        app.download_paused = false;
        app.download_finished = true;
        app.download.result = "Download cancelled";
        app.speed = 0;
        save_download_queue();
        return;
    }
    if ((buttons & HidNpadButton_Y) && app.download_busy) {
        atomic_store(&app.download.pause_requested, false);
        atomic_store(&app.download.cancelled, true);
        return;
    }
    if (navigate_header(buttons)) return;
    if (buttons & (left_buttons | HidNpadButton_L)) app.queue_focus = false;
    if (buttons & (right_buttons | HidNpadButton_R)) app.queue_focus = true;
    if ((buttons & up_buttons) && !(app.queue_focus ? app.queue_index : app.saved_index)) {
        app.top_focus = app.queue_focus ? TOP_SETTINGS : TOP_SEARCH;
        return;
    }
    if (app.queue_focus) app.queue_index = move(app.queue_index, app.queue_count, buttons);
    else app.saved_index = move(app.saved_index, app.saved_count, buttons);
    if ((buttons & HidNpadButton_ZL) && !app.queue_focus && app.saved_count &&
        !app.download_busy && !app.queue_count) {
        offer_installer(app.saved[app.saved_index].file, NULL);
        return;
    }
    if (buttons & HidNpadButton_X) {
        if (app.queue_focus && app.queue_count) {
            remove_queued(app.queue_index);
            save_download_queue();
        }
        else if (!app.queue_focus && app.saved_count)
            strcpy(app.delete_file, app.saved[app.saved_index].file);
        return;
    }
    if ((buttons & HidNpadButton_A) && !app.queue_focus && app.saved_count) {
        const char *selected_file = app.saved[app.saved_index].file;
        if (saved_archive(selected_file)) start_saved(selected_file, true);
        else if (saved_installable(selected_file)) start_saved(selected_file, false);
        else if (!app.download_busy && !app.queue_count) offer_installer(selected_file, NULL);
        else strcpy(app.notice, "DBI можна відкрити після завершення черги");
    }
}
