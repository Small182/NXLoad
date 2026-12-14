#define _GNU_SOURCE
#include "input_dialogs.h"

#include <string.h>
#include <unistd.h>

#include "ui/dialogs.h"
#include "ui/input.h"
#include "app/power.h"
#include "app/queue.h"
#include "app/update_flow.h"
#include "app/transfer_state.h"

static void open_update_details(void) {
    const char *notes = app.update_check.details;
    app.update_details_open = true;
    app.update_details_scroll = app.update_line_count = 0;
    for (const char *p = notes; *p;) {
        char line[256];
        size_t length = strcspn(p, "\n");
        size_t bytes = SDL_min(length, sizeof(line) - 1);
        while (bytes > 1 && ((unsigned char)p[bytes] & 0xc0) == 0x80) --bytes;
        const char *end = p + bytes;
        if (bytes) {
            memcpy(line, p, bytes);
            line[bytes] = 0;
            int extent = 0, characters = 0;
            if (TTF_MeasureUTF8(app.small, line, UPDATE_NOTES_WIDTH - 8, &extent, &characters) == 0) {
                end = p;
                while (end < p + bytes && characters-- > 0)
                    do { ++end; } while (end < p + bytes && ((unsigned char)*end & 0xc0) == 0x80);
                if (end == p)
                    do { ++end; } while (end < p + bytes && ((unsigned char)*end & 0xc0) == 0x80);
            }
            if (end < p + length) {
                const char *word = end;
                while (word > p && word[-1] != ' ') --word;
                if (word > p) end = word;
            }
        }
        const char *visible = end;
        while (visible > p && visible[-1] == ' ') --visible;
        app.update_lines[app.update_line_count].offset = (uint16_t)(p - notes);
        app.update_lines[app.update_line_count++].length = (uint16_t)(visible - p);
        p = end;
        while (*p == ' ') ++p;
        if (*p == '\n') ++p;
    }
}

static bool scroll_update_details(int lines) {
    int previous = app.update_details_scroll;
    int maximum = SDL_max(0, app.update_line_count - UPDATE_NOTES_ROWS);
    app.update_details_scroll = SDL_clamp(previous + lines, 0, maximum);
    return previous != app.update_details_scroll;
}

static void open_installer(void) {
    if (app.download_busy || queue_runnable()) return;  /* DEF-34: failed rows do not wait */
    const char *paths[] = {
        "sdmc:/switch/DBI/DBI.nro", "sdmc:/switch/DBI.nro",
        "sdmc:/switch/DBI/dbi.nro", "sdmc:/switch/dbi.nro"
    };
    app.installer_error = "DBI не знайдено. Потрібен DBI.nro в папці switch/DBI/.";
    for (size_t i = 0; i < sizeof(paths) / sizeof(paths[0]); ++i) {
        if (access(paths[i], R_OK)) continue;
        app.installer_error = "Не вдалося відкрити DBI";
        if (envHasNextLoad() && R_SUCCEEDED(envSetNextLoad(paths[i], paths[i]))) {
            app.close = true;
            return;
        }
    }
}

void ask_exit(void) {
    app.confirm_exit = true;
    app.confirm_exit_installing = app.download_busy && transfer_stage() == 2;
}

void input_confirm_exit(u64 buttons) {
    switch (dialog_input(exit_dialog(), buttons)) {
    case DIALOG_ACTION:
        /* Today's exit path: a network download pauses (the queue file
         * keeps it for the next start), then NXLoad closes. */
        if (network_download_active() && !app.active_transfer.app_update) {
            atomic_store(&app.download.pause_requested, true);
            atomic_store(&app.download.cancelled, true);
        }
        app.confirm_exit = false;
        app.close = true;
        break;
    case DIALOG_BACK: app.confirm_exit = false; break;
    default: break;
    }
}

/* Any button wakes the screen; input() drops that press. */
void input_dimmed(u64 buttons) {
    if (buttons) wake_download_screen();
}

void input_confirm_install(u64 buttons) {
    switch (dialog_input(installer_dialog(), buttons)) {
    case DIALOG_BACK: app.confirm_install = false; break;
    case DIALOG_ACTION: open_installer(); break;
    default: break;
    }
}

void input_update_dialog(u64 buttons) {
    if (app.update_details_open) {
        if (buttons & (HidNpadButton_B | HidNpadButton_X)) app.update_details_open = false;
        else if (buttons & up_buttons) scroll_update_details(-1);
        else if (buttons & down_buttons) scroll_update_details(1);
        return;
    }
    switch (dialog_input(update_offer_dialog(), buttons)) {
    case DIALOG_ACTION: respond_to_update(true); break;
    case DIALOG_BACK: respond_to_update(false); break;
    case DIALOG_EXTRA: open_update_details(); break;
    default: break;
    }
}
