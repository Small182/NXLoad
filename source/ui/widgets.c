#define _GNU_SOURCE
#include "widgets.h"

#include "ui/dialog.h"
#include "ui/draw.h"

void row(size_t i, size_t cursor, int x, int y, int width, const char *label) {
    if (i == cursor) focus_box(x, y, width, 42);
    text(app.normal, label, x + 11, y + 8, width - 22, i == cursor ? theme.text : theme.text2);
}

size_t first_visible(size_t selected_index, size_t rows) {
    return selected_index < rows ? 0 : selected_index - rows + 1;
}

#define SCROLLBAR_W 4
#define SCROLLBAR_MIN 32

void draw_scrollbar(int x, int y, int room, int content, int offset) {
    if (room <= 0 || content <= room) return;
    offset = SDL_clamp(offset, 0, content - room);
    int thumb = SDL_max(SCROLLBAR_MIN, room * room / content);
    int at = y + (int)((long long)(room - thumb) * offset / (content - room));
    round_rect(x, y, SCROLLBAR_W, room, SCROLLBAR_W / 2, theme.track);
    layout_box("scrollbar", x, y, SCROLLBAR_W, room);
    round_rect(x, at, SCROLLBAR_W, thumb, SCROLLBAR_W / 2, theme.text3);
}

/* The star sits on cover art, so it keeps the OLED colours in both themes:
 * a gold star with a black shadow reads on any picture. */
void draw_favorite_star(int x, int y) {
    static const SDL_Point points[] = {
        {14, 14}, {14, 0}, {18, 9}, {28, 10}, {21, 17}, {23, 27},
        {14, 22}, {5, 27}, {7, 17}, {0, 10}, {10, 9},
    };
    static const int triangles[] = {
        0, 1, 2, 0, 2, 3, 0, 3, 4, 0, 4, 5, 0, 5, 6,
        0, 6, 7, 0, 7, 8, 0, 8, 9, 0, 9, 10, 0, 10, 1,
    };
    SDL_Vertex vertices[sizeof(points) / sizeof(*points)] = {0};
    for (size_t i = 0; i < sizeof(vertices) / sizeof(*vertices); ++i) {
        vertices[i].position = (SDL_FPoint){x + points[i].x + 1, y + points[i].y + 2};
        vertices[i].color = theme_oled.background;
    }
    SDL_RenderGeometry(app.renderer, NULL, vertices, sizeof(vertices) / sizeof(*vertices),
                       triangles, sizeof(triangles) / sizeof(*triangles));
    for (size_t i = 0; i < sizeof(vertices) / sizeof(*vertices); ++i) {
        vertices[i].position.x -= 1;
        vertices[i].position.y -= 2;
        vertices[i].color = theme_oled.update;
    }
    SDL_RenderGeometry(app.renderer, NULL, vertices, sizeof(vertices) / sizeof(*vertices),
                       triangles, sizeof(triangles) / sizeof(*triangles));
}
