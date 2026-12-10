#define _GNU_SOURCE
#include "units.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

#include "language.h"

/* "4.2" with the language's decimal mark; no decimals from 100 up. */
static void number(char *out, size_t size, double value) {
    snprintf(out, size, value >= 99.95 ? "%.0f" : "%.1f", value);
    if (!language_english())
        for (char *p = out; *p; ++p)
            if (*p == '.') *p = ',';
}

static void with_unit(char *out, size_t size, double value, const char *unit) {
    char digits[32];
    number(digits, sizeof(digits), value);
    snprintf(out, size, "%s %s", digits, tr(unit));
}

void format_bytes(char *out, size_t size, uint64_t bytes) {
    if (bytes >= UINT64_C(1000000000)) with_unit(out, size, bytes / 1e9, "ГБ");
    else if (bytes >= UINT64_C(1000000)) snprintf(out, size, "%" PRIu64 " %s", (bytes + 500000) / 1000000 >= 1000 ? 999 : (bytes + 500000) / 1000000, tr("МБ"));
    else if (bytes >= UINT64_C(1000)) snprintf(out, size, "%" PRIu64 " %s", (bytes + 500) / 1000 >= 1000 ? 999 : (bytes + 500) / 1000, tr("КБ"));
    else snprintf(out, size, "%" PRIu64 " %s", bytes, tr("Б"));
}

void format_speed(char *out, size_t size, double bytes_per_second) {
    if (bytes_per_second < 0) bytes_per_second = 0;
    /* From 999.5 КБ/с up, «1,0 МБ/с»: never «1000 КБ/с». */
    if (bytes_per_second >= 999.5e3) with_unit(out, size, bytes_per_second / 1e6, "МБ/с");
    else with_unit(out, size, bytes_per_second / 1e3, "КБ/с");
}

void format_percent(char *out, size_t size, double percent) {
    if (percent < 0) percent = 0;
    if (percent > 100) percent = 100;
    /* Down, so 99.6 % is not «100 %» before the end. */
    snprintf(out, size, language_english() ? "%d%%" : "%d %%", (int)percent);
}

void format_eta(char *out, size_t size, uint64_t seconds) {
    unsigned minutes = (unsigned)((seconds > UINT64_C(5999940) ? UINT64_C(5999940) : seconds) + 59) / 60;
    if (seconds < 60) snprintf(out, size, "%s", tr("< 1 хв"));
    else if (minutes < 60) snprintf(out, size, tr("≈ %u хв"), minutes);
    else snprintf(out, size, tr("≈ %u год %u хв"), minutes / 60, minutes % 60);
}

unsigned plural_form(size_t n) {
    if (n % 10 == 1 && n % 100 != 11) return 0;
    if (n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14)) return 1;
    return 2;
}
