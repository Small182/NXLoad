#ifndef NXLOAD_PLATFORM_KEYBOARD_H
#define NXLOAD_PLATFORM_KEYBOARD_H

#include <stdbool.h>
#include <stddef.h>

/* The system on-screen keyboard (swkbd), split out of main.c. Opens with the
 * current text of out; on OK writes the entry without leading or trailing
 * blanks and returns true. title, guide and button go through tr(). */
bool keyboard(char *out, size_t capacity, const char *title, const char *guide, const char *button);

#endif
