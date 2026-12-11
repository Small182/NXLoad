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
/* Today's dialog for a homebrew port and a saved file; M2 «Додати в чергу»
 * for files of the game page; M9 «Бракує місця» while add_space_short(true). */
const Dialog *choose_download_dialog(void);
void add_space_short(bool open);
bool add_space_is_short(void);
/* M3 / M4 (Y on the queue, with data) or M7 (Y on «Збережені»). */
const Dialog *downloads_dialog(void);
/* "1.4 ГіБ", "350.0 МіБ". */

#endif
