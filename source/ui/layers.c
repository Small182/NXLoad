#include "layers.h"

#include "app/app.h"
#include "app/transfer_state.h"

bool layer_open(enum layer layer) {
    switch (layer) {
    case LAYER_SCREEN: return true;
    case LAYER_UPDATING: return update_in_progress();
    case LAYER_CONFIRM_EXIT: return app.confirm_exit;
    case LAYER_DIMMED: return app.dimmed;
    case LAYER_CONFIRM_INSTALL: return app.confirm_install;
    /* main.c update_dialog_visible() at 1acbe78, byte for byte: the
     * exclusions are part of today's order, so they stay. */
    case LAYER_UPDATE_DIALOG:
        return app.update_offered && !app.fullscreen_shot && !app.trailer_open && !app.choose_download &&
               !app.confirm_install && !app.delete_file[0] && !app.filters_open;
    case LAYER_TRAILER: return app.trailer_open;
    case LAYER_FULLSCREEN_SHOT: return app.fullscreen_shot;
    case LAYER_CHOOSE_DOWNLOAD: return app.choose_download;
    case LAYER_DELETE_FILE: return app.delete_file[0];
    case LAYER_SETTINGS: return app.settings_open;
    case LAYER_FILTERS: return app.filters_open;
    }
    return false;
}

enum layer top_layer(const enum layer *order, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (layer_open(order[i])) return order[i];
    return LAYER_SCREEN;
}

/* The orders as main.c had them at 1acbe78 (line numbers of that commit). */

/* input(), main.c:584-603; "+" (586) sits after confirm exit, and "-" (598)
 * is the screen's when filters are closed. */
const enum layer input_layers[] = {
    LAYER_UPDATING, LAYER_CONFIRM_EXIT, LAYER_DIMMED, LAYER_CONFIRM_INSTALL,
    LAYER_UPDATE_DIALOG, LAYER_TRAILER, LAYER_FULLSCREEN_SHOT, LAYER_CHOOSE_DOWNLOAD,
    LAYER_DELETE_FILE, LAYER_SETTINGS, LAYER_FILTERS,
};

/* touch_tap(), main.c:312-370; the top bar (384) comes after settings. */
const enum layer touch_tap_layers[] = {
    LAYER_CONFIRM_EXIT, LAYER_CONFIRM_INSTALL, LAYER_TRAILER, LAYER_FULLSCREEN_SHOT,
    LAYER_UPDATE_DIALOG, LAYER_DELETE_FILE, LAYER_CHOOSE_DOWNLOAD, LAYER_FILTERS,
    LAYER_SETTINGS,
};

/* touch_swipe(), main.c:295-303; the first seven drop the swipe (295-296),
 * then the 42 px check (297), then the trailer and the full-screen shot. */
const enum layer touch_swipe_layers[] = {
    LAYER_CONFIRM_EXIT, LAYER_UPDATE_DIALOG, LAYER_FILTERS, LAYER_DELETE_FILE,
    LAYER_CONFIRM_INSTALL, LAYER_CHOOSE_DOWNLOAD, LAYER_SETTINGS, LAYER_TRAILER,
    LAYER_FULLSCREEN_SHOT,
};

/* drag_area(), main.c:471-477. */
const enum layer drag_area_layers[] = {
    LAYER_CONFIRM_EXIT, LAYER_FULLSCREEN_SHOT, LAYER_UPDATE_DIALOG, LAYER_FILTERS,
    LAYER_DELETE_FILE, LAYER_CONFIRM_INSTALL, LAYER_CHOOSE_DOWNLOAD, LAYER_SETTINGS,
};

/* draw(), main.c:642-673: the update progress, the trailer, the dimmed
 * screen, the full-screen shot, settings, else the screen. */
const enum layer draw_base_layers[] = {
    LAYER_UPDATING, LAYER_TRAILER, LAYER_DIMMED, LAYER_FULLSCREEN_SHOT, LAYER_SETTINGS,
};

/* draw() over settings, main.c:675-676. */
const enum layer draw_settings_layers[] = {
    LAYER_CONFIRM_INSTALL, LAYER_UPDATE_DIALOG,
};

/* draw() over a screen, main.c:708-717. */
const enum layer draw_panel_layers[] = {
    LAYER_CONFIRM_INSTALL, LAYER_CHOOSE_DOWNLOAD, LAYER_DELETE_FILE,
};
