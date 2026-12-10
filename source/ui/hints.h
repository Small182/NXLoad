#ifndef NXLOAD_UI_HINTS_H
#define NXLOAD_UI_HINTS_H

#include "app/app.h"

/* Button hints ("A  Open    B  Back"): controller badges and their labels,
 * split out of main.c. */
void draw_control_hints(TTF_Font *font, const char *message,
                        int x, int y, int width, SDL_Color color,
                        int align);
/* align: false/HINTS_LEFT, true/HINTS_RIGHT, or HINTS_CENTER. */
enum { HINTS_LEFT = 0, HINTS_RIGHT = 1, HINTS_CENTER = 2 };
void draw_help_footer(const char *message);
/* One button badge, 30 high, whose right edge is `right`; returns its width
 * (0 for a name it does not know). */
/* The width draw_hint_glyph() would draw for this key (0: not a key). */
int hint_glyph_width(const char *key);
int draw_hint_glyph(const char *key, int right, int y, SDL_Color ink);
/* While a dialog is open the footer is not drawn. */
void hide_help_footer(bool hidden);

#endif
