#define _GNU_SOURCE
#include "parts.h"

#include <stdio.h>
#include <string.h>
#include <time.h>

#include "language.h"
#include "app/app.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "platform/wall_clock.h"

/* Small drawing parts shared by the downloads screen and the game page
 * (moved out of screen_downloads.c in R5, unchanged). */

int width_of(TTF_Font *font, const char *label) {
    int pixels = 0;
    if (label && *label) TTF_SizeUTF8(font, label, &pixels, NULL);
    return pixels;
}

/* part_b percent of b over a: the error card's tint over the surface. */
SDL_Color mix(SDL_Color a, SDL_Color b, int part_b) {
    return (SDL_Color){(Uint8)((a.r * (100 - part_b) + b.r * part_b) / 100),
                       (Uint8)((a.g * (100 - part_b) + b.g * part_b) / 100),
                       (Uint8)((a.b * (100 - part_b) + b.b * part_b) / 100), 255};
}

/* A label in a small rounded box («NSP»); returns its width. */
int pill(int x, int middle, const char *label, SDL_Color fill, SDL_Color ink) {
    if (!label || !*label) return 0;
    int width = width_of(app.small, label) + 20, height = 28;
    round_rect(x, middle - height / 2, width, height, 6, fill);
    text(app.small, label, x + 10, middle - TTF_FontHeight(app.small) / 2, width - 18, ink);
    return width;
}

/* README §3.1 marked: a filled accent square with an on-accent tick; else an outline. */
void mark_box(int x, int middle, bool marked) {
    const int size = 26, y = middle - size / 2;
    if (marked) {
        round_rect(x, y, size, size, 6, theme.accent);
        SDL_SetRenderDrawColor(app.renderer, theme.on_accent.r, theme.on_accent.g, theme.on_accent.b,
                               theme.on_accent.a);
        for (int t = 0; t < 3; ++t) {
            SDL_RenderDrawLine(app.renderer, x + 6, y + 12 + t, x + 11, y + 17 + t);
            SDL_RenderDrawLine(app.renderer, x + 11, y + 17 + t, x + 20, y + 7 + t);
        }
    } else {
        ring(x, y, size, size, 6, 2, theme.text2);
    }
}

/* The text with its middle cut out when it does not fit, so the start and
 * the end (the version, the extension) stay. Cached: rows are drawn every
 * frame and measuring is not free. */
const char *cut_middle(TTF_Font *font, const char *label, int width) {
    static struct {
        TTF_Font *font;
        int width;
        char label[256], out[256];
    } cache[16];
    static unsigned next;
    const size_t slots = sizeof(cache) / sizeof(cache[0]);
    for (size_t i = 0; i < slots; ++i)
        if (cache[i].font == font && cache[i].width == width && !strcmp(cache[i].label, label)) return cache[i].out;
    unsigned slot = next++ % slots;
    const char *source = cache[slot].label;
    char *out = cache[slot].out;
    cache[slot].font = font;
    cache[slot].width = width;
    /* Plain copies, not snprintf: label and out share the cache and gcc
     * (-Wrestrict, -Wformat-truncation) cannot see they never overlap. */
    size_t length = strlen(label);
    if (length >= sizeof(cache[slot].label)) length = sizeof(cache[slot].label) - 1;
    memcpy(cache[slot].label, label, length);
    cache[slot].label[length] = '\0';
    memcpy(out, source, length + 1);
    if (width_of(font, out) <= width) return out;
    /* The start of every character, so a cut never splits one. */
    size_t starts[257], count = 0;
    for (size_t i = 0; i < length; ++i)
        if ((source[i] & 0xc0) != 0x80) starts[count++] = i;
    starts[count] = length;
    /* Keep a head and a slightly longer tail, fewer characters each try. */
    for (size_t keep = count - 1; keep > 1; --keep) {
        size_t tail = keep / 2 + keep / 6, head = keep - tail;
        size_t front = starts[head], back = length - starts[count - tail];
        if (front + 3 + back >= sizeof(cache[slot].out)) continue;
        memcpy(out, source, front);
        memcpy(out + front, "...", 3);
        memcpy(out + front + 3, source + starts[count - tail], back);
        out[front + 3 + back] = '\0';
        if (width_of(font, out) <= width) return out;
    }
    memcpy(out, "...", 4);
    return out;
}

const char *host_label(GameFileSource source) {
    switch (source) {
    case FILE_DLARCHIVE: return "DLArchive";
    case FILE_ROMSHQ_SIGNED: return "ROMsHQ";
    case FILE_DATANODES: return "DataNodes";
    case FILE_1FICHIER: return "1fichier";
    }
    return "";
}

int draw_paragraph(const char *paragraph, int x, int y, int width, SDL_Color ink) {
    char words[512], line[256] = {0};
    snprintf(words, sizeof(words), "%s", tr(paragraph));
    const int step = 28;
    for (char *word = strtok(words, " "); word; word = strtok(NULL, " ")) {
        char candidate[256];
        snprintf(candidate, sizeof(candidate), "%s%s%s", line, line[0] ? " " : "", word);
        if (line[0] && width_of(dialog_body_font, candidate) > width) {
            text(dialog_body_font, line, x, y, width, ink);
            y += step;
            snprintf(line, sizeof(line), "%s", word);
        } else {
            snprintf(line, sizeof(line), "%s", candidate);
        }
    }
    if (line[0]) {
        text(dialog_body_font, line, x, y, width, ink);
        y += step;
    }
    return y;
}

/* «сьогодні о 09:12», «учора о 09:12» or «05.12.2026» (with_time: «05.12.2026
 * · 09:12»); false if unknown. Moved from screen_settings.c for HIST-1. */
bool when_text(time_t when, bool with_time, char *out, size_t size) {
    WallTime at, today, yesterday;
    time_t now = time(NULL);
    if (!wall_clock(when, &at)) return false;
    if (wall_clock(now, &today) && wall_same_day(&at, &today))
        snprintf(out, size, tr("сьогодні о %02d:%02d"), at.hour, at.minute);
    else if (wall_clock(now - 24 * 60 * 60, &yesterday) && wall_same_day(&at, &yesterday))
        snprintf(out, size, tr("учора о %02d:%02d"), at.hour, at.minute);
    else if (with_time)
        snprintf(out, size, "%02d.%02d.%04d · %02d:%02d", at.day, at.month, at.year, at.hour, at.minute);
    else
        snprintf(out, size, "%02d.%02d.%04d", at.day, at.month, at.year);
    return true;
}
