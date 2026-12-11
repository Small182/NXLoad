#ifndef NXLOAD_UI_INPUT_LIBRARY_H
#define NXLOAD_UI_INPUT_LIBRARY_H

#include "app/app.h"

/* The library's buttons (grid, genres, search, filters), split out of main.c's input(). */
void input_filters(u64 buttons);
void input_library(u64 buttons);
void open_game(const CatalogEntry *entry);
/* What B does next on the catalog, for the footer and input_library(). */
enum back_step { BACK_SEARCH, BACK_GENRE, BACK_START, BACK_EXIT };
enum back_step library_back_step(void);

#endif
