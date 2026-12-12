#ifndef NXLOAD_UI_DRAW_H
#define NXLOAD_UI_DRAW_H

#include "app/app.h"

/* Colour tokens (design README §3.2), drawing primitives, the focus ring and
 * the cache of rendered text. */
typedef struct Theme {
    SDL_Color background; /* the screen */
    SDL_Color surface;    /* cards, panels, dialogs */
    SDL_Color surface2;   /* raised one level: the focused element, key badges */
    SDL_Color line;       /* frames: the header and footer lines, the dialog border, outlines */
    SDL_Color separator;  /* rules between rows and sections, quiet placeholders (TOK-1 §5.1) */
    SDL_Color text;       /* main text */
    SDL_Color text2;      /* secondary text */
    SDL_Color text3;      /* meta data, codes */
    SDL_Color accent;     /* focus ring, selected bar, progress, marked; text only on background or surface */
    SDL_Color on_accent;  /* the tick and text on accent */
    SDL_Color error;
    SDL_Color done;
    SDL_Color update;     /* Update label */
    SDL_Color dlc;        /* DLC label */
    SDL_Color scrim;      /* under a layer */
    SDL_Color ring_a;     /* the focus ring pulses from ring_a to ring_b (TOK-1 §5.4) */
    SDL_Color ring_b;
    SDL_Color track;      /* progress and scroll tracks */
    SDL_Color download;   /* a running download: the header pill, the «Зараз» bar (R9, hue ~185°) */
} Theme;

/* The current theme (apply_theme copies it from the settings) and the OLED
 * one for places that stay dark in both themes (trailer player, screen off). */
extern Theme theme;
extern const Theme theme_oled;

void apply_theme(void);
void rect(int x, int y, int w, int h, SDL_Color color);
void text(TTF_Font *font, const char *str, int x, int y, int width, SDL_Color color);
void centered_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color);
void right_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color);
void icon_circle(int x, int y, int radius, int thickness, SDL_Color color);
/* Focus (study §5.4): a 4 px ring centred on the element's edge (radius: the
 * element's corner radius, 0 for square) in a ring_a/ring_b pulse, drawn by
 * draw_focus_ring() at the end of the frame; a later call in the same
 * frame replaces it. focus_box also raises the element's fill to surface 2. */
void ring(int x, int y, int w, int h, int radius, int thickness, SDL_Color color);
void focus_ring(int x, int y, int w, int h, int radius);
void focus_box(int x, int y, int w, int h);
/* The dimming under a layer; it drops the ring of what it covers. */
void scrim(void);
/* Draws the pending focus ring over everything; frame.c calls it last. */
void draw_focus_ring(void);
/* How many focus rings were drawn since the last call (README §3.1: one
 * per frame); the desktop harness reads it at every present. */
unsigned focus_rings_take(void);
/* GRID-1 layout check: the desktop build records each container box drawn
 * in a frame (kind: card, row, panel, layer, button, tile, dialog, ring,
 * scrollbar, chip, toast, screen, dim); the harness takes them at every
 * present. The Switch build compiles the record out. */
#ifdef __SWITCH__
#define layout_box(kind, x, y, w, h) ((void)0)
#else
typedef struct LayoutBox {
    const char *kind;
    int x, y, w, h;
} LayoutBox;
void layout_box(const char *kind, int x, int y, int w, int h);
size_t layout_boxes_take(const LayoutBox **boxes);
#endif
/* Inactive text: half way from ink to the colour under it (README §3.1). */
SDL_Color dim(SDL_Color ink, SDL_Color under);
void free_text_cache(void);

#endif
