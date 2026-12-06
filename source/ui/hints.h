#ifndef NXLOAD_UI_HINTS_H
#define NXLOAD_UI_HINTS_H

#include "app/app.h"

/* Button hints ("A  Open    B  Back"): controller badges and their labels,
 * split out of main.c. */
void draw_control_hints(TTF_Font *font, const char *message,
                        int x, int y, int width, SDL_Color color,
                        bool right_aligned);
void draw_help_footer(const char *message);

#endif
