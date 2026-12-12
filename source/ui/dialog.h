#ifndef NXLOAD_UI_DIALOG_H
#define NXLOAD_UI_DIALOG_H

#include "app/app.h"

/* One component for every dialog (design README §2.2): the screen dims to
 * 66 %, a 792-px panel sits in the middle with a title, a few lines of text,
 * an optional list and a row of equal buttons at the bottom; the screen's
 * footer hides under it.
 *
 *  ordinary  B Назад · A <action>        focus on the action (or the list)
 *  risky     «Ні» · <action>             focus on «Ні»; ←/→ move it, A presses
 *                                        the focused button
 *  microSD   B Ні · <action> · утримуй A  focus on «Ні»; on the action A must
 *                                        stay down DIALOG_HOLD_PASSES passes
 *                                        of the frame clock (0.5 s); released
 *                                        early it does nothing
 *
 * B is «Ні»/«Назад» everywhere. A hold counts only when A went down while
 * this dialog was open and the action had focus. */

enum dialog_kind { DIALOG_ORDINARY, DIALOG_RISKY, DIALOG_MICROSD };
enum dialog_result { DIALOG_NONE, DIALOG_BACK, DIALOG_ACTION, DIALOG_EXTRA };

#define DIALOG_LINES 4
#define DIALOG_HOLD_PASSES 32 /* 32 passes of 16 ms: the 0.5 s hold */

typedef struct {
    enum dialog_kind kind;
    const char *title;
    const char *lines[DIALOG_LINES]; /* body text; each one wraps; NULL ends */
    const char *rows[3];             /* an optional list (ordinary only) */
    const char *row_notes[3];        /* R5b: a grey second line per row, or NULL */
    unsigned row_alert;              /* bit i: row i's second line is red */
    size_t row_count;
    const char *status;              /* R5b: one line under the list, or NULL */
    bool status_alert, status_tick;  /* red; a drawn check mark before it */
    size_t *row;                     /* the list's cursor */
    const char *back;                /* "Назад", "Ні", "Ні, залишити" */
    const char *action;              /* "Вийти", "Видалити · утримуй A" */
    const char *extra;               /* ordinary only: an X button ("Деталі") */
    bool disabled;                   /* the action is greyed out and inert */
} Dialog;

/* Called once per pass of the main loop, before input(): which dialog is on
 * top (0 = none) and the buttons held now. A new dialog starts with its
 * default focus and no hold. */
/* Opened and closed by main.c; outside App so its size stays fixed. */
extern TTF_Font *dialog_title_font; /* 28: app.large (TOK-1 §5.2) */
extern TTF_Font *dialog_body_font;  /* 20: app.normal */

void dialog_track(int id, u64 held);
/* A hold is running: input() must run and draw() must redraw every pass. */
bool dialog_holding(void);
enum dialog_result dialog_input(const Dialog *dialog, u64 buttons);
void dialog_draw(const Dialog *dialog);
/* A filled rectangle with round corners (the dialog's and the panel's). */
void round_rect(int x, int y, int w, int h, int radius, SDL_Color color);

#endif
