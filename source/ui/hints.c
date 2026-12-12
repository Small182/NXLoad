#define _GNU_SOURCE
#include "hints.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "platform/log.h"
#include "ui/draw.h"
#include "ui/layout.h"
#include "ui/parts.h"

/* Controller legends share one visual vocabulary throughout NXLoad:
 * face buttons are round, shoulder/system buttons are boxed, D-pad inputs
 * have drawn arrows, and Minus is a deliberately thick standalone mark. */
static bool hint_key(const char *name) {
    static const char *const keys[] = {
        "A", "B", "X", "Y", "L", "R", "ZL", "ZR",
        "+", "-", "−", "←", "→", "↑", "↓",
        "L / R", "← / →", "↑ / ↓", "ZR + X", "L3"
    };
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i)
        if (!strcmp(keys[i], name)) return true;
    return false;
}

static int hint_single_width(const char *name, int height) {
    if (!strcmp(name, "−") || !strcmp(name, "-")) return height - 4;
    if (!strcmp(name, "ZL") || !strcmp(name, "ZR")) return height + 10;
    if (!strcmp(name, "L3")) return height + 4;
    if ((strlen(name) == 1 && strchr("ABXY", name[0])) ||
        !strcmp(name, "←") || !strcmp(name, "→") ||
        !strcmp(name, "↑") || !strcmp(name, "↓"))
        return height + 4;
    return height;
}

/* A combo («ZR + X»: hold the first, press the second): two badges with a
 * small plus between them, the one way the footer and the panel draw it. */
#define COMBO_GAP 14

static int hint_badge_width(const char *key, int height) {
    if (!strcmp(key, "ZR + X")) return hint_single_width("ZR", height) + COMBO_GAP + hint_single_width("X", height);
    if (!strcmp(key, "L / R") || !strcmp(key, "← / →") ||
        !strcmp(key, "↑ / ↓"))
        return hint_single_width(!strcmp(key, "L / R") ? "L" : "←", height) +
               hint_single_width(!strcmp(key, "L / R") ? "R" : "→", height) + 11;
    return hint_single_width(key, height);
}

/* Thick, anti-aliased arrow strokes, cached as SDL textures. */
static double hint_segment_dist2(double px, double py, double ax, double ay,
                                 double bx, double by) {
    double vx = bx - ax, vy = by - ay;
    double t = ((px - ax) * vx + (py - ay) * vy) / (vx * vx + vy * vy);
    if (t < 0.0) t = 0.0;
    if (t > 1.0) t = 1.0;
    double dx = px - (ax + t * vx), dy = py - (ay + t * vy);
    return dx * dx + dy * dy;
}

