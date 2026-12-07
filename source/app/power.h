#ifndef NXLOAD_APP_POWER_H
#define NXLOAD_APP_POWER_H

#include "app/app.h"

/* Power, split out of main.c: turning the screen off on the downloads screen
 * and back on (applet or lbl backlight control), keeping the console awake
 * while focused, and the applet hook that reacts to focus, operation mode
 * and exit requests. Not covered by the desktop harness (no sleep, wake,
 * backlight or HOME there). */
void darken_download_screen(void);
bool wake_download_screen(void);
void keep_console_awake(bool enabled);
void app_lifecycle_hook(AppletHookType hook, void *unused);

#endif
