#ifndef NXLOAD_APP_QUEUE_FILE_H
#define NXLOAD_APP_QUEUE_FILE_H

#include "app/app.h"

/* The download queue on the card (NXLDQ004: header, then the requests by
 * value), split out of main.c. save_download_queue() writes the active
 * transfer and app.queue, or removes the file when there is nothing;
 * load_download_queue() reads it (or its backup) into app, paused. */
bool save_download_queue(void);
/* kind, format and version from a file name, only where the name is certain
 * (parse_file_name); else FILE_KIND_NONE, QUEUE_FORMAT_UNKNOWN, "". */
void queue_request_describe(DownloadRequest *request, const char *file_name);
/* The job's delete flag for an item: its own choice, or the settings switch. */
bool queue_delete_nsp(const DownloadRequest *request);
void load_download_queue(void);

#endif
