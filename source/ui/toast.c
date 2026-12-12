#define _GNU_SOURCE
#include "toast.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/layout.h"

#define TOAST_CHARS 48
#define HEIGHT 48
#define GAP 8
#define BOTTOM CONTENT_BOTTOM
#define PAD 14
#define ICON 24
#define MIN_WIDTH 320
#define MAX_WIDTH 640

typedef struct {
    enum toast_kind kind;
    char text[200], key[8], action[64];
    uint64_t until;
    bool (*live)(void);  /* NULL, or whether the key does the action on the current screen */
} Toast;

/* Oldest first; slot count-1 is the newest. */
static Toast stack[TOAST_STACK];
static size_t count;

static void prune(void) {
    uint64_t now = SDL_GetTicks64();
    size_t kept = 0;
    for (size_t i = 0; i < count; ++i)
        if (now < stack[i].until) stack[kept++] = stack[i];
    count = kept;
}

/* At most TOAST_CHARS characters: 47 and «…» when the text is longer. */
static void cut(char *out, size_t size, const char *in) {
    size_t chars = 0, i = 0, end47 = 0;
    for (; in[i]; ++i) {
        if ((in[i] & 0xc0) == 0x80) continue;
        if (chars == TOAST_CHARS - 1) end47 = i;
        if (++chars > TOAST_CHARS) break;
    }
    if (chars <= TOAST_CHARS) snprintf(out, size, "%s", in);
    else snprintf(out, size, "%.*s…", (int)end47, in);
}

void toast_show(enum toast_kind kind, const char *text, const char *key, const char *action) {
    prune();
    char line[sizeof(stack[0].text)];
    cut(line, sizeof(line), text ? text : "");
    for (size_t i = 0; i < count; ++i)
        if (!strcmp(stack[i].text, line)) {  /* the same message again moves to the bottom, once */
            memmove(stack + i, stack + i + 1, sizeof(stack[0]) * (count - i - 1));
            --count;
            break;
        }
    if (count == TOAST_STACK) {
        memmove(stack, stack + 1, sizeof(stack[0]) * (TOAST_STACK - 1));
        --count;
    }
    Toast *t = &stack[count++];
    t->kind = kind;
    memcpy(t->text, line, sizeof(t->text));
    snprintf(t->key, sizeof(t->key), "%s", key ? key : "");
    snprintf(t->action, sizeof(t->action), "%s", action ? action : "");
    t->live = NULL;
    t->until = SDL_GetTicks64() + (t->action[0] ? 5000 : 3000);  /* §2.11: 5 s only with an action */
}

void toast_key_when(bool (*live)(void)) {
    if (count) stack[count - 1].live = live;
}

/* One key, one meaning per screen: the key and its verb show only where the
 * key does that action; elsewhere the toast keeps its text alone. */
static bool key_shown(const Toast *t) {
    return t->key[0] && (!t->live || t->live());
}

void toast_clear(void) {
    count = 0;
}

bool toast_visible(void) {
    prune();
    return count != 0;
}

bool toast_undo_visible(void) {
    prune();
    for (size_t i = 0; i < count; ++i)
        if (!strcmp(stack[i].key, "ZL") && stack[i].action[0]) return true;
    return false;
}

static int text_width(TTF_Font *font, const char *str) {
    int pixels = 0;
    if (str && *str) TTF_SizeUTF8(font, tr(str), &pixels, NULL);
    return pixels;
}

static int action_width(const Toast *t) {
    if (!key_shown(t)) return 0;
    return PAD + hint_glyph_width(t->key) + (t->action[0] ? 8 + text_width(app.small, t->action) : 0);
}

static int toast_width(const Toast *t) {
    int width = PAD + ICON + 12 + text_width(dialog_body_font, t->text) + action_width(t) + PAD + 4;
    return SDL_clamp(width, MIN_WIDTH, MAX_WIDTH);
}

int toast_left(int right) {
    prune();
    int left = right;
    for (size_t i = 0; i < count; ++i) left = SDL_min(left, right - toast_width(&stack[i]));
    return left;
}

static void tick(int cx, int cy, SDL_Color ink) {
    SDL_SetRenderDrawColor(app.renderer, ink.r, ink.g, ink.b, ink.a);
    for (int d = -1; d <= 1; ++d) {
        SDL_RenderDrawLine(app.renderer, cx - 6, cy + d, cx - 2, cy + 4 + d);
        SDL_RenderDrawLine(app.renderer, cx - 2, cy + 4 + d, cx + 6, cy - 4 + d);
    }
}

static void icon(enum toast_kind kind, int cx, int cy) {
    SDL_Color fill = kind == TOAST_SUCCESS ? theme.done : kind == TOAST_ERROR ? theme.error : theme.text2;
    icon_circle(cx, cy, ICON / 2, ICON / 2, fill);
    if (kind == TOAST_SUCCESS) {
        tick(cx, cy, theme.background);
    } else {
        const char *mark = kind == TOAST_ERROR ? "!" : "i";
        int h = TTF_FontHeight(app.small);
        centered_text(app.small, mark, cx - ICON / 2, cy - h / 2, ICON, theme.background);
    }
}

void toast_draw(int right) {
    prune();
    for (size_t i = 0; i < count; ++i) {
        const Toast *t = &stack[i];
        int width = toast_width(t);
        int y = BOTTOM - HEIGHT - (int)(count - 1 - i) * (HEIGHT + GAP), x = right - width;
        round_rect(x, y, width, HEIGHT, CORNER, theme.surface2);
        layout_box("toast@r", x, y, width, HEIGHT);
        icon(t->kind, x + PAD + ICON / 2, y + HEIGHT / 2);
        int after = right - PAD;
        if (key_shown(t)) {
            if (t->action[0]) {
                int w = text_width(app.small, t->action);
                text(app.small, t->action, after - w, y + (HEIGHT - TTF_FontHeight(app.small)) / 2, w + 2,
                     theme.text2);
                after -= w + 8;
            }
            after -= draw_hint_glyph(t->key, after, y + (HEIGHT - 30) / 2, theme.text2) + PAD;
        }
        int tx = x + PAD + ICON + 12;
        text(dialog_body_font, t->text, tx, y + (HEIGHT - TTF_FontHeight(dialog_body_font)) / 2, after - tx,
             theme.text);
    }
}
