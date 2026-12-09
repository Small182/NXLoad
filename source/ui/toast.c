#define _GNU_SOURCE
#include "toast.h"

#include <stdio.h>

#include "language.h"
#include "ui/draw.h"

static char message[256];
static bool with_undo;
static uint64_t until;

void toast_show(const char *text, bool undo, unsigned ms) {
    snprintf(message, sizeof(message), "%s", text);
    with_undo = undo;
    until = SDL_GetTicks64() + ms;
}

void toast_clear(void) {
    until = 0;
}

bool toast_visible(void) {
    return until && SDL_GetTicks64() < until;
}

void toast_draw(void) {
    if (!toast_visible()) return;
    char line[320];
    snprintf(line, sizeof(line), "%s%s", message, with_undo ? tr("  ·  ZL Повернути") : "");
    rect(724, 598, 520, 44, theme.surface2);
    rect(724, 598, 3, 44, theme.accent);
    text(app.small, line, 740, 609, 492, theme.text);
}
