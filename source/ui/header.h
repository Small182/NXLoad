#ifndef NXLOAD_UI_HEADER_H
#define NXLOAD_UI_HEADER_H

#include <stdbool.h>
#include <stdint.h>

/* The top bar, split out of main.c: battery and SD card status (read at most
 * every 5 s) and drawing the bar with search, downloads, settings and
 * battery. */
void update_header_status(uint64_t now, bool battery_service);
void draw_header(void);

#endif
