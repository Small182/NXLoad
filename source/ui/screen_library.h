#ifndef NXLOAD_UI_SCREEN_LIBRARY_H
#define NXLOAD_UI_SCREEN_LIBRARY_H

#include "app/app.h"

/* The library screen, split out of main.c: the genre tabs, the cover grid
 * and the sort and genre filter panel. */
void draw_library(void);
void draw_filters(void);
/* R7: the catalogue banner the header shows in place of the counter
 * (updating, offline, a host failed, an update known); false: none. */
bool library_banner(char *out, size_t size, SDL_Color *ink);
/* defined in ui/navigation.c */
size_t current_genre_tab(void);
/* defined in ui/navigation.c */
int tab_left(size_t tab);

#endif
