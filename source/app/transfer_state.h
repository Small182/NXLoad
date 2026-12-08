#ifndef NXLOAD_APP_TRANSFER_STATE_H
#define NXLOAD_APP_TRANSFER_STATE_H

#include "app/app.h"

/* What the active transfer is doing, read from app (UI thread), split out of
 * main.c: its stage (0 downloading, 1 unpacking, 2 installing), whether the
 * network download or an install is running, and whether a self-update is
 * in progress or waits to be installed. */
unsigned transfer_stage(void);
bool network_download_active(void);
bool cover_install_active(void);
bool update_in_progress(void);
bool update_waiting_for_install(void);

/* The transfer speed shown, sampled every half second (split out of main.c
 * in B7). */
void update_download_speed(void);

#endif
