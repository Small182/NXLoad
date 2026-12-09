#ifndef NXLOAD_UI_FRAME_H
#define NXLOAD_UI_FRAME_H

#include <switch.h>

void input(u64 buttons);
/* Once per pass, before input(): tells ui/dialog.c which dialog is on top and
 * which buttons are held (the 0.5 s hold of a dialog that changes microSD). */
void track_dialog(u64 held);
/* One frame of the main loop, split out of main.c (phase D): input() hands
 * the buttons pressed to the layer on top (ui/layers.c) or to the screen;
 * draw() makes the frame's state changes (prepare_frame) and then draws the
 * screen and the layers over it. wait_for_thread() (platform/thread.h) is
 * here too: while an update is staged at exit it keeps drawing the spinner. */
void draw(void);

#endif
