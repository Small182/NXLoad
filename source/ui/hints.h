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
/* While a dialog is open the footer is not drawn. */
void hide_help_footer(bool hidden);

#endif
