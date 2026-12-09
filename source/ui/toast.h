#ifndef NXLOAD_UI_TOAST_H
#define NXLOAD_UI_TOAST_H

#include <stdbool.h>
#include <stddef.h>

/* A short message at the bottom right, above the footer (design §2.8):
 * «Прибрано: <name> · ZL Повернути» after Y on the queue. It goes after
 * `ms` or when toast_clear() is called (leaving «Завантаження»). The text is
 * already translated; outside App so its size stays fixed. */
void toast_show(const char *text, bool undo, unsigned ms);
void toast_clear(void);
bool toast_visible(void);
void toast_draw(void);

#endif
