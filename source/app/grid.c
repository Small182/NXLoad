#define _GNU_SOURCE
#include "grid.h"

int clamp_grid_scroll(int offset) {
    int rows = (int)((app.game_count + GRID_COLUMNS - 1) / GRID_COLUMNS);
    return SDL_clamp(offset, 0, SDL_max(0, rows - GRID_ROWS) * GRID_STEP_Y);
}

size_t grid_first(void) {
    return (size_t)(app.grid_scroll / GRID_STEP_Y) * GRID_COLUMNS;
}

size_t grid_end(void) {
    int bottom = app.grid_scroll + GRID_VIEW_BOTTOM - GRID_VIEW_TOP;
    size_t rows = (size_t)(bottom + GRID_STEP_Y - 1) / GRID_STEP_Y;
    return SDL_min(app.game_count, rows * GRID_COLUMNS);
}
