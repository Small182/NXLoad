#define _GNU_SOURCE
#include "draw.h"

#include <stdio.h>
#include <string.h>

#include "language.h"

static struct {
    char label[512];
    SDL_Texture *texture;
    TTF_Font *font;
    SDL_Color color;
    int width, height, fit;
    uint64_t used;
} text_cache[TEXT_SLOTS];
static uint64_t text_use;
/* The colour tokens of design README §3.2, with the values and the new
 * tokens of TOK-1 §5.1 (Hub OLED Black) and §5.5 (light, mirrored), one table per theme. No colour is
 * written anywhere else: harness tools/gate/colour_check.py reads these two
 * tables, checks the contrast pairs and fails on a colour literal outside. */
#define HEX(rgb) {(Uint8)((rgb) >> 16), (Uint8)((rgb) >> 8), (Uint8)(rgb), 255}
#define HEXA(rgb, alpha) {(Uint8)((rgb) >> 16), (Uint8)((rgb) >> 8), (Uint8)(rgb), alpha}
const Theme theme_oled = {
    .background = HEX(0x000000),
    .surface = HEX(0x121212),
    .surface2 = HEX(0x323232),
    .line = HEX(0xFBFBFB),
    .separator = HEX(0x707070),
    .text = HEX(0xFBFBFB),
    .text2 = HEX(0xD1D1D1),
    .text3 = HEX(0xA0A0A0),
    .accent = HEX(0x00FFC8),
    .on_accent = HEX(0x000000),
    .error = HEX(0xFF7759),
    .done = HEX(0x6FD39A),
    .update = HEX(0xFFC857),
    .dlc = HEX(0xC9A2FF),
    .scrim = HEXA(0x000000, 180),
    .ring_a = HEX(0x1989C6),
    .ring_b = HEX(0x89F0F2),
    .track = HEX(0x464646),
    .download = HEX(0x2CCFDB),
};
static const Theme theme_light = {
    .background = HEX(0xFFFFFF),
    .surface = HEX(0xF2F2F2),
    .surface2 = HEX(0xCACACA),
    .line = HEX(0x060606),
    .separator = HEX(0x7B7B7B),
    .text = HEX(0x060606),
    .text2 = HEX(0x2D2D2D),
    .text3 = HEX(0x505050),
    .accent = HEX(0x00614C),
    .on_accent = HEX(0xFFFFFF),
    .error = HEX(0xA71E00),
    .done = HEX(0x1E613B),
    .update = HEX(0x744E00),
    .dlc = HEX(0x6600F2),
    .scrim = HEXA(0xFFFFFF, 180),
    .ring_a = HEX(0x1677AC),
    .ring_b = HEX(0x084A4B),
    .track = HEX(0xAEAEAE),
    .download = HEX(0x00707A),
};
Theme theme;

/* The focus ring waits for the end of the frame (present): one slot, so a
 * screen shows exactly one ring, a layer's ring replaces the screen's, and
 * a scrim drops the ring of whatever it covers (README §3.1). */
#define RING_REACH 2
#define RING_STROKE (2 * RING_REACH)
static struct {
    bool set, clipped;
    int x, y, w, h, radius;
    SDL_Rect clip;
} pending_ring;

void apply_theme(void) {
    /* light_theme false is OLED: the blue dark theme is gone (DEC-5 №5). */
    theme = app.settings.light_theme ? theme_light : theme_oled;
}

void rect(int x, int y, int w, int h, SDL_Color color) {
    if (w <= 0 || h <= 0) return;
    SDL_Rect box = { x, y, w, h };
    SDL_SetRenderDrawColor(app.renderer, color.r, color.g, color.b, color.a);
    SDL_RenderFillRect(app.renderer, &box);
}

