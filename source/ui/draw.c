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
SDL_Color background = {15, 19, 31, 255};
SDL_Color panel = {24, 31, 48, 255};
SDL_Color selected = {35, 63, 104, 255};
SDL_Color white = {241, 244, 250, 255};
SDL_Color gray = {166, 181, 210, 255};
SDL_Color blue = {125, 182, 255, 255};

void apply_theme(void) {
    bool light = app.settings.light_theme;
    background = light ? (SDL_Color){238, 243, 249, 255} : (SDL_Color){15, 19, 31, 255};
    panel = light ? (SDL_Color){255, 255, 255, 255} : (SDL_Color){24, 31, 48, 255};
    selected = light ? (SDL_Color){207, 226, 248, 255} : (SDL_Color){35, 63, 104, 255};
    white = light ? (SDL_Color){20, 34, 54, 255} : (SDL_Color){241, 244, 250, 255};
    gray = light ? (SDL_Color){68, 87, 113, 255} : (SDL_Color){166, 181, 210, 255};
    blue = light ? (SDL_Color){0, 82, 170, 255} : (SDL_Color){125, 182, 255, 255};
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

void free_text_cache(void) {
    for (size_t i = 0; i < TEXT_SLOTS; ++i)
        if (text_cache[i].texture) SDL_DestroyTexture(text_cache[i].texture);
}
