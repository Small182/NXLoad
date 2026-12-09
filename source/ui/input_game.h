#ifndef NXLOAD_UI_INPUT_GAME_H
#define NXLOAD_UI_INPUT_GAME_H

#include "app/app.h"

/* The game page's buttons (tabs, files, media, trailer, full-screen shot), split out of main.c's input(). */
void input_trailer(u64 buttons);
/* Stops the trailer and closes it, as leaving the page does; nothing if none is open. */
void close_trailer(void);
void input_fullscreen_shot(u64 buttons);
void input_game(u64 buttons);

#endif
