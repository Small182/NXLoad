#ifndef NXLOAD_UI_INPUT_GAME_H
#define NXLOAD_UI_INPUT_GAME_H

#include "app/app.h"

/* The game page's buttons (tabs, files, media, trailer, full-screen shot), split out of main.c's input(). */
void input_trailer(u64 buttons);
void input_fullscreen_shot(u64 buttons);
void input_game(u64 buttons);
void close_trailer(void);
void step_trailer(bool next);
void toggle_trailer(void);
void open_trailer(size_t index);
void step_screenshot(bool next);
void enter_game_files(void);
bool scroll_description(int delta);
void select_file_action(const GameFile *file);

#endif
