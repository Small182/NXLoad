#ifndef NXLOAD_APP_VIEW_H
#define NXLOAD_APP_VIEW_H

#include "app/app.h"

/* The library view over the catalog, split out of main.c: the games of an
 * entry and their titles, and rebuilding app.rows (genre or favourites, the
 * search query, the sort order) with the selection kept. */
const char *source_name(CatalogSource source);
const Game *entry_game(const CatalogEntry *entry);
const Game *game_at(size_t row);
const char *entry_title(const CatalogEntry *entry);
void rebuild_view(const char *keep);

#endif
