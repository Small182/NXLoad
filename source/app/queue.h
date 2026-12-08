#ifndef NXLOAD_APP_QUEUE_H
#define NXLOAD_APP_QUEUE_H

#include "app/app.h"

/* The download queue, split out of main.c: adding a request (refused when
 * the same file is active or waiting, or the queue is full), the choice
 * dialog for a request, removing a waiting item, and starting the active
 * transfer on its worker thread, then the next waiting one.
 * download_worker() is defined in main.c until B3: it runs the active
 * transfer (download, unpack, install) on the worker thread. */
void continue_queue(void);
void remove_queued(size_t index);
void start_active_transfer(void);
const char *enqueue_transfer(const DownloadRequest *request);
void choose_transfer(const DownloadRequest *request);
void download_worker(void *arg);

#endif
