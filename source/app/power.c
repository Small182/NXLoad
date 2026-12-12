#define _GNU_SOURCE
#include "power.h"

#include "app/transfer_state.h"
#include "platform/log.h"

void darken_download_screen(void) {
    app.dimmed = true;
    log_info("screen off");
    if (appletGetOperationMode() != AppletOperationMode_Handheld ||
        appletGetFocusState() != AppletFocusState_InFocus) return;
    if (R_SUCCEEDED(appletSetLcdBacklightOffEnabled(true))) {
        app.backlight = BACKLIGHT_APPLET;
        return;
    }
    if (R_FAILED(lblInitialize())) return;
    LblBacklightSwitchStatus status;
    if (R_SUCCEEDED(lblGetBacklightSwitchStatus(&status)) &&
        (status == LblBacklightSwitchStatus_Enabled || status == LblBacklightSwitchStatus_Enabling) &&
        R_SUCCEEDED(lblSwitchBacklightOff(0))) {
        app.backlight = BACKLIGHT_LBL;
    } else {
        lblExit();
    }
}

bool wake_download_screen(void) {
    if (app.backlight == BACKLIGHT_APPLET && R_FAILED(appletSetLcdBacklightOffEnabled(false)))
        return false;
    if (app.backlight == BACKLIGHT_LBL) {
        if (R_FAILED(lblSwitchBacklightOn(0))) return false;
        lblExit();
    }
    app.backlight = BACKLIGHT_UNCHANGED;
    app.dimmed = false;
    log_info("screen on");
    return true;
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