static void hint_arrow(int x, int y, int width, int height,
                       const char *name, SDL_Color ink) {
    typedef struct {
        SDL_Texture *texture;
        int width, height;
        char key[4];
        SDL_Color ink;
    } ArrowCache;
    static ArrowCache cache[8];
    static unsigned next_slot;

    SDL_Texture *texture = NULL;
    for (size_t i = 0; i < sizeof(cache) / sizeof(cache[0]); ++i) {
        if (cache[i].texture && cache[i].width == width &&
            cache[i].height == height && !strcmp(cache[i].key, name) &&
            !memcmp(&cache[i].ink, &ink, sizeof(ink))) {
            texture = cache[i].texture;
            break;
        }
    }
    if (!texture) {
        SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(
            0, width, height, 32, SDL_PIXELFORMAT_RGBA32);
        if (!surface) return;
        const int samples = 4;
        const double cx = width * 0.5, cy = height * 0.5;
        const double shaft = height * 0.23, head = height * 0.16;
        const double half_stroke2 = 1.0; // 2 px stroke, matching the A/B/X/Y glyph weight
        int dx = !strcmp(name, "→") ? 1 : !strcmp(name, "←") ? -1 : 0;
        int dy = !strcmp(name, "↓") ? 1 : !strcmp(name, "↑") ? -1 : 0;
        if (!dx && !dy) {
            SDL_FreeSurface(surface);
            return;
        }
        double tip_x = cx + shaft * dx, tip_y = cy + shaft * dy;
        double tail_x = cx - shaft * dx, tail_y = cy - shaft * dy;
        double base_x = tip_x - head * dx, base_y = tip_y - head * dy;
        for (int py = 0; py < height; ++py) {
            Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + py * surface->pitch);
            for (int px = 0; px < width; ++px) {
                int covered = 0;
                for (int sy = 0; sy < samples; ++sy) {
                    double yy = py + (sy + 0.5) / samples;
                    for (int sx = 0; sx < samples; ++sx) {
                        double xx = px + (sx + 0.5) / samples;
                        double d = hint_segment_dist2(xx, yy, tail_x, tail_y, tip_x, tip_y);
                        double d1 = hint_segment_dist2(xx, yy, tip_x, tip_y,
                                                       base_x - head * dy, base_y + head * dx);
                        double d2 = hint_segment_dist2(xx, yy, tip_x, tip_y,
                                                       base_x + head * dy, base_y - head * dx);
                        if (d1 < d) d = d1;
                        if (d2 < d) d = d2;
                        if (d <= half_stroke2) ++covered;
                    }
                }
                Uint8 alpha = (Uint8)(covered * 255 / (samples * samples));
                row[px] = SDL_MapRGBA(surface->format, ink.r, ink.g, ink.b, alpha);
            }
        }
        texture = SDL_CreateTextureFromSurface(app.renderer, surface);
        SDL_FreeSurface(surface);
        if (!texture) return;
        SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
        ArrowCache *entry = &cache[next_slot++ % (sizeof(cache) / sizeof(cache[0]))];
        if (entry->texture) SDL_DestroyTexture(entry->texture);
        *entry = (ArrowCache){.texture = texture, .width = width, .height = height, .ink = ink};
        snprintf(entry->key, sizeof(entry->key), "%s", name);
    }
    SDL_Rect dst = {x, y, width, height};
    SDL_RenderCopy(app.renderer, texture, NULL, &dst);
}

/* Small controller badges are rasterized once with 4x4 subpixel coverage.
 * This keeps circular borders smooth without drawing thousands of points
 * every frame or requiring renderer target textures. */
static SDL_Texture *hint_round_texture(int diameter, SDL_Color ink) {
    typedef struct {
        SDL_Texture *texture;
        int diameter;
        SDL_Color ink, fill;
    } BadgeTexture;
    static BadgeTexture cache[8];
    static unsigned replace_index;
    for (size_t i = 0; i < sizeof(cache) / sizeof(cache[0]); ++i) {
        if (cache[i].texture && cache[i].diameter == diameter &&
            !memcmp(&cache[i].ink, &ink, sizeof(ink)) &&
            !memcmp(&cache[i].fill, &theme.surface2, sizeof(theme.surface2)))
            return cache[i].texture;
    }

    SDL_Surface *surface = SDL_CreateRGBSurfaceWithFormat(0, diameter, diameter,
                                                         32, SDL_PIXELFORMAT_RGBA32);
    if (!surface) return NULL;
    const int samples = 4;
    const int outer = (diameter / 2 - 1) * samples;
    const int inner = outer - samples;
    const int outer2 = outer * outer, inner2 = inner * inner;
    const int center = diameter * samples / 2;
    for (int py = 0; py < diameter; ++py) {
        Uint32 *row = (Uint32 *)((Uint8 *)surface->pixels + py * surface->pitch);
        for (int px = 0; px < diameter; ++px) {
            int edge = 0, middle = 0;
            for (int sy = 0; sy < samples; ++sy) {
                const int dy = (py * samples + sy) - center;
                for (int sx = 0; sx < samples; ++sx) {
                    const int dx = (px * samples + sx) - center;
                    const int d2 = dx * dx + dy * dy;
                    if (d2 <= inner2) ++middle;
                    else if (d2 <= outer2) ++edge;
                }
            }
            const int covered = edge + middle;
            if (!covered) {
                row[px] = SDL_MapRGBA(surface->format, 0, 0, 0, 0);
                continue;
            }
            const Uint8 red = (Uint8)((edge * ink.r + middle * theme.surface2.r) / covered);
            const Uint8 green = (Uint8)((edge * ink.g + middle * theme.surface2.g) / covered);
            const Uint8 blue = (Uint8)((edge * ink.b + middle * theme.surface2.b) / covered);
            const Uint8 alpha = (Uint8)(covered * 255 / (samples * samples));
            row[px] = SDL_MapRGBA(surface->format, red, green, blue, alpha);
        }
    }
    SDL_Texture *texture = SDL_CreateTextureFromSurface(app.renderer, surface);
    SDL_FreeSurface(surface);
    if (!texture) return NULL;
    SDL_SetTextureBlendMode(texture, SDL_BLENDMODE_BLEND);
    BadgeTexture *entry = &cache[replace_index++ % (sizeof(cache) / sizeof(cache[0]))];
    if (entry->texture) SDL_DestroyTexture(entry->texture);
    *entry = (BadgeTexture){texture, diameter, ink, theme.surface2};
    return texture;
}

