#ifndef NXLOAD_UI_LAYERS_H
#define NXLOAD_UI_LAYERS_H

#include <stdbool.h>
#include <stddef.h>

/* Which modal layer is on top. Each layer has one predicate, layer_open();
 * each place in main.c that decides who gets a frame, a button or a touch
 * has its own order of layers below, and top_layer() picks the first open
 * one. The orders differ from site to site today (see layers.c); they are
 * kept as they were, side by side. */
enum layer {
    LAYER_SCREEN,          /* the library, game page or downloads: always open */
    LAYER_UPDATING,        /* update_in_progress() */
    LAYER_CONFIRM_EXIT,
    LAYER_DIMMED,
    LAYER_CONFIRM_INSTALL,
    LAYER_UPDATE_DIALOG,
    LAYER_TRAILER,
    LAYER_FULLSCREEN_SHOT,
    LAYER_CHOOSE_DOWNLOAD,
    LAYER_DELETE_FILE,
    LAYER_SETTINGS,
    LAYER_FILTERS,
};

bool layer_open(enum layer layer);
/* The first open layer of order[0..count), else LAYER_SCREEN. Calls
 * layer_open() in array order and stops at the first open layer. */
enum layer top_layer(const enum layer *order, size_t count);

#define LAYERS_OF(order) (sizeof(order) / sizeof((order)[0]))

/* One order per decision; the sizes are checked against the definitions. */
extern const enum layer input_layers[11];          /* input() */
extern const enum layer touch_tap_layers[9];       /* touch_tap() */
extern const enum layer touch_swipe_layers[9];     /* touch_swipe() */
extern const enum layer drag_area_layers[8];       /* drag_area() */
extern const enum layer draw_base_layers[5];       /* draw(): what is drawn beneath */
extern const enum layer draw_settings_layers[2];   /* draw(): the dialog over settings */
extern const enum layer draw_panel_layers[3];      /* draw(): the dialog over a screen */

#endif
