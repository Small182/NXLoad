#define _GNU_SOURCE
#include "units.h"

#include <inttypes.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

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

bool page_size_bytes(const char *label, uint64_t *bytes, bool *about) {
    static const struct { const char *unit; double scale; } units[] = {
        {"TiB", 1099511627776.0}, {"GiB", 1073741824.0}, {"MiB", 1048576.0}, {"KiB", 1024.0},
        {"TB", 1e12}, {"GB", 1e9}, {"MB", 1e6}, {"KB", 1e3}, {"bytes", 1}, {"B", 1},
    };
    char digits[24], unit[8];
    if (!label) return false;
    /* The host writes an estimate as «≈ 443.5 MB» or «~443.5 MB». */
    bool approx = !strncmp(label, "\xe2\x89\x88", 3) || label[0] == '~';
    if (approx) label += label[0] == '~' ? 1 : 3;
    while (*label == ' ') ++label;
    if (sscanf(label, "%23[0-9.,] %7s", digits, unit) != 2) return false;
    for (char *c = digits; *c; ++c)
        if (*c == ',') *c = '.';
    char *end = NULL;
    double value = strtod(digits, &end);
    if (!end || *end || !(value > 0) || value > 1e6) return false;
    for (size_t i = 0; i < sizeof(units) / sizeof(*units); ++i)
        if (!strcasecmp(unit, units[i].unit)) {
            *bytes = (uint64_t)(value * units[i].scale + 0.5);
            if (about) *about = approx;
            return *bytes != 0;
        }
    return false;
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

/* DEF-35: the nearest whole minute, not the next one: under 30 s «< 1 хв»,
 * 30–89 s «≈ 1 хв», 90–149 s «≈ 2 хв». Rounding up made 59 s «< 1 хв» and
 * 61 s «≈ 2 хв», so a steady minute left flipped between the two. */
unsigned eta_minutes(uint64_t seconds) {
    if (seconds > UINT64_C(5999940)) seconds = UINT64_C(5999940);
    return (unsigned)((seconds + 30) / 60);
}

void format_eta(char *out, size_t size, uint64_t seconds) {
    unsigned minutes = eta_minutes(seconds);
    if (!minutes) snprintf(out, size, "%s", tr("< 1 хв"));
    else if (minutes < 60) snprintf(out, size, tr("≈ %u хв"), minutes);
    else snprintf(out, size, tr("≈ %u год %u хв"), minutes / 60, minutes % 60);
}

uint64_t eta_hold(EtaHold *hold, uint64_t key, uint64_t seconds, uint64_t now) {
    unsigned minutes = eta_minutes(seconds), shown = eta_minutes(hold->seconds);
    /* A new transfer or stage, or an estimate not drawn for a while: show it
       as it is. So is a value in the shown minute, or more than one minute
       away from it. */
    if (!hold->drawn || hold->key != key || now - hold->drawn > ETA_HOLD_GAP_MS || minutes == shown ||
        minutes > shown + 1 || shown > minutes + 1) {
        hold->key = key;
        hold->seconds = seconds;
        hold->differs_since = 0;
    } else if (!hold->differs_since || hold->pending != minutes) {
        /* One minute off: wait until this same minute has held for ETA_HOLD_MS. */
        hold->pending = minutes;
        hold->differs_since = now ? now : 1;
    } else if (now - hold->differs_since >= ETA_HOLD_MS) {
        hold->seconds = seconds;
        hold->differs_since = 0;
    }
    hold->drawn = now ? now : 1;
    return hold->seconds;
}

unsigned plural_form(size_t n) {
    if (n % 10 == 1 && n % 100 != 11) return 0;
    if (n % 10 >= 2 && n % 10 <= 4 && (n % 100 < 12 || n % 100 > 14)) return 1;
    return 2;
}
