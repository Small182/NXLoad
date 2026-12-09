#ifndef NXLOAD_UI_INPUT_LIBRARY_H
#define NXLOAD_UI_INPUT_LIBRARY_H

#include "app/app.h"

/* The library's buttons (grid, genres, search, filters), split out of main.c's input(). */
void input_filters(u64 buttons);
void input_library(u64 buttons);

#endif
