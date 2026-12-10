#ifndef NXLOAD_UI_INPUT_DOWNLOADS_H
#define NXLOAD_UI_INPUT_DOWNLOADS_H

#include "app/app.h"

/* The downloads screen's buttons (queue, saved files, download choice, delete), split out of main.c's input(). */
void input_download_choice(u64 buttons);
void input_downloads_dialog(u64 buttons);
void input_downloads(u64 buttons);
/* Puts back what Y took off the queue (ZL on the queue side, or the panel). */
void downloads_undo(void);

#endif
