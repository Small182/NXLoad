#ifndef NXLOAD_UI_SCREEN_LIBRARY_H
#define NXLOAD_UI_SCREEN_LIBRARY_H

#include "app/app.h"

/* The library screen, split out of main.c: the genre tabs, the cover grid
 * and the sort and genre filter panel. */
void draw_library(void);
void draw_filters(void);
/* defined in main.c; moves later in phase C */
size_t current_genre_tab(void);
/* defined in main.c; moves later in phase C */
int tab_left(size_t tab);

#endif
