#ifndef NXLOAD_LANGUAGE_H
#define NXLOAD_LANGUAGE_H

#include <stdbool.h>

void set_english(bool enabled);
/* Numbers follow it (README §3.5): «4,2 ГБ» / «4.2 GB». */
bool language_english(void);
const char *tr(const char *text);
/* tr() for a stored transfer result, which may be English (see language.c). */
const char *tr_result(const char *text);

#endif
