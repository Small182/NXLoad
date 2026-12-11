#include "layers.h"

#include "app/app.h"
#include "app/saved.h"
#include "app/selection.h"
#include "app/transfer_state.h"
#include "ui/panel.h"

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
               !app.confirm_install && !downloads_dialog_open() && !app.filters_open;
    case LAYER_TRAILER: return app.trailer_open;
    case LAYER_FULLSCREEN_SHOT: return app.fullscreen_shot;
    case LAYER_CHOOSE_DOWNLOAD: return app.choose_download;
    case LAYER_DELETE_FILE: return downloads_dialog_open() || saved_install_open();
    case LAYER_SETTINGS: return app.settings_open;
    case LAYER_FILTERS: return app.filters_open;
    case LAYER_PANEL: return panel_open();
    }
    return false;
}

enum layer top_layer(const enum layer *order, size_t count) {
    for (size_t i = 0; i < count; ++i)
        if (layer_open(order[i])) return order[i];
    return LAYER_SCREEN;
}

/* The orders as main.c had them at 1acbe78 (line numbers of that commit). */

/* input(), main.c:584-603, changed by R1-3: the dimmed screen comes before
 * the exit dialog, since «−» now darkens over a dialog and the waking press
 * goes nowhere; the «+» panel sits over the screen and settings. «+» and «−»
 * are handled in input() itself. */
const enum layer input_layers[] = {
    LAYER_UPDATING, LAYER_DIMMED, LAYER_CONFIRM_EXIT, LAYER_CONFIRM_INSTALL,
    LAYER_UPDATE_DIALOG, LAYER_TRAILER, LAYER_FULLSCREEN_SHOT, LAYER_CHOOSE_DOWNLOAD,
    LAYER_DELETE_FILE, LAYER_PANEL, LAYER_SETTINGS, LAYER_FILTERS,
};

/* draw(), main.c:642-673: the update progress, the dimmed screen (R1-3: it
 * covers everything, the trailer too), the trailer, the full-screen shot,
 * settings, else the screen. */
const enum layer draw_base_layers[] = {
    LAYER_UPDATING, LAYER_DIMMED, LAYER_TRAILER, LAYER_FULLSCREEN_SHOT, LAYER_SETTINGS,
};

/* draw() over settings, main.c:675-676. */
const enum layer draw_settings_layers[] = {
    LAYER_CONFIRM_INSTALL, LAYER_UPDATE_DIALOG,
};

/* draw() over a screen, main.c:708-717. */
const enum layer draw_panel_layers[] = {
    LAYER_CONFIRM_INSTALL, LAYER_CHOOSE_DOWNLOAD, LAYER_DELETE_FILE,
};
