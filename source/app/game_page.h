#ifndef NXLOAD_APP_GAME_PAGE_H
#define NXLOAD_APP_GAME_PAGE_H

#include "app/app.h"

/* The game page data, split out of main.c: what each source has for the open
 * game (files and their sizes), the gallery and the trailers, i.e. the
 * requests, their worker threads and their completion on the UI thread.
 * update_description() is defined in main.c: it renders the description
 * text of the open game, and the gallery and the catalog requests call it
 * when they bring a description. */
bool use_romsns_page_media(void);
void request_game_files(void);
void pump_file_sizes(void);
void yield_unpack_for_game_requests(void);
void pump_gallery(void);
void pump_trailers(void);
void finish_catalog_jobs(void);
bool guess_romshq_page(Game *game, const char *title);
size_t file_rows(FileRow rows[CATALOG_SOURCE_COUNT * (CATALOG_FILE_COUNT + 2)]);
void update_description(void);

#endif
