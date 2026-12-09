#ifndef NXLOAD_UI_WIDGETS_H
#define NXLOAD_UI_WIDGETS_H

#include "app/app.h"

/* Small list widgets, split out of main.c: one selectable row of a list and
 * the first row to show so that the selected one is visible. */
void row(size_t i, size_t cursor, int x, int y, int width, const char *label);
size_t first_visible(size_t selected_index, size_t rows);
void draw_favorite_star(int x, int y);

#endif
