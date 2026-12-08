#ifndef NXLOAD_APP_UPDATE_FLOW_H
#define NXLOAD_APP_UPDATE_FLOW_H

#include "app/app.h"

/* The self-update flow, split out of main.c: the update check on its worker
 * thread and its result, the answer to the update dialog (the update joins
 * the queue, or a paused download is parked at the front while the update
 * transfer runs) and putting the parked download back afterwards. */
void restore_update_parked_download(void);
void finish_update_check(void);
void start_update_check(bool manual);
void respond_to_update(bool install);
void open_downloads(void); /* defined in main.c (screen navigation); moves in phase C */

#endif