/* R9: wherever a key is drawn (footer, strips, top bar, tabs, toasts,
 * dialogs, the + panel), a key with a NintendoExt code point is the
 * console's own glyph (app.glyphs), centred in the same box as the drawn
 * one, so nothing moves with or without the font. The drawn style is the
 * fallback when the font is not loaded (the desktop build). */
static const char *system_glyph(const char *key) {
    static const struct { const char *key, *glyph; } map[] = {
        {"A", "\uE0E0"}, {"B", "\uE0E1"}, {"X", "\uE0E2"}, {"Y", "\uE0E3"},
        {"L", "\uE0E4"}, {"R", "\uE0E5"}, {"ZL", "\uE0E6"}, {"ZR", "\uE0E7"},
        {"↑", "\uE0EB"}, {"↓", "\uE0EC"}, {"←", "\uE0ED"}, {"→", "\uE0EE"},
        {"+", "\uE0EF"}, {"−", "\uE0F0"}, {"-", "\uE0F0"},
        {"L3", "\uE104"},
    };
    for (size_t i = 0; i < sizeof(map) / sizeof(map[0]); ++i)
        if (!strcmp(map[i].key, key)) return map[i].glyph;
    return NULL;
}

static void hint_single_badge(const char *key, int x, int y, int height,
                              SDL_Color ink) {
    int width = hint_single_width(key, height);
    const char *glyph = app.glyphs ? system_glyph(key) : NULL;
    if (glyph) {
        centered_text(app.glyphs, glyph, x - 8, y + (height - TTF_FontHeight(app.glyphs)) / 2,
                      width + 16, ink);
        return;
    }
    if (!strcmp(key, "-") || !strcmp(key, "−")) {
        // No frame around Minus; a bold line reads like a console button.
        rect(x + 2, y + height / 2 - 2, width - 4, 4, ink);
        return;
    }
    if (!strcmp(key, "+")) {
        // Plus stays bold, but like Minus it has no surrounding badge.
        rect(x + width / 2 - 6, y + height / 2 - 1, 13, 3, ink);
        rect(x + width / 2 - 1, y + height / 2 - 6, 3, 13, ink);
        return;
    }
    if (!strcmp(key, "L3")) {
        /* R9: the left stick pressed, like the console glyph: the stick
         * with an "L" on its cap, and a short down arrow above it (the
         * press). Same box as before, so nothing moves. */
        const int circle_y = y - (width - height) / 2, stick = width * 3 / 4;
        const int arrow = width - stick + 4;
        const int sx = x + (width - stick) / 2, sy = circle_y + width - stick;
        SDL_Texture *cap = hint_round_texture(stick, ink);
        if (cap) SDL_RenderCopy(app.renderer, cap, NULL, &(SDL_Rect){sx, sy, stick, stick});
        int min_y = 0, max_y = 0, letter_y = sy + (stick - TTF_FontHeight(app.small)) / 2;
        if (TTF_GlyphMetrics(app.small, 'L', NULL, NULL, &min_y, &max_y, NULL) == 0)
            letter_y = sy + stick / 2 + (min_y + max_y) / 2 - TTF_FontAscent(app.small);
        centered_text(app.small, "L", sx, letter_y, stick, ink);
        hint_arrow(x + (width - arrow) / 2, circle_y - 1, arrow, arrow, "↓", ink);
        return;
    }
    bool arrow = !strcmp(key, "←") || !strcmp(key, "→") ||
                 !strcmp(key, "↑") || !strcmp(key, "↓");
    bool round = (strlen(key) == 1 && strchr("ABXY", key[0]) != NULL) || arrow;
    if (round) {
        const int circle_y = y - (width - height) / 2;
        SDL_Texture *circle = hint_round_texture(width, ink);
        if (circle) {
            SDL_Rect dst = {x, circle_y, width, width};
            SDL_RenderCopy(app.renderer, circle, NULL, &dst);
        }
        if (arrow) {
            hint_arrow(x, circle_y, width, width, key, ink);
        } else {
            // SDL_ttf positions a glyph relative to the font ascent.
            // Use its actual ink bounds rather than the font's line height.
            int min_y = 0, max_y = 0;
            int glyph_y = y + (height - TTF_FontHeight(app.small)) / 2;
            if (TTF_GlyphMetrics(app.small, (Uint16)key[0], NULL, NULL,
                                 &min_y, &max_y, NULL) == 0) {
                glyph_y = y + height / 2 + (min_y + max_y) / 2 -
                          TTF_FontAscent(app.small);
            }
            centered_text(app.small, key, x, glyph_y, width, ink);
        }
        return;
    }
    rect(x, y, width, height, theme.surface2);
    SDL_Rect border = {x, y, width, height};
    SDL_SetRenderDrawColor(app.renderer, ink.r, ink.g, ink.b, ink.a);
    SDL_RenderDrawRect(app.renderer, &border);
    if (!strcmp(key, "←") || !strcmp(key, "→") ||
        !strcmp(key, "↑") || !strcmp(key, "↓")) {
        hint_arrow(x, y, width, height, key, ink);
    } else if (!strcmp(key, "+")) {
        rect(x + width / 2 - 6, y + height / 2 - 1, 13, 3, ink);
        rect(x + width / 2 - 1, y + height / 2 - 6, 3, 13, ink);
    } else {
        centered_text(app.small, key, x, y + (height - TTF_FontHeight(app.small)) / 2,
                      width, ink);
    }
}

