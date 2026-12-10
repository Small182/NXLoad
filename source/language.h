#ifndef NXLOAD_LANGUAGE_H
#define NXLOAD_LANGUAGE_H

#include <stdbool.h>

void set_english(bool enabled);
const char *tr(const char *text);
/* tr() for a stored transfer result, which may be English (see language.c). */
const char *tr_result(const char *text);

#endif
