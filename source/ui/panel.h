#ifndef NXLOAD_UI_PANEL_H
#define NXLOAD_UI_PANEL_H

#include "app/app.h"

/* The «+» panel (design README §2.6): a column on the right with the screen's
 * actions, each with the glyph of its own button, and the section «NXLoad»
 * (screen off, exit). The state lives here, outside App. */
bool panel_open(void);
/* «+» on a screen: opens the panel; the focus starts on «Налаштування», or on
 * «Повернути прибране» while the undo toast shows. */
void panel_show(void);
void panel_close(void);
/* The layer LAYER_PANEL: ↑/↓ move, A does the focused item, B or «+» closes. */
void input_panel(u64 buttons);
void draw_panel(void);
/* A newer NXLoad is known and put aside: the header dot, the catalogue
 * banner and the panel item «Оновити NXLoad». */
bool update_known(void);

#endif
