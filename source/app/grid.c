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

bool scroll_grid(int delta) {
    int offset = clamp_grid_scroll(app.grid_scroll + delta);
    if (offset == app.grid_scroll) return false;
    if (offset / GRID_STEP_Y != app.grid_scroll / GRID_STEP_Y) app.prefetch_at = 0;
    app.grid_scroll = offset;
    int first_row = (offset + GRID_STEP_Y / 2) / GRID_STEP_Y;
    int selected_row = (int)(app.game_index / GRID_COLUMNS);
    int row = SDL_clamp(selected_row, first_row, first_row + GRID_ROWS - 1);
    size_t index = (size_t)row * GRID_COLUMNS + app.game_index % GRID_COLUMNS;
    app.game_index = SDL_min(index, app.game_count - 1);
    app.genre_focus = false;
    app.top_focus = TOP_NONE;
    return true;
}
