#ifndef NXLOAD_UI_PARTS_H
#define NXLOAD_UI_PARTS_H

#include <time.h>

#include "app/app.h"

/* Small drawing parts shared by the downloads screen and the game page. */
int width_of(TTF_Font *font, const char *label);
/* part_b percent of b over a. */
SDL_Color mix(SDL_Color a, SDL_Color b, int part_b);
/* A label in a small rounded box («NSP»); returns its width. */
int pill(int x, int middle, const char *label, SDL_Color fill, SDL_Color ink);
/* README §3.1 marked: a filled accent square with a tick; else an outline. */
void mark_box(int x, int middle, bool marked);
/* The text with its middle cut out when it does not fit (cached). */
const char *cut_middle(TTF_Font *font, const char *label, int width);
const char *host_label(GameFileSource source);

/* Splits a paragraph (a language.c key, through tr()) into lines of WIDTH in
 * the dialog body font; returns the y below the last line. */
int draw_paragraph(const char *paragraph, int x, int y, int width, SDL_Color ink);
/* «сьогодні о 09:12», «учора о 09:12», else the date (with_time: and the
 * time); false when the clock cannot say. */
bool when_text(time_t when, bool with_time, char *out, size_t size);

#endif
