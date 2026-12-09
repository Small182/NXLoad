#ifndef NXLOAD_APP_COVERS_H
#define NXLOAD_APP_COVERS_H

#include "app/app.h"

/* Game covers, split out of main.c: the cover workers (download or the card
 * cache, decode, scale), the texture cache with its LRU, which cover to
 * fetch next for the visible grid, and finishing a worker on the UI thread. */
CachedCover *find_cover(const char *url);
SDL_Texture *cover_texture(const Game *game, const CatalogMetadata *metadata);
const CachedCover *cover_peek_url(const char *url);
SDL_Texture *cover_peek(const Game *game, const CatalogMetadata *metadata);
/* Whether the media tab or the full screen view shows a screenshot (else it
 * shows a status line); shared by touch_screenshot and draw_game_screenshots. */
static inline bool screenshot_shown(void) { return app.gallery.count != 0; }
void touch_library_covers(void);
void touch_game_cover(void);
void touch_screenshot(void);
void finish_cover(CoverJob *job);
bool pump_covers(void);

#endif