static void hint_badge(const char *key, int x, int y, int height, SDL_Color ink) {
    if (!strcmp(key, "ZR + X")) {
        hint_single_badge("ZR", x, y, height, ink);
        int middle = x + hint_single_width("ZR", height) + COMBO_GAP / 2;
        rect(middle - 4, y + height / 2 - 1, 9, 2, ink);
        rect(middle - 1, y + height / 2 - 4, 2, 9, ink);
        hint_single_badge("X", x + hint_single_width("ZR", height) + COMBO_GAP, y, height, ink);
        return;
    }
    if (!strcmp(key, "L / R") || !strcmp(key, "← / →") ||
        !strcmp(key, "↑ / ↓")) {
        const char *left = !strcmp(key, "L / R") ? "L" :
                           !strcmp(key, "← / →") ? "←" : "↑";
        const char *right = key[0] == 'L' ? "R" :
                            !strcmp(key, "← / →") ? "→" : "↓";
        hint_single_badge(left, x, y, height, ink);
        int gap_x = x + hint_single_width(left, height);
        SDL_SetRenderDrawColor(app.renderer, ink.r, ink.g, ink.b, ink.a);
        SDL_RenderDrawLine(app.renderer, gap_x + 3, y + height - 5,
                          gap_x + 8, y + 5);
        hint_single_badge(right, gap_x + 11, y, height, ink);
    } else {
        hint_single_badge(key, x, y, height, ink);
    }
}

int hint_glyph_width(const char *key) {
    return hint_key(key) ? hint_badge_width(key, 30) : 0;
}

