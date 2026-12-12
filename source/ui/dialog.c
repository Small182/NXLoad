#define _GNU_SOURCE
#include "dialog.h"

#include <stdio.h>
#include <string.h>

#include "language.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/input.h"
#include "ui/layout.h"

enum { FOCUS_BACK = 0, FOCUS_ACTION = 1, FOCUS_DEFAULT = -1 };

TTF_Font *dialog_title_font;
TTF_Font *dialog_body_font;

static int open_id;
static int focus = FOCUS_DEFAULT;
static bool armed;
static int hold;
static u64 held_now;

static void disarm(void) {
    armed = false;
    hold = 0;
}

void dialog_track(int id, u64 held) {
    held_now = held;
    if (id == open_id) return;
    open_id = id;
    focus = FOCUS_DEFAULT;
    disarm();
}

bool dialog_holding(void) {
    return open_id && armed;
}

static int focus_of(const Dialog *dialog) {
    if (dialog->kind == DIALOG_ORDINARY) return FOCUS_ACTION;
    return focus == FOCUS_DEFAULT ? FOCUS_BACK : focus;
}

enum dialog_result dialog_input(const Dialog *dialog, u64 buttons) {
    if (dialog->kind != DIALOG_ORDINARY && (buttons & (left_buttons | right_buttons))) {
        focus = (buttons & left_buttons) ? FOCUS_BACK : FOCUS_ACTION;
        disarm();
        return DIALOG_NONE;
    }
    if (dialog->row && dialog->row_count && (buttons & (up_buttons | down_buttons))) {
        *dialog->row = move(*dialog->row, dialog->row_count, buttons);
        return DIALOG_NONE;
    }
    if (buttons & HidNpadButton_B) {
        disarm();
        return DIALOG_BACK;
    }
    if (dialog->extra && (buttons & HidNpadButton_X)) return DIALOG_EXTRA;
    if (buttons & HidNpadButton_A) {
        if (focus_of(dialog) == FOCUS_BACK) return DIALOG_BACK;
        if (dialog->disabled) return DIALOG_NONE;
        if (dialog->kind != DIALOG_MICROSD) return DIALOG_ACTION;
        armed = true;
        hold = 0;
    }
    if (armed) {
        if (!(held_now & HidNpadButton_A) || focus_of(dialog) != FOCUS_ACTION) {
            disarm();
            return DIALOG_NONE;
        }
        if (++hold >= DIALOG_HOLD_PASSES) {
            disarm();
            return DIALOG_ACTION;
        }
    }
    return DIALOG_NONE;
}

/* A filled rectangle with round corners, one scan line at a time. */
void round_rect(int x, int y, int w, int h, int radius, SDL_Color color) {
    radius = SDL_min(radius, SDL_min(w, h) / 2);
    for (int i = 0; i < radius; ++i) {
        double dy = radius - i - 0.5;
        int inset = radius - (int)(SDL_sqrt((double)radius * radius - dy * dy) + 0.5);
        rect(x + inset, y + i, w - 2 * inset, 1, color);
        rect(x + inset, y + h - 1 - i, w - 2 * inset, 1, color);
    }
    rect(x, y + radius, w, h - 2 * radius, color);
}

#define PANEL_X 244
#define PANEL_W 792
#define PAD LAYOUT_INSET_DIALOG
#define TITLE_H 40
#define LINE_H 28
#define ROW_H 64
#define BUTTON_H 64
#define BUTTON_GAP 16
#define WRAPPED 8

/* Splits the translated text into lines that fit the panel. */
static size_t wrap(const char *source, char lines[][192], size_t room) {
    char words[512];
    snprintf(words, sizeof(words), "%s", tr(source));
    size_t count = 0;
    lines[0][0] = 0;
    for (char *word = strtok(words, " "); word && count < room; word = strtok(NULL, " ")) {
        char candidate[192];
        snprintf(candidate, sizeof(candidate), "%s%s%s", lines[count], lines[count][0] ? " " : "", word);
        int pixels = 0;
        TTF_SizeUTF8(dialog_body_font, candidate, &pixels, NULL);
        if (pixels > PANEL_W - 2 * PAD && lines[count][0]) {
            if (++count == room) break;
            snprintf(lines[count], sizeof(lines[count]), "%s", word);
        } else {
            snprintf(lines[count], sizeof(lines[count]), "%s", candidate);
        }
    }
    if (count < room && lines[count][0]) ++count;
    return count;
}

static void draw_button(const char *label, int x, int y, int w, bool focused,
                        bool disabled, double progress) {
    /* README §3.1: the focused button is raised with the ring; holding A fills
     * an accent bar under the label, never behind it (text on accent fails). */
    round_rect(x, y, w, BUTTON_H, CORNER, focused ? theme.surface2 : theme.surface);
    layout_box("button@j", x, y, w, BUTTON_H);
    if (focused) focus_ring(x, y, w, BUTTON_H, CORNER);
    if (progress > 0) {
        int fill = (int)((w - 24) * SDL_min(1.0, progress));
        rect(x + 12, y + BUTTON_H - 10, fill, 4, theme.accent);
    }
    SDL_Color ink = disabled ? dim(theme.text, focused ? theme.surface2 : theme.surface) : theme.text;
    if (strstr(label, "  "))
        draw_control_hints(app.normal, label, x + 12, y + (BUTTON_H - 30) / 2, w - 24, ink, HINTS_CENTER);
    else
        centered_text(app.normal, label, x + 12, y + (BUTTON_H - TTF_FontHeight(app.normal)) / 2,
                      w - 24, ink);
}

