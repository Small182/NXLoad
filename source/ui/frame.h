#ifndef NXLOAD_UI_FRAME_H
#define NXLOAD_UI_FRAME_H

#include <switch.h>

void input(u64 buttons);
/* One frame of the main loop, split out of main.c (phase D): input() hands
 * the buttons pressed to the layer on top (ui/layers.c) or to the screen;
 * draw() makes the frame's state changes (prepare_frame) and then draws the
 * screen and the layers over it. wait_for_thread() (platform/thread.h) is
 * here too: while an update is staged at exit it keeps drawing the spinner. */
void draw(void);

#endif
