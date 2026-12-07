#ifndef NXLOAD_APP_COVERS_H
#define NXLOAD_APP_COVERS_H

#include "app/app.h"

/* Game covers, split out of main.c: the cover workers (download or the card
 * cache, decode, scale), the texture cache with its LRU, which cover to
 * fetch next for the visible grid, and finishing a worker on the UI thread. */
CachedCover *find_cover(const char *url);
SDL_Texture *cover_texture(const Game *game, const CatalogMetadata *metadata);
void finish_cover(CoverJob *job);
bool pump_covers(void);

#endif
