#ifndef NXLOAD_APP_SELECTION_H
#define NXLOAD_APP_SELECTION_H

#include "app/app.h"

/* Marks on the queue and on «Збережені», the set Y acts on, and the queue's
 * undo list (R1-2, design README §2.7-2.8). The state lives here, outside
 * App, so App keeps its size. A queue mark names a row by what it downloads
 * (the same test enqueue_transfer uses against duplicates) and a saved mark
 * by file name, so marks follow their rows when the queue moves on.
 *
 * A row "with data" is one whose partial file is on microSD: the files
 * fichier_discard_partial() removes. Only a dialog that changes microSD
 * (M3, M4, M7) deletes anything here. */

/* Called once per pass with the buttons held: leaving «Завантаження» drops
 * the undo list (returns true then); arriving puts the focus on «Зараз». */
bool selection_tick(u64 held);
/* ZR is held: X marks or clears every row. */
bool zr_held(void);

/* «Зараз»: the active transfer Y can cancel (not the NXLoad update). */
bool now_present(void);
/* R4: open on the tab last used in this run (first time: «Черга» if it has
 * anything); L/R and the jump on a new transfer set it. */
void choose_downloads_tab(void);
void set_downloads_tab(DownloadsTab tab);
/* The queue column's focus is on the «Зараз» card, not on a row. */
bool now_focused(void);
void set_now_focus(bool focused);
void queue_row_inserted(size_t index);

bool queue_row_marked(size_t index);
bool saved_file_marked(size_t index);
void toggle_mark(bool queue_side, size_t index);
/* ZR+X: every row marked → clear them, else mark every row. */
void mark_all(bool queue_side);
/* Every row of that list is marked (the panel's «Зняти позначки»). */
bool all_marked(bool queue_side);
/* The panel's «Обернути позначки»: marked rows clear, the others mark. */
void invert_marks(bool queue_side);
size_t queue_mark_count(void);
size_t saved_mark_count(uint64_t *bytes);

/* Bytes of partial data on microSD for a transfer, 0 when it has none. */
uint64_t row_data_bytes(const DownloadRequest *row);
/* row_data_bytes() as the queue rows show it: read once, then kept (see
 * selection.c); forget_shown_bytes() reads them again on the next draw. */
uint64_t shown_row_bytes(const DownloadRequest *row);
void forget_shown_bytes(void);
/* What Y on the queue side would do now, for the footer: rows in the set and
 * whether any has data. */
size_t queue_set_preview(bool *with_data);
/* RETRY-1: Y would act on «Зараз» (no marks; «Зараз» focused or alone). */
bool queue_y_hits_now(void);

/* Y on the queue side. Without data the set leaves the queue at once and
 * Y returns false with the toast text in `toast`; with data it opens M3 or
 * M4 (cancel_dialog_open()) and returns true. A local unpack or install on
 * «Зараз» is cancelled as before: it deletes nothing of the person's. */
bool queue_y(char *toast, size_t size);
bool cancel_dialog_open(void);
/* M3, M4 or M7 is open: the layer LAYER_DELETE_FILE. */
bool downloads_dialog_open(void);
void cancel_dialog_close(void);
/* Confirmed: exactly the set leaves the queue and exactly its partial files
 * are deleted. */
void cancel_dialog_confirm(void);
/* For the dialog's text. */
size_t cancel_set_count(void);
size_t cancel_data_count(uint64_t *bytes);
const char *cancel_first_name(void);
/* «Зараз» is in the set: the bytes it has and its total (0 when unknown). */
bool cancel_has_now(uint64_t *have, uint64_t *total);

/* ZL on the queue: put back the newest removed set, each row in its place.
 * Returns the rows put back. */
size_t undo_count(void);
size_t undo_restore(void);
void undo_drop(void);
/* finish_download(): a «Зараз» removed by Y before it had data stops as a
 * pause, so a part file made in that instant is kept, then leaves the card. */
bool take_drop_on_stop(void);

/* Y on «Збережені»: the marked files, else the focused one. Returns false
 * (and the toast text) when every file of the set is in use. */
bool saved_y(char *toast, size_t size);
bool delete_dialog_open(void);
/* HIST-1: «Очистити історію» from the + panel (hold A); confirm is false
 * when the cleared history could not be saved. */
void clear_history_ask(void);
bool clear_history_open(void);
void clear_history_close(void);
bool clear_history_confirm(void);
void delete_dialog_close(void);
/* Confirmed: unlinks exactly the files of the set in NXLOAD_DOWNLOAD_DIR,
 * skipping one in use, and drops their unpack/install rows from the queue. */
void delete_dialog_confirm(void);
size_t delete_set_count(uint64_t *bytes);
const char *delete_set_name(size_t index);
size_t delete_busy_count(void);
size_t delete_queue_rows(void);
/* Free and total bytes on microSD; false when unknown. */
bool sd_space(uint64_t *available, uint64_t *capacity);

#endif
