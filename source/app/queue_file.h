#ifndef NXLOAD_APP_QUEUE_FILE_H
#define NXLOAD_APP_QUEUE_FILE_H

#include "app/app.h"

/* The download queue on the card (NXLDQ002: header, then the requests by
 * value), split out of main.c. save_download_queue() writes the active
 * transfer and app.queue, or removes the file when there is nothing;
 * load_download_queue() reads it (or its backup) into app, paused. */
bool save_download_queue(void);
void load_download_queue(void);

#endif