int draw_hint_glyph(const char *key, int right, int y, SDL_Color ink) {
    const int height = 30;
    if (!hint_key(key)) return 0;
    int width = hint_badge_width(key, height);
    hint_badge(key, right - width, y, height, ink);
    return width;
}

typedef struct {
    const char *key, *label;
    int pixels, badge;
} ControlLegend;

void draw_control_hints(TTF_Font *font, const char *message,
                               int x, int y, int width, SDL_Color color,
                               int align) {
    if (width <= 0 || !message || !*message) return;
    char translated[1024];
    snprintf(translated, sizeof(translated), "%s", tr(message));
    char *fields[28] = {0};
    size_t field_count = 0;
    char *p = translated;
    while (*p && field_count < sizeof(fields) / sizeof(fields[0])) {
        while (*p == ' ') ++p;
        if (!*p) break;
        fields[field_count++] = p;
        while (*p) {
            if (p[0] == ' ' && p[1] == ' ') {
                *p++ = '\0';
                while (*p == ' ') ++p;
                break;
            }
            ++p;
        }
    }
    if (!field_count || field_count % 2) {
        text(font, message, x, y, width, color);
        return;
    }
    const int height = font == app.normal ? 30 : 28;
    const int item_gap = font == app.normal ? 17 : 13;
    const int label_gap = 6;
    const size_t count = field_count / 2;
    ControlLegend items[14];
    int text_total = 0, fixed = (int)(count - 1) * item_gap;
    for (size_t i = 0; i < count; ++i) {
        items[i].key = fields[2 * i];
        items[i].label = fields[2 * i + 1];
        if (!hint_key(items[i].key)) {
            text(font, message, x, y, width, color);
            return;
        }
        items[i].badge = hint_badge_width(items[i].key, height);
        items[i].pixels = 0;
        TTF_SizeUTF8(font, items[i].label, &items[i].pixels, NULL);
        text_total += SDL_max(0, items[i].pixels);
        fixed += items[i].badge + label_gap;
    }
    double scale = (text_total && fixed + text_total > width) ?
                   (double)SDL_max(0, width - fixed) / text_total : 1.0;
    int used = fixed;
    for (size_t i = 0; i < count; ++i)
        used += (int)(items[i].pixels * scale);
    int cursor = x + (align == HINTS_RIGHT ? SDL_max(0, width - used) :
                      align == HINTS_CENTER ? SDL_max(0, width - used) / 2 : 0);
    for (size_t i = 0; i < count; ++i) {
        if (cursor + items[i].badge > x + width) break;
        hint_badge(items[i].key, cursor, y, height, color);
        cursor += items[i].badge + label_gap;
        int text_width = (int)(items[i].pixels * scale);
        text_width = SDL_min(text_width, SDL_max(0, x + width - cursor));
        if (text_width > 0)
            text(font, items[i].label, cursor,
                 y + SDL_max(0, (height - TTF_FontHeight(font)) / 2),
                 text_width, color);
        cursor += text_width + item_gap;
    }
}

static bool footer_hidden;

void hide_help_footer(bool hidden) {
    footer_hidden = hidden;
}

/* TOK-1 §5.3: Hub's footer row. Hints sit right-aligned against x 1220 in
 * Hub's order, from the right: A, B, X, Y, ZR + Y, R3, L3, R, L, ZR, ZL, +,
 * −, arrows (our «ZR + X» takes the ZR + Y place, «L / R» the R place). The
 * words are app.normal with their top at 675, the glyph is centred on them,
 * 8 px from glyph to words and 16 px between hints. When the row is too
 * wide the labels shrink (ellipsised) down to 0.6 of their width, as Hub
 * scales its row down to 0.6; only below that does the lowest-ranked hint
 * drop, and the drop is logged once per footer text. */
/* The footer text whose dropped hints were last logged. */
static char dropped_for[256];

