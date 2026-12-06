#ifndef NXLOAD_UI_DRAW_H
#define NXLOAD_UI_DRAW_H

#include "app/app.h"

/* Theme colours (apply_theme sets them), drawing primitives and the cache
 * of rendered text, split out of main.c. */
extern SDL_Color background;
extern SDL_Color panel;
extern SDL_Color selected;
extern SDL_Color white;
extern SDL_Color gray;
extern SDL_Color blue;

void apply_theme(void);
void rect(int x, int y, int w, int h, SDL_Color color);
void aligned_text(TTF_Font *font, const char *str, int x, int y, int width,
                  SDL_Color color, int alignment);
void text(TTF_Font *font, const char *str, int x, int y, int width, SDL_Color color);
void centered_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color);
void right_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color);
void icon_circle(int x, int y, int radius, int thickness, SDL_Color color);
void free_text_cache(void);

#endif