void dialog_draw(const Dialog *dialog) {
    scrim();

    char lines[WRAPPED][192];
    size_t line_count = 0;
    for (size_t i = 0; i < DIALOG_LINES && dialog->lines[i] && line_count < WRAPPED; ++i)
        line_count += wrap(dialog->lines[i], lines + line_count, WRAPPED - line_count);
    bool ordinary = dialog->kind == DIALOG_ORDINARY;
    int height = PAD + TITLE_H + (line_count ? 12 + (int)line_count * LINE_H : 0) +
                 (dialog->row_count ? 16 + (int)dialog->row_count * ROW_H : 0) +
                 (dialog->status ? 12 + LINE_H : 0) + 28 + BUTTON_H + PAD;
    /* GRID-1: the dialog stays in the content zone; a tall one gives up some
     * of the room above its buttons, then sits at the zone's top. */
    int over = SDL_max(0, height - (CONTENT_BOTTOM - CONTENT_TOP)), button_gap = SDL_max(12, 28 - over);
    height -= 28 - button_gap;
    int y = SDL_max(CONTENT_TOP, (720 - height) / 2);
    round_rect(PANEL_X, y, PANEL_W, height, CORNER, theme.surface);
    layout_box("dialog", PANEL_X, y, PANEL_W, height);
    ring(PANEL_X, y, PANEL_W, height, CORNER, 2, theme.line);
    int x = PANEL_X + PAD, width = PANEL_W - 2 * PAD;
    y += PAD;
    text(dialog_title_font, dialog->title, x, y, width, theme.text);
    y += TITLE_H;
    if (line_count) y += 12;
    for (size_t i = 0; i < line_count; ++i, y += LINE_H)
        text(dialog_body_font, lines[i], x, y, width, theme.text2);
    if (dialog->row_count) {
        y += 16;
        for (size_t i = 0; i < dialog->row_count; ++i, y += ROW_H) {
            bool on = dialog->row && *dialog->row == i;
            /* In an ordinary dialog A takes the row: the focus. Otherwise A
             * takes a button and the row is the selected value: a bar only. */
            if (on && ordinary) {
                round_rect(x, y + 4, width, ROW_H - 8, CORNER, theme.surface2);
                layout_box("row/dialog", x, y + 4, width, ROW_H - 8);
                focus_ring(x, y + 4, width, ROW_H - 8, CORNER);
            } else if (on) {
                rect(x, y + 14, 4, ROW_H - 28, theme.accent);
            }
            const char *note = dialog->row_notes[i];
            text(app.normal, dialog->rows[i], x + 20, note ? y + 6 : y + (ROW_H - TTF_FontHeight(app.normal)) / 2,
                 width - 40, on ? theme.text : theme.text2);
            if (note)
                text(app.small, note, x + 20, y + 36, width - 40,
                     (dialog->row_alert >> i) & 1 ? theme.error : theme.text2);
        }
    }
    if (dialog->status) {
        y += 12;
        int left = x;
        if (dialog->status_tick && !dialog->status_alert) {
            int cy = y + LINE_H / 2;
            SDL_SetRenderDrawColor(app.renderer, theme.done.r, theme.done.g, theme.done.b, theme.done.a);
            for (int d = -1; d <= 1; ++d) {
                SDL_RenderDrawLine(app.renderer, x + 2, cy + d, x + 6, cy + 4 + d);
                SDL_RenderDrawLine(app.renderer, x + 6, cy + 4 + d, x + 14, cy - 4 + d);
            }
            left += 24;
        }
        text(dialog_body_font, dialog->status, left, y, width - (left - x),
             dialog->status_alert ? theme.error : theme.text2);
        y += LINE_H;
    }
    y += button_gap;

    const char *labels[3];
    size_t count = 0;
    char back[96], action[160], extra[96];
    snprintf(back, sizeof(back), "B  %s", tr(dialog->back));
    snprintf(action, sizeof(action), ordinary ? "A  %s" : "%s", tr(dialog->action));
    labels[count++] = back;
    if (dialog->extra) {
        snprintf(extra, sizeof(extra), "X  %s", tr(dialog->extra));
        labels[count++] = extra;
    }
    labels[count++] = action;
    int button_w = (width - (int)(count - 1) * BUTTON_GAP) / (int)count;
    int current = focus_of(dialog);
    double progress = armed ? (double)hold / DIALOG_HOLD_PASSES : 0;
    for (size_t i = 0; i < count; ++i) {
        bool is_action = i == count - 1, is_back = i == 0;
        bool focused = (is_back && current == FOCUS_BACK) || (is_action && current == FOCUS_ACTION);
        if (ordinary) focused = is_action && !dialog->row_count;
        draw_button(labels[i], x + (int)i * (button_w + BUTTON_GAP), y, button_w, focused,
                    is_action && dialog->disabled, is_action ? progress : 0);
    }
}
