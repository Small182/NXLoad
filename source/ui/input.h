#ifndef NXLOAD_UI_INPUT_H
#define NXLOAD_UI_INPUT_H

#include "app/app.h" /* the d-pad and stick directions below are shared by main.c and ui/input_*.c */

static const u64 up_buttons = HidNpadButton_Up | HidNpadButton_StickLUp;
static const u64 down_buttons = HidNpadButton_Down | HidNpadButton_StickLDown;
static const u64 left_buttons = HidNpadButton_Left | HidNpadButton_StickLLeft;
static const u64 right_buttons = HidNpadButton_Right | HidNpadButton_StickLRight;

#endif
