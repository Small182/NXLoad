#ifndef NXLOAD_UI_INPUT_SETTINGS_H
#define NXLOAD_UI_INPUT_SETTINGS_H

#include "app/app.h"

/* The settings screen's buttons, split out of main.c's input(). */
void input_settings(u64 buttons);
void toggle_settings(void);
/* R6 tabs: the rows of a tab (count returned) and the focused row. */
size_t settings_tab_rows(size_t tab, const SettingRow **rows);
SettingRow settings_focused_row(void);
/* An on/off row (←/→ or A flips it), not a button. */
bool settings_row_is_switch(SettingRow row);

#endif
