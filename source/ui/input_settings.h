#ifndef NXLOAD_UI_INPUT_SETTINGS_H
#define NXLOAD_UI_INPUT_SETTINGS_H

#include "app/app.h"

/* The settings screen's buttons, split out of main.c's input(). */
void input_settings(u64 buttons);
void toggle_settings(void);
void change_setting(size_t row, bool activate);

#endif
