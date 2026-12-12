#define _GNU_SOURCE
#include "power.h"

#include "app/transfer_state.h"
#include "platform/log.h"

/* DEF-31: the screen goes black with a drifting card (ui/screen_downloads.c);
 * the backlight stays on and its brightness is left as it is. */
void darken_download_screen(void) {
    app.dimmed = true;
    log_info("screen off");
}

void wake_download_screen(void) {
    if (app.dimmed) log_info("screen on");
    app.dimmed = false;
}

void keep_console_awake(bool enabled) {
    if (enabled) {
        if (app.sleep_control != SLEEP_UNCHANGED) return;
        bool already_disabled = false;
        if (R_SUCCEEDED(appletIsAutoSleepDisabled(&already_disabled)) && already_disabled)
            return;
        if (R_SUCCEEDED(appletSetAutoSleepDisabled(true)))
            app.sleep_control = SLEEP_APPLET;
        else if (R_SUCCEEDED(appletSetMediaPlaybackState(true)))
            app.sleep_control = SLEEP_MEDIA;
    } else if (app.sleep_control != SLEEP_UNCHANGED) {
        Result rc = app.sleep_control == SLEEP_APPLET ? appletSetAutoSleepDisabled(false) :
                    appletSetMediaPlaybackState(false);
        if (R_SUCCEEDED(rc)) app.sleep_control = SLEEP_UNCHANGED;
    }
}

void app_lifecycle_hook(AppletHookType hook, void *unused) {
    (void)unused;
    bool focused = appletGetFocusState() == AppletFocusState_InFocus;
    if (hook == AppletHookType_OnFocusState)
        keep_console_awake(focused);
    else if (hook == AppletHookType_OnExitRequest) {
        keep_console_awake(false);
        // System-driven exits cannot display confirmation; preserve network
        // progress as early as possible before standard shutdown cleanup.
        if (network_download_active() && !app.active_transfer.app_update) {
            atomic_store(&app.download.pause_requested, true);
            atomic_store(&app.download.cancelled, true);
        }
    }

    if (app.dimmed && (hook == AppletHookType_OnExitRequest ||
                      hook == AppletHookType_OnOperationMode ||
                      (hook == AppletHookType_OnFocusState && !focused)))
        wake_download_screen();
}
