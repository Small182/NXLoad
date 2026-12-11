#ifndef NXLOAD_APP_QUEUE_H
#define NXLOAD_APP_QUEUE_H

#include "app/app.h"

/* The download queue, split out of main.c: adding a request (refused when
 * the same file is active or waiting, or the queue is full), the choice
 * dialog for a request, removing a waiting item, and starting the active
 * transfer on its worker thread, then the next waiting one. */
void continue_queue(void);
/* The same download: what enqueue_transfer() refuses twice. */
bool same_transfer(const DownloadRequest *a, const DownloadRequest *b);
void remove_queued(size_t index);
void start_active_transfer(void);
const char *enqueue_transfer(const DownloadRequest *request);
/* R5b: the same, but the screen stays (adds from the game page). */
const char *enqueue_transfer_here(const DownloadRequest *request);
/* 0: not in the queue; 1: waiting; 2: the active transfer (running or paused). */
int transfer_queued(const DownloadRequest *request);
void choose_transfer(const DownloadRequest *request);

/* When the transfer's worker ends (split out of main.c in B7): its result (a
 * staged update, a parked download put back, the installer offer), then the
 * queue saved. */
void finish_download(void);

/* D17: once a downloaded file moves on to unpack or install, the active
 * request becomes the local one Saved would make (same port owner) and the
 * queue is saved, so a restart resumes that step from the file with no
 * network. Main thread only; idempotent. */
void keep_local_stage(void);

#endif
