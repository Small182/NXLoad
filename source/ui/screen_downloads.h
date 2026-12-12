#ifndef NXLOAD_UI_SCREEN_DOWNLOADS_H
#define NXLOAD_UI_SCREEN_DOWNLOADS_H

#include "app/app.h"

/* The downloads screen, split out of main.c: the active transfer and the queue. */
void draw_downloads(void);
/* What A does on «Черга» now: «Пауза», «Продовжити», «Повторити» or «Інше джерело»
 * (a failed transfer), or NULL. One word for the card, the footer and the panel. */
const char *downloads_a_word(void);
/* The transfer on «Зараз» stopped on an error (F1): A retries it. */
bool downloads_failed(void);
/* R5b: other sources that list the failed item's file (0: A retries). */
size_t downloads_other_sources(void);
/* DEF-31: the screen-off picture, a small drifting progress card on black. */
void draw_screen_off(void);

#endif
