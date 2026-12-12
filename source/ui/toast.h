#ifndef NXLOAD_UI_TOAST_H
#define NXLOAD_UI_TOAST_H

#include <stdbool.h>
#include <stddef.h>
#include "ui/layout.h"

/* Short messages at the bottom right, above the footer (design §2.11): a
 * stack of at most TOAST_STACK, the newest at the bottom; a new one drops
 * the oldest. They never take focus. The kind is drawn as an icon too
 * (tick, «!», «i»), never by colour only. `key` is the action's button
 * glyph («ZL»), `action` its word («Повернути»); both may be NULL. A toast
 * lasts 3 s, or 5 s with an action. The text is already translated; at
 * most 48 characters are drawn, then «…». Outside App so its size stays
 * fixed. */
enum toast_kind { TOAST_SUCCESS, TOAST_ERROR, TOAST_INFO };
#define TOAST_STACK 3
/* The right edge of the stack, and beside the open panel «+». */
#define TOAST_RIGHT LAYOUT_RIGHT
/* GRID-1: the panel's left edge (896) less the gutter. */
#define TOAST_RIGHT_PANEL 872

void toast_show(enum toast_kind kind, const char *text, const char *key, const char *action);
/* The newest toast's key and verb show only while live() is true (the key
 * does that action on the current screen); its text stays either way. */
void toast_key_when(bool (*live)(void));
/* Drops every toast (leaving «Завантаження», ZL undo). */
void toast_clear(void);
bool toast_visible(void);
/* A «Прибрано … ZL Повернути» toast is up: the panel focuses its undo. */
bool toast_undo_visible(void);
/* The left edge of the stack drawn with this right edge, or `right` when
 * no toast is up (the Downloads notice stops before it). */
int toast_left(int right);
/* Draws the stack with its right edge at `right` (1244, or 872 beside the
 * open panel). */
void toast_draw(int right);

#endif