static void aligned_text(TTF_Font *font, const char *str, int x, int y, int width,
                         SDL_Color color, int alignment) {
    str = tr(str);
    if (!str || !*str || width <= 0) return;
    size_t slot = 0;
    for (size_t i = 0; i < TEXT_SLOTS; ++i) {
        if (text_cache[i].font == font && text_cache[i].fit == width &&
            !memcmp(&text_cache[i].color, &color, sizeof(color)) && !strcmp(text_cache[i].label, str)) {
            slot = i;
            break;
        }
        if (text_cache[i].used < text_cache[slot].used) slot = i;
    }

    if (text_cache[slot].font != font || text_cache[slot].fit != width ||
        memcmp(&text_cache[slot].color, &color, sizeof(color)) || strcmp(text_cache[slot].label, str)) {
        char short_text[512];
        snprintf(short_text, sizeof(short_text), "%.*s", (int)sizeof(short_text) - 4, str);
        size_t length = strlen(short_text);
        int pixels = 0;
        if (TTF_SizeUTF8(font, short_text, &pixels, NULL) == 0 && pixels > width) {
            while (length > 0) {
                do { --length; } while (length && (short_text[length] & 0xc0) == 0x80);
                strcpy(short_text + length, "...");
                if (TTF_SizeUTF8(font, short_text, &pixels, NULL) == 0 && pixels <= width) break;
            }
        }
        SDL_Surface *surface = TTF_RenderUTF8_Blended(font, short_text, color);
        if (!surface) return;
        SDL_Texture *texture = SDL_CreateTextureFromSurface(app.renderer, surface);
        if (texture) {
            if (text_cache[slot].texture) SDL_DestroyTexture(text_cache[slot].texture);
            text_cache[slot].texture = texture;
            text_cache[slot].font = font;
            text_cache[slot].color = color;
            text_cache[slot].fit = width;
            text_cache[slot].width = surface->w;
            text_cache[slot].height = surface->h;
            snprintf(text_cache[slot].label, sizeof(text_cache[slot].label), "%s", str);
        }
        SDL_FreeSurface(surface);
        if (!texture) return;
    }

    text_cache[slot].used = ++text_use;
    int offset = alignment ? SDL_max(0, width - text_cache[slot].width) / alignment : 0;
    SDL_Rect box = {x + offset, y, text_cache[slot].width, text_cache[slot].height};
    SDL_RenderCopy(app.renderer, text_cache[slot].texture, NULL, &box);
}

void text(TTF_Font *font, const char *str, int x, int y, int width, SDL_Color color) {
    aligned_text(font, str, x, y, width, color, 0);
}

void centered_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color) {
    aligned_text(font, label, x, y, width, color, 2);
}

void right_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color) {
    aligned_text(font, label, x, y, width, color, 1);
}

void icon_circle(int x, int y, int radius, int thickness, SDL_Color color) {
    int inner = radius - thickness;
    SDL_SetRenderDrawColor(app.renderer, color.r, color.g, color.b, color.a);
    for (int dy = -radius; dy <= radius; ++dy) {
        int outer = radius;
        while (outer * outer + dy * dy > radius * radius) --outer;
        int hole = inner;
        while (hole >= 0 && hole * hole + dy * dy >= inner * inner) --hole;
        if (hole < 0) {
            SDL_RenderDrawLine(app.renderer, x - outer, y + dy, x + outer, y + dy);
        } else {
            SDL_RenderDrawLine(app.renderer, x - outer, y + dy, x - hole - 1, y + dy);
            SDL_RenderDrawLine(app.renderer, x + hole + 1, y + dy, x + outer, y + dy);
        }
    }
}

/* How far row i (0 at the edge) of a corner with this radius is inset; the
 * same curve as round_rect, so a ring sits exactly on a rounded fill. */
static int corner_inset(int radius, int i) {
    if (i >= radius) return 0;
    double dy = radius - i - 0.5;
    return radius - (int)(SDL_sqrt((double)radius * radius - dy * dy) + 0.5);
}

/* Focus rings drawn since the last focus_rings_take(): draw_focus_ring
 * counts each one it draws. */
static unsigned focus_rings;

unsigned focus_rings_take(void) {
    unsigned n = focus_rings;
    focus_rings = 0;
    return n;
}

#ifndef __SWITCH__
static LayoutBox layout_boxes[512];
static size_t layout_count;

/* Past the buffer the count still grows, so the check sees the loss. */
void layout_box(const char *kind, int x, int y, int w, int h) {
    if (layout_count < sizeof(layout_boxes) / sizeof(layout_boxes[0]))
        layout_boxes[layout_count] = (LayoutBox){kind, x, y, w, h};
    ++layout_count;
}

size_t layout_boxes_take(const LayoutBox **boxes) {
    size_t n = layout_count;
    *boxes = layout_boxes;
    layout_count = 0;
    return n;
}
#endif

