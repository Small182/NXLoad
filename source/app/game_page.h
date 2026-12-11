#ifndef NXLOAD_APP_GAME_PAGE_H
#define NXLOAD_APP_GAME_PAGE_H

#include "app/app.h"
#include "app/game_files.h"

/* The game page data, split out of main.c: what each source has for the open
 * game (files and their sizes), the gallery and the trailers, i.e. the
 * requests, their worker threads and their completion on the UI thread.
 * update_description() renders the description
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
/* R5: what the page knows per source (from app), and its cards and rows. */
void game_page_input(GameSourceInput input[CATALOG_SOURCE_COUNT]);
size_t game_page_rows(GameCard cards[CATALOG_SOURCE_COUNT], GameRow rows[GAME_ROW_CAPACITY]);
/* The rows of one card: how many, and the index of the first (-1: none). */
size_t game_card_rows(const GameRow rows[], size_t count, size_t card, int *first);
void update_description(void);

#endif
