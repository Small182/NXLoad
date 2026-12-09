#ifndef NXLOAD_UI_INPUT_DIALOGS_H
#define NXLOAD_UI_INPUT_DIALOGS_H

#include "app/app.h"

/* The dialogs' buttons (exit, dimmed screen, install, update), split out of main.c's input(). */
/* M1: B at the top of the catalog and the panel's «Вийти з NXLoad». */
void ask_exit(void);
void input_confirm_exit(u64 buttons);
void input_dimmed(u64 buttons);
void input_confirm_install(u64 buttons);
void input_update_dialog(u64 buttons);

#endif
