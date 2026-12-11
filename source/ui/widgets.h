#ifndef NXLOAD_UI_WIDGETS_H
#define NXLOAD_UI_WIDGETS_H

#include "app/app.h"

/* Small list widgets, split out of main.c: one selectable row of a list and
 * the first row to show so that the selected one is visible. */
void row(size_t i, size_t cursor, int x, int y, int width, const char *label);
size_t first_visible(size_t selected_index, size_t rows);
void draw_favorite_star(int x, int y);
/* A thin vertical scrollbar at x, over the room y..y+room: drawn only when the
 * content is taller than the room, so it says «there is more below/above».
 * offset is how far the content is scrolled up (0 = at the top). */
void draw_scrollbar(int x, int y, int room, int content, int offset);

#endif
