#ifndef NXLOAD_APP_GRID_H
#define NXLOAD_APP_GRID_H

#include "app/app.h"

/* The library grid as state: its scroll offset, the games it shows and
 * scrolling with the selection kept in view; split out of main.c. Drawing
 * stays with the screen. */
int clamp_grid_scroll(int offset);
size_t grid_first(void);
size_t grid_end(void);
bool scroll_grid(int delta);

#endif
