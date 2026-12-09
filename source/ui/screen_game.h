#ifndef NXLOAD_UI_SCREEN_GAME_H
#define NXLOAD_UI_SCREEN_GAME_H

#include "app/app.h"

/* The game page, split out of main.c: the cover, the overview, the
 * screenshots, the file list of every source and the trailer. */
void draw_game_screenshots(void);
void draw_game(void);
void draw_trailer(void);

#endif