static int footer_rank(const char *key) {
    static const char *const order[] = {
        "A", "B", "X", "Y", "ZR + X", "R3", "L3", "L / R", "R", "L", "ZR", "ZL", "+", "−", "-",
    };
    for (size_t i = 0; i < sizeof(order) / sizeof(order[0]); ++i)
        if (!strcmp(order[i], key)) return (int)i;
    return (int)(sizeof(order) / sizeof(order[0])); /* the arrows */
}

static void draw_footer_row(const char *message) {
    char translated[1024];
    snprintf(translated, sizeof(translated), "%s", tr(message));
    char *fields[28] = {0};
    size_t field_count = 0;
    char *p = translated;
    while (*p && field_count < sizeof(fields) / sizeof(fields[0])) {
        while (*p == ' ') ++p;
        if (!*p) break;
        fields[field_count++] = p;
        while (*p) {
            if (p[0] == ' ' && p[1] == ' ') {
                *p++ = '\0';
                while (*p == ' ') ++p;
                break;
            }
            ++p;
        }
    }
    TTF_Font *font = app.normal;
    const int height = FOOTER_GLYPH, top = FOOTER_TEXT_TOP, baseline = top + TTF_FontAscent(font);
    /* The glyph's centre on the middle of the words' capitals. */
    const int glyph_y = baseline - TTF_FontAscent(font) * 7 / 20 - height / 2;
    if (!field_count || field_count % 2) {
        right_text(font, message, LINE_LEFT, top, FOOTER_RIGHT - LINE_LEFT, theme.text2);
        return;
    }
    size_t count = field_count / 2, order[14];
    if (count > sizeof(order) / sizeof(order[0])) count = sizeof(order) / sizeof(order[0]);
    for (size_t i = 0; i < count; ++i) {
        if (!hint_key(fields[2 * i])) {
            right_text(font, message, LINE_LEFT, top, FOOTER_RIGHT - LINE_LEFT, theme.text2);
            return;
        }
        /* A stable insertion sort by Hub's rank. */
        size_t j = i;
        while (j && footer_rank(fields[2 * order[j - 1]]) > footer_rank(fields[2 * i])) {
            order[j] = order[j - 1];
            --j;
        }
        order[j] = i;
    }
    int words[14], badges[14];
    for (size_t n = 0; n < count; ++n) {
        words[n] = width_of(font, fields[2 * order[n] + 1]);
        badges[n] = hint_badge_width(fields[2 * order[n]], height);
    }
    /* Fit: shrink the labels, never below 0.6; drop from the low rank end. */
    const int avail = FOOTER_RIGHT - LINE_LEFT;
    double scale = 1.0;
    size_t shown = count;
    while (shown) {
        int fixed = (int)(shown - 1) * FOOTER_HINT_GAP, text_total = 0;
        for (size_t n = 0; n < shown; ++n) {
            fixed += badges[n] + FOOTER_GLYPH_GAP;
            text_total += words[n];
        }
        if (fixed + text_total <= avail) { scale = 1.0; break; }
        scale = text_total ? (double)(avail - fixed) / text_total : 0.0;
        if (scale >= 0.6) break;
        --shown;
    }
    if (shown < count && strcmp(dropped_for, message)) {
        snprintf(dropped_for, sizeof(dropped_for), "%s", message);
        log_info("footer: %zu of %zu hints do not fit, first dropped: %s", count - shown, count,
                 fields[2 * order[shown]]);
    }
    int right = FOOTER_RIGHT;
    for (size_t n = 0; n < shown; ++n) {
        const char *key = fields[2 * order[n]], *label = fields[2 * order[n] + 1];
        int w = scale < 1.0 ? (int)(words[n] * scale) : words[n];
        text(font, label, right - w, top, w + 2, theme.text2);
        right -= w + FOOTER_GLYPH_GAP + badges[n];
        hint_badge(key, right, glyph_y, height, theme.text2);
        right -= FOOTER_HINT_GAP;
    }
}

void draw_help_footer(const char *message) {
    if (footer_hidden) return;
    // Keep the footer clean: badges sit directly on the screen, no extra panel.
    rect(LINE_LEFT, FOOTER_LINE_Y, LINE_WIDTH, 1, theme.line);
    draw_footer_row(message);
}
