#ifndef NXLOAD_APP_PIPELINE_H
#define NXLOAD_APP_PIPELINE_H

#include "app/app.h"

/* The active transfer on its worker thread, split out of main.c: download,
 * unpack, install, clean up, and the result text. start_active_transfer()
 * (app/queue.c) starts it. */
void download_worker(void *arg);

#endif
