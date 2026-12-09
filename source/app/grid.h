#ifndef NXLOAD_APP_GRID_H
#define NXLOAD_APP_GRID_H

#include "app/app.h"

/* The library grid as state: its scroll offset and the games it shows;
 * split out of main.c. Drawing stays with the screen. */
int clamp_grid_scroll(int offset);
size_t grid_first(void);
size_t grid_end(void);

#endif
