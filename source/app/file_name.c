#define _GNU_SOURCE
#include "file_name.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "language.h"

static bool all_hex(const char *s, size_t n) {
    for (size_t i = 0; i < n; ++i)
        if (!isxdigit((unsigned char)s[i])) return false;
    return true;
}

static bool all_digits(const char *s, size_t n) {
    if (!n) return false;
    for (size_t i = 0; i < n; ++i)
        if (!isdigit((unsigned char)s[i])) return false;
    return true;
}

/* "1.3.0": digits and points, at least one point. */
static bool dotted(const char *s, size_t n) {
    bool point = false;
    if (!n || !isdigit((unsigned char)s[0]) || !isdigit((unsigned char)s[n - 1])) return false;
    for (size_t i = 0; i < n; ++i) {
        if (s[i] == '.') point = true;
        else if (!isdigit((unsigned char)s[i])) return false;
    }
    return point;
}

/* Base, update or DLC from the low 12 bits of the title ID: an application
 * ends in 000, its update in 800, an add-on in anything else. */
static enum file_kind kind_of(const char *id) {
    const char *low = id + 13;
    if (!strcasecmp(low, "000")) return FILE_KIND_BASE;
    if (!strcasecmp(low, "800")) return FILE_KIND_UPDATE;
    return FILE_KIND_DLC;
}

/* One bracket group, "[...]" or "(...)": an ID, a version or a dotted
 * display version is taken; anything else ("[US]", "(Rev 1)") is dropped. */
static void take_group(const char *s, size_t n, FileName *out) {
    if (n == 16 && all_hex(s, 16)) {
        if (!out->title_id[0]) {
            memcpy(out->title_id, s, 16);
            out->title_id[16] = 0;
            for (size_t i = 0; i < 16; ++i) out->title_id[i] = (char)toupper((unsigned char)out->title_id[i]);
        }
    } else if ((s[0] == 'v' || s[0] == 'V') && all_digits(s + 1, n - 1)) {
        if (!out->version[0] && n < sizeof(out->version)) snprintf(out->version, sizeof(out->version), "v%.*s", (int)n - 1, s + 1);
    } else if (all_digits(s, n)) {
        if (!out->version[0] && n + 1 < sizeof(out->version)) snprintf(out->version, sizeof(out->version), "v%.*s", (int)n, s);
    } else if (dotted(s, n) || ((s[0] == 'v' || s[0] == 'V') && dotted(s + 1, n - 1))) {
        if (s[0] == 'v' || s[0] == 'V') ++s, --n;
        if (!out->display[0] && n < sizeof(out->display)) snprintf(out->display, sizeof(out->display), "%.*s", (int)n, s);
    }
}

void parse_file_name(const char *file, FileName *out) {
    memset(out, 0, sizeof(*out));
    if (!file) return;
    snprintf(out->name, sizeof(out->name), "%s", file);
    size_t length = strlen(file);
    const char *dot = strrchr(file, '.');
    size_t stem = dot && dot != file ? (size_t)(dot - file) : length;
    if (dot && dot != file) {
        const char *ext = dot + 1;
        static const char *const known[] = {"nsp", "xci", "nsz", "xcz", "rar", "zip"};
        for (size_t i = 0; i < sizeof(known) / sizeof(known[0]); ++i)
            if (!strcasecmp(ext, known[i])) {
                for (size_t j = 0; ext[j] && j < sizeof(out->format) - 1; ++j)
                    out->format[j] = (char)toupper((unsigned char)ext[j]);
                break;
            }
    }
    bool archive = !strcmp(out->format, "RAR") || !strcmp(out->format, "ZIP");
    /* "Game.part1.rar": the part number is not the name. */
    if (archive) {
        size_t digits = 0;
        while (digits < stem && isdigit((unsigned char)file[stem - 1 - digits])) ++digits;
        if (digits && stem > digits + 5 && !strncasecmp(file + stem - digits - 5, ".part", 5)) stem -= digits + 5;
    }
    if (archive) out->kind = FILE_KIND_ARCHIVE;
    if (!out->format[0]) return; /* not a file NXLoad saves: the raw name */

    char name[256];
    size_t n = 0;
    for (size_t i = 0; i < stem;) {
        char open = file[i];
        if (open == '[' || open == '(') {
            char close = open == '[' ? ']' : ')';
            const char *end = memchr(file + i + 1, close, stem - i - 1);
            if (end) {
                take_group(file + i + 1, (size_t)(end - file - i - 1), out);
                i = (size_t)(end - file) + 1;
                continue;
            }
        }
        if (n < sizeof(name) - 1) name[n++] = file[i];
        ++i;
    }
    name[n] = 0;
    /* Spaces, underscores and dashes left at the ends by removed groups go;
     * runs of spaces inside collapse to one. */
    char *start = name;
    while (*start == ' ' || *start == '_' || *start == '-') ++start;
    char *end = start + strlen(start);
    while (end > start && (end[-1] == ' ' || end[-1] == '_' || end[-1] == '-')) --end;
    *end = 0;
    char clean[256];
    size_t c = 0;
    for (char *p = start; *p && c < sizeof(clean) - 1; ++p)
        if (*p != ' ' || (c && clean[c - 1] != ' ')) clean[c++] = *p;
    clean[c] = 0;
    if (clean[0]) snprintf(out->name, sizeof(out->name), "%s", clean);
    if (out->title_id[0] && !archive) out->kind = kind_of(out->title_id);
}

void file_name_detail(const FileName *name, char *out, size_t size) {
    static const char *const kinds[] = {"", "Base", "Update", "DLC", "Архів"};
    if (!size) return;
    out[0] = 0;
    if (name->kind == FILE_KIND_ARCHIVE) {
        snprintf(out, size, "%s", tr("Архів"));
        return;
    }
    if (name->kind == FILE_KIND_NONE) return;
    size_t n = (size_t)snprintf(out, size, "%s", kinds[name->kind]);
    if (name->version[0] && n < size) n += (size_t)snprintf(out + n, size - n, " · %s", name->version);
    if (name->display[0] && n < size) snprintf(out + n, size - n, " (%s)", name->display);
}