void ring(int x, int y, int w, int h, int radius, int thickness, SDL_Color color) {
    if (w <= 0 || h <= 0) return;
    radius = SDL_min(radius, SDL_min(w, h) / 2);
    int inner_radius = SDL_max(0, radius - thickness);
    for (int row = 0; row < h; ++row) {
        int edge = SDL_min(row, h - 1 - row);
        int outer = corner_inset(radius, edge);
        if (edge < thickness) {
            rect(x + outer, y + row, w - 2 * outer, 1, color);
            continue;
        }
        int inner = corner_inset(inner_radius, edge - thickness);
        rect(x + outer, y + row, thickness + inner - outer, 1, color);
        rect(x + w - thickness - inner, y + row, thickness + inner - outer, 1, color);
    }
}

void focus_ring(int x, int y, int w, int h, int radius) {
    pending_ring.set = true;
    pending_ring.x = x;
    pending_ring.y = y;
    pending_ring.w = w;
    pending_ring.h = h;
    pending_ring.radius = radius;
    /* A list that clips its rows lets the ring stick out by its own reach. */
    pending_ring.clipped = SDL_RenderIsClipEnabled(app.renderer);
    if (pending_ring.clipped) {
        SDL_RenderGetClipRect(app.renderer, &pending_ring.clip);
        pending_ring.clip.x -= RING_REACH;
        pending_ring.clip.y -= RING_REACH;
        pending_ring.clip.w += 2 * RING_REACH;
        pending_ring.clip.h += 2 * RING_REACH;
    }
}

void focus_box(int x, int y, int w, int h) {
    rect(x, y, w, h, theme.surface2);
    focus_ring(x, y, w, h, 0);
}

void scrim(void) {
    pending_ring.set = false;
    SDL_BlendMode mode;
    SDL_GetRenderDrawBlendMode(app.renderer, &mode);
    SDL_SetRenderDrawBlendMode(app.renderer, SDL_BLENDMODE_BLEND);
    rect(0, 0, 1280, 720, theme.scrim);
    layout_box("dim", 0, 0, 1280, 720);
    SDL_SetRenderDrawBlendMode(app.renderer, mode);
}

/* Study §5.4 (Hub's highlight): the ring colour moves ring_a -> ring_b by
 * (sin(t / 350 * 2) + 1) / 2, t in milliseconds. The desktop build holds t at
 * 0 (the midpoint of the two colours), so shots and the gate stay the same
 * from run to run; the pulse itself only runs on Switch. */
static SDL_Color ring_color(void) {
#ifdef __SWITCH__
    double t = (double)SDL_GetTicks64();
#else
    double t = 0;
#endif
    double mix = (SDL_sin(t / 350.0 * 2.0) + 1.0) / 2.0;
    SDL_Color a = theme.ring_a, b = theme.ring_b;
    return (SDL_Color){(Uint8)(a.r + (b.r - a.r) * mix + 0.5), (Uint8)(a.g + (b.g - a.g) * mix + 0.5),
                       (Uint8)(a.b + (b.b - a.b) * mix + 0.5), 255};
}

void draw_focus_ring(void) {
    if (!pending_ring.set) return;
    /* A 4 px stroke centred on the element's edge: 2 px outside, 2 px inside,
     * following the element's corner radius (study §5.4). */
    int radius = pending_ring.radius ? pending_ring.radius + RING_REACH : 0;
    if (pending_ring.clipped) SDL_RenderSetClipRect(app.renderer, &pending_ring.clip);
    ring(pending_ring.x - RING_REACH, pending_ring.y - RING_REACH, pending_ring.w + 2 * RING_REACH,
         pending_ring.h + 2 * RING_REACH, radius, RING_STROKE, ring_color());
    if (pending_ring.clipped) SDL_RenderSetClipRect(app.renderer, NULL);
    ++focus_rings;
    layout_box("ring", pending_ring.x, pending_ring.y, pending_ring.w, pending_ring.h);
    pending_ring.set = false;
}

SDL_Color dim(SDL_Color ink, SDL_Color under) {
    return (SDL_Color){(Uint8)((ink.r + under.r) / 2), (Uint8)((ink.g + under.g) / 2),
                       (Uint8)((ink.b + under.b) / 2), 255};
}

void free_text_cache(void) {
    for (size_t i = 0; i < TEXT_SLOTS; ++i)
        if (text_cache[i].texture) SDL_DestroyTexture(text_cache[i].texture);
}
