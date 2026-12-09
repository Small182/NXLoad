#ifndef NXLOAD_UI_DIALOGS_H
#define NXLOAD_UI_DIALOGS_H

#include "app/app.h"
#include "ui/dialog.h"

/* The dialogs, split out of main.c: the update offer and its details,
 * the update progress with its spinner, the exit confirmation and the
 * installer (DBI) dialog. */
void draw_update_dialog(void);
void draw_update_progress(void);
void draw_exit_confirmation(void);
void draw_installer_dialog(void);
/* The dialogs as ui/dialog.c draws them; input and draw share them. */
const Dialog *update_offer_dialog(void);
const Dialog *exit_dialog(void);
const Dialog *installer_dialog(void);
const Dialog *choose_download_dialog(void);
/* M3 / M4 (Y on the queue, with data) or M7 (Y on «Збережені»). */
const Dialog *downloads_dialog(void);
/* "1.4 ГіБ", "350.0 МіБ". */
void size_text(char *out, size_t size, uint64_t bytes);

#endif
