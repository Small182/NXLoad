#ifndef NXLOAD_APP_JOBS_H
#define NXLOAD_APP_JOBS_H

#include <stdint.h>

/* The catalog and index jobs of the main loop, split out of main.c (phase
 * D): open_catalogs() reads the cached catalogs at start and schedules the
 * index refresh; pump_index() publishes the pages of the running index job
 * and starts the next one; finish_jobs() completes the workers that ended
 * (update check, catalog requests, download) and moves the queue on;
 * pump_daily_checks() schedules the daily catalog check once a minute.
 * refresh_catalogs() queues every source for an index refresh (the settings
 * call it, through ui/input.h). */
void refresh_catalogs(void);
void open_catalogs(void);
void pump_index(void);
void finish_jobs(void);
void pump_daily_checks(uint64_t ticks);

#endif
