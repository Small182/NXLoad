#ifndef NXLOAD_UI_DIALOGS_H
#define NXLOAD_UI_DIALOGS_H

#include "app/app.h"

/* The dialogs, split out of main.c: the update offer and its details,
 * the update progress with its spinner, the exit confirmation and the
 * installer (DBI) dialog. */
void draw_update_dialog(void);
void draw_update_progress(void);
void draw_exit_confirmation(void);
void draw_installer_dialog(void);

#endif
