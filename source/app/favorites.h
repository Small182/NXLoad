#ifndef NXLOAD_APP_FAVORITES_H
#define NXLOAD_APP_FAVORITES_H

#include "app/app.h"

/* Favourite games (favorites.txt, one cleaned title per line), split out of
 * main.c. They live in app.favorites; set_favorite() toggles one and saves
 * the file through .tmp and .prev. */
size_t favorite_index(const char *key);
void load_favorites(void);
void make_favorite_key(char key[CATALOG_TEXT], const char *title);
bool set_favorite(const char *title);

#endif
