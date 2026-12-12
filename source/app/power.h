#ifndef NXLOAD_APP_POWER_H
#define NXLOAD_APP_POWER_H

#include "app/app.h"

/* Power, split out of main.c: turning the screen off («−», DEF-31: a black
 * picture with a drifting card, the backlight stays on) and back on, keeping
 * the console awake while focused, and the applet hook that reacts to focus,
 * operation mode and exit requests. Not covered by the desktop harness (no
 * sleep, wake or HOME there). */
void darken_download_screen(void);
void wake_download_screen(void);
void keep_console_awake(bool enabled);
void app_lifecycle_hook(AppletHookType hook, void *unused);

#endif
