#ifndef NXLOAD_UI_INPUT_H
#define NXLOAD_UI_INPUT_H

#include "app/app.h" /* the d-pad and stick directions below are shared by main.c, ui/navigation.c and ui/input_*.c */

static const u64 up_buttons = HidNpadButton_Up | HidNpadButton_StickLUp;
static const u64 down_buttons = HidNpadButton_Down | HidNpadButton_StickLDown;
static const u64 left_buttons = HidNpadButton_Left | HidNpadButton_StickLLeft;
static const u64 right_buttons = HidNpadButton_Right | HidNpadButton_StickLRight;

/* defined in ui/navigation.c; refresh_catalogs() in app/jobs.c */
int clamp_file_scroll(int offset, size_t count);
size_t move(size_t current, size_t count, u64 buttons);
/* R9-d: main.c says whether this frame's Up/Down is the hold repeat; a fresh
 * press wraps a list at its ends, a repeat stops there. */
void set_held_repeat(bool repeat);
bool held_repeat(void);
void refresh_catalogs(void);

#endif
