#ifndef NXLOAD_APP_UNITS_H
#define NXLOAD_APP_UNITS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* One unit rule for sizes, speeds and shares (design README §3.5): decimal
 * units (1 ГБ = 10^9 bytes, never ГіБ or МіБ); Ukrainian writes a comma and a
 * space before % («4,2 ГБ», «42 %»), English a point and no space («4.2 GB»,
 * «42%»). Only for drawing: nothing stored is formatted here. */
void format_bytes(char *out, size_t size, uint64_t bytes);
void format_speed(char *out, size_t size, double bytes_per_second);
void format_percent(char *out, size_t size, double percent);
/* «≈ 6 хв», «≈ 1 год 5 хв», «< 1 хв». */
void format_eta(char *out, size_t size, uint64_t seconds);
/* A size the catalogue page printed («443.5 MB», «4 GiB», «≈ 1,2 GB»;
 * catalog.c labeled_size) in bytes; *about is set when the page marked it as
 * an estimate. False when the label is not a size. Pure. */
bool page_size_bytes(const char *label, uint64_t *bytes, bool *about);
/* Ukrainian plural forms: 0 for 1 файл, 1 for 2 файли, 2 for 5 файлів. */
unsigned plural_form(size_t n);

#endif
