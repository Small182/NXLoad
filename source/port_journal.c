#include "port_journal.h"
#include "platform/log.h"
#include "platform/safe_file.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <switch.h>

#define JOURNAL_HEADER "NXLDJOURNAL1"
#define JOURNAL_TEMP PORT_JOURNAL_PATH ".tmp"
#define JOURNAL_BACKUP PORT_JOURNAL_PATH ".bak"
#define JOURNAL_MAX_BYTES (4 * 1024 * 1024)
#define STAGING_PREFIX NXLOAD_DOWNLOAD_DIR "/nxload-unpack-"
#define HASH_BUFFER (64 * 1024)

static void write_hash(FILE *file, const unsigned char hash[PORT_LEDGER_HASH]) {
    for (size_t i = 0; i < PORT_LEDGER_HASH; ++i) fprintf(file, "%02x", hash[i]);
}

static bool write_journal(FILE *file, const void *context) {
    const PortJournal *journal = ((const void *const *)context)[0];
    bool committed = *(const bool *)((const void *const *)context)[1];
    fprintf(file, JOURNAL_HEADER "\n%s\n%s\n%s\n", committed ? "committed" : "publishing",
            journal->owner && journal->owner[0] ? journal->owner : "-", journal->staging);
    for (size_t i = 0; i < journal->count; ++i) {
        const PortJournalLine *line = &journal->lines[i];
        fprintf(file, "%s %" PRIu64 " ", line->replace ? "replace" : "write", line->size);
        write_hash(file, line->hash);
        if (line->replaced) {
            fprintf(file, " %" PRIu64 " ", line->replaced->size);
            write_hash(file, line->replaced->hash);
            fprintf(file, " %s", line->replaced->owner[0] ? line->replaced->owner : "-");
        } else {
            fputs(" - - -", file);
        }
        fprintf(file, "\t%s\t%s\t%s\n", line->destination, line->temporary,
                line->replace && line->backup ? line->backup : "-");
    }
    // Over the size recovery reads: refused here, before anything is published.
    return fprintf(file, "end %zu\n", journal->count) > 0 && !ferror(file) && ftell(file) > 0 &&
           ftell(file) <= JOURNAL_MAX_BYTES;
}

bool port_journal_write(const PortJournal *journal, bool committed) {
    static const SafeFilePolicy journal_policy = {
        .probe = SAFE_PROBE_STAT, .require_backup_unlink = true, .unlink_temp_if_open_fails = true,
    };
    const void *context[2] = {journal, &committed};
    return safe_file_replace(PORT_JOURNAL_PATH, JOURNAL_TEMP, JOURNAL_BACKUP, &journal_policy,
                             write_journal, context);
}

static bool remove_file(const char *path) {
    return !unlink(path) || errno == ENOENT;
}

// The journal goes last: a .bak left beside it (an older state of the same
// install) must never outlive it and be read as the journal.
bool port_journal_remove(void) {
    bool ok = remove_file(JOURNAL_TEMP);
    ok = remove_file(JOURNAL_BACKUP) && ok;
    return ok && remove_file(PORT_JOURNAL_PATH);
}

/* --- reading ------------------------------------------------------------ */

typedef struct {
    bool replace, has_record;
    uint64_t size, old_size;
    unsigned char hash[PORT_LEDGER_HASH], old_hash[PORT_LEDGER_HASH];
    char old_owner[PORT_OWNER_SIZE];
    char destination[PORT_JOURNAL_PATH_SIZE], temporary[PORT_JOURNAL_PATH_SIZE],
        backup[PORT_JOURNAL_PATH_SIZE];
} Line;

typedef struct {
    bool committed;
    char owner[PORT_OWNER_SIZE], staging[PORT_JOURNAL_PATH_SIZE];
    Line *lines;
    size_t count;
} Journal;

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static bool parse_hash(const char *text, unsigned char hash[PORT_LEDGER_HASH]) {
    for (size_t i = 0; i < PORT_LEDGER_HASH; ++i) {
        int high = hex_digit(text[i * 2]), low = high < 0 ? -1 : hex_digit(text[i * 2 + 1]);
        if (low < 0) return false;
        hash[i] = (unsigned char)(high * 16 + low);
    }
    return text[PORT_LEDGER_HASH * 2] == 0;
}

static bool parse_size(const char *text, uint64_t *size) {
    if (!*text || strlen(text) > 20) return false;
    uint64_t value = 0;
    for (const char *p = text; *p; ++p) {
        if (*p < '0' || *p > '9') return false;
        value = value * 10 + (uint64_t)(*p - '0');
    }
    *size = value;
    return true;
}

static bool copy_text(char *out, size_t capacity, const char *text) {
    size_t length = strlen(text);
    if (length >= capacity) return false;
    memcpy(out, text, length + 1);
    return true;
}

static bool safe_destination(const char *path) {
    const char *prefix = NXLOAD_SWITCH_DIR "/";
    size_t length = strlen(path);
    return !strncmp(path, prefix, strlen(prefix)) && length > strlen(prefix) && !strstr(path, "/../") &&
           !strstr(path, "/./") && !strstr(path, "//") && strcmp(path + length - 3, "/..");
}

static bool in_staging(const char *path, const char *staging) {
    size_t length = strlen(staging);
    return !strncmp(path, staging, length) && path[length] == '/' && path[length + 1] &&
           !strchr(path + length + 1, '/');
}

// One asset line (the text up to its newline, already cut).
static bool parse_line(char *text, const char *staging, Line *line) {
    char *fields[4] = {text, NULL, NULL, NULL};
    for (size_t i = 1; i < 4; ++i) {
        fields[i] = strchr(fields[i - 1], '\t');
        if (!fields[i]) return false;
        *fields[i]++ = 0;
    }
    if (strchr(fields[3], '\t')) return false;
    char *words[6];
    size_t count = 0;
    for (char *save = NULL, *word = strtok_r(fields[0], " ", &save); word; word = strtok_r(NULL, " ", &save)) {
        if (count == 6) return false;
        words[count++] = word;
    }
    if (count != 6) return false;
    *line = (Line){0};
    if (!strcmp(words[0], "replace")) line->replace = true;
    else if (strcmp(words[0], "write")) return false;
    if (!parse_size(words[1], &line->size) || !parse_hash(words[2], line->hash)) return false;
    line->has_record = strcmp(words[3], "-") != 0;
    if (line->has_record) {
        if (!parse_size(words[3], &line->old_size) || !parse_hash(words[4], line->old_hash)) return false;
        if (strcmp(words[5], "-") &&
            (!port_owner_valid(words[5]) || !copy_text(line->old_owner, sizeof(line->old_owner), words[5])))
            return false;
    } else if (strcmp(words[4], "-") || strcmp(words[5], "-")) {
        return false;
    }
    if (line->replace != line->has_record || line->replace != (strcmp(fields[3], "-") != 0)) return false;
    if (!copy_text(line->destination, sizeof(line->destination), fields[1]) ||
        !copy_text(line->temporary, sizeof(line->temporary), fields[2]) ||
        !safe_destination(line->destination) || !in_staging(line->temporary, staging))
        return false;
    if (line->replace && (!copy_text(line->backup, sizeof(line->backup), fields[3]) ||
                          !in_staging(line->backup, staging)))
        return false;
    return true;
}

static char *next_line(char **cursor) {
    char *line = *cursor, *end = line ? strchr(line, '\n') : NULL;
    if (!end) return NULL;
    *end = 0;
    *cursor = end + 1;
    return line;
}

// The whole journal, or false: a journal cut short (no "end" line with the
// right count), with an unknown header or state, or with a bad line.
static bool parse_journal(char *text, Journal *journal) {
    char *cursor = text, *line;
    if (!(line = next_line(&cursor)) || strcmp(line, JOURNAL_HEADER)) return false;
    if (!(line = next_line(&cursor))) return false;
    if (!strcmp(line, "committed")) journal->committed = true;
    else if (strcmp(line, "publishing")) return false;
    if (!(line = next_line(&cursor))) return false;
    if (strcmp(line, "-") && (!port_owner_valid(line) || !copy_text(journal->owner, sizeof(journal->owner), line)))
        return false;
    if (!(line = next_line(&cursor)) || !copy_text(journal->staging, sizeof(journal->staging), line) ||
        strncmp(line, STAGING_PREFIX, strlen(STAGING_PREFIX)) || strchr(line + strlen(STAGING_PREFIX), '/'))
        return false;
    size_t capacity = 0;
    while ((line = next_line(&cursor))) {
        if (!strncmp(line, "end ", 4)) {
            char expected[24];
            snprintf(expected, sizeof(expected), "%zu", journal->count);
            return !strcmp(line + 4, expected) && !*cursor;
        }
        if (journal->count == capacity) {
            size_t grown = capacity ? capacity * 2 : 16;
            Line *lines = realloc(journal->lines, grown * sizeof(*lines));
            if (!lines) return false;
            journal->lines = lines;
            capacity = grown;
        }
        if (!parse_line(line, journal->staging, &journal->lines[journal->count])) return false;
        ++journal->count;
    }
    return false;
}

// 1: read; 0: no journal; -1: there is one, but it cannot be read.
static int read_journal(Journal *journal, char folder[PORT_JOURNAL_PATH_SIZE]) {
    // lstat, as the rest of the card checks: the start of every session must
    // leave the traces of the saved files as they were.
    struct stat info;
    const char *path = PORT_JOURNAL_PATH;
    if (lstat(path, &info)) {
        if (errno != ENOENT) return -1;
        path = JOURNAL_BACKUP; // a save of the journal stopped between its renames
        if (lstat(path, &info)) return errno == ENOENT ? 0 : -1;
    }
    if (!S_ISREG(info.st_mode) || info.st_size <= 0 || info.st_size > JOURNAL_MAX_BYTES) return -1;
    char *text = malloc((size_t)info.st_size + 1);
    FILE *file = text ? fopen(path, "rb") : NULL;
    size_t bytes = file ? fread(text, 1, (size_t)info.st_size + 1, file) : 0;
    if (file) fclose(file);
    bool ok = file && bytes == (size_t)info.st_size;
    if (ok) {
        text[bytes] = 0;
        ok = strlen(text) == bytes && parse_journal(text, journal);
    }
    free(text);
    if (journal->staging[0]) snprintf(folder, PORT_JOURNAL_PATH_SIZE, "%s", journal->staging);
    return ok ? 1 : -1;
}

/* --- settling ----------------------------------------------------------- */

typedef enum { HOLDS_ABSENT, HOLDS_NEW, HOLDS_OLD, HOLDS_OTHER, HOLDS_ERROR } Holds;

static bool hash_file(const char *path, uint64_t *size, unsigned char hash[PORT_LEDGER_HASH],
                      unsigned char *buffer) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    Sha256Context sha;
    sha256ContextCreate(&sha);
    uint64_t total = 0;
    size_t bytes;
    while ((bytes = fread(buffer, 1, HASH_BUFFER, file)) > 0) {
        sha256ContextUpdate(&sha, buffer, bytes);
        total += bytes;
    }
    bool ok = !ferror(file);
    fclose(file);
    if (ok) {
        sha256ContextGetHash(&sha, hash);
        *size = total;
    }
    return ok;
}

// What the destination of `line` holds now.
static Holds holds(const Line *line, unsigned char *buffer) {
    struct stat info;
    if (lstat(line->destination, &info)) return errno == ENOENT ? HOLDS_ABSENT : HOLDS_ERROR;
    if (!S_ISREG(info.st_mode)) return HOLDS_OTHER;
    uint64_t size = (uint64_t)info.st_size;
    if (size != line->size && !(line->has_record && size == line->old_size)) return HOLDS_OTHER;
    unsigned char hash[PORT_LEDGER_HASH];
    if (!hash_file(line->destination, &size, hash, buffer)) return HOLDS_ERROR;
    if (size == line->size && !memcmp(hash, line->hash, PORT_LEDGER_HASH)) return HOLDS_NEW;
    if (line->has_record && size == line->old_size && !memcmp(hash, line->old_hash, PORT_LEDGER_HASH))
        return HOLDS_OLD;
    return HOLDS_OTHER;
}

// 1: a regular file; 0: absent; -1: anything else.
static int file_exists(const char *path) {
    struct stat info;
    if (lstat(path, &info)) return errno == ENOENT ? 0 : -1;
    return S_ISREG(info.st_mode) ? 1 : -1;
}

static bool settle_publishing(const Line *line, unsigned char *buffer) {
    Holds now = holds(line, buffer);
    if (!line->replace) {
        if (now == HOLDS_ABSENT) return true;
        return now == HOLDS_NEW && remove_file(line->destination);
    }
    int backup = file_exists(line->backup);
    if (backup == 0) return now == HOLDS_OLD; // not replaced yet, or already restored
    if (backup < 0 || (now != HOLDS_NEW && now != HOLDS_ABSENT)) return false;
    if (now == HOLDS_NEW && unlink(line->destination)) return false;
    return !rename(line->backup, line->destination);
}

// A committed install: every file was in place. A line whose destination
// holds the new bytes gets its record and loses its backup; a destination
// that no longer does (moved by hand since) gets no record, and its backup,
// if any, stays.
static size_t settle_committed(const Journal *journal, unsigned char *buffer) {
    PortLedger ledger = {0};
    size_t unsettled = 0;
    bool ok = port_ledger_load_whole(&ledger);
    bool *holds_new = calloc(journal->count ? journal->count : 1, sizeof(*holds_new));
    ok = ok && holds_new;
    for (size_t i = 0; ok && i < journal->count; ++i) {
        const Line *line = &journal->lines[i];
        char key[PORT_LEDGER_KEY];
        holds_new[i] = holds(line, buffer) == HOLDS_NEW;
        if (holds_new[i])
            ok = port_ledger_key(line->destination + strlen(NXLOAD_SWITCH_DIR "/"), key) &&
                 port_ledger_set(&ledger, key, line->size, line->hash, journal->owner);
    }
    if (!ok || !port_ledger_save(&ledger)) {
        log_error("port journal: ledger not saved after a committed install (%zu files)", journal->count);
        unsettled = journal->count + 1;
    }
    for (size_t i = 0; !unsettled && i < journal->count; ++i) {
        const Line *line = &journal->lines[i];
        int backup = line->replace ? file_exists(line->backup) : 0;
        if (backup == 0 || (backup > 0 && holds_new[i] && !unlink(line->backup))) continue;
        ++unsettled;
        log_error("port journal: backup kept: %s (for %s)", line->backup, line->destination);
    }
    free(holds_new);
    port_ledger_free(&ledger);
    return unsettled;
}

bool port_journal_recover(char folder[PORT_JOURNAL_PATH_SIZE]) {
    Journal journal = {0};
    snprintf(folder, PORT_JOURNAL_PATH_SIZE, "%s", NXLOAD_APP_DIR);
    int found = read_journal(&journal, folder);
    if (found <= 0) {
        // A save of the journal that stopped before its first rename leaves
        // only the temporary: nothing was published yet. Checked with lstat
        // first, so a card without one sees no call at all.
        struct stat info;
        if (!found && !lstat(JOURNAL_TEMP, &info) && unlink(JOURNAL_TEMP))
            log_error("port journal: %s not removed", JOURNAL_TEMP);
        if (found < 0) log_error("port journal: cannot read %s; port installs stay refused", PORT_JOURNAL_PATH);
        free(journal.lines);
        return found == 0;
    }
    unsigned char *buffer = malloc(HASH_BUFFER);
    size_t unsettled = 0;
    if (!buffer) {
        unsettled = journal.count + 1;
    } else if (journal.committed) {
        unsettled = settle_committed(&journal, buffer);
    } else {
        for (size_t i = journal.count; i--;)
            if (!settle_publishing(&journal.lines[i], buffer)) {
                ++unsettled;
                log_error("port journal: not restored: %s (backup %s)", journal.lines[i].destination,
                          journal.lines[i].replace ? journal.lines[i].backup : "-");
            }
    }
    free(buffer);
    if (!unsettled) {
        rmdir(journal.staging); // only when empty: temporaries stay where they are
        if (!port_journal_remove()) {
            log_error("port journal: settled, but %s was not removed", PORT_JOURNAL_PATH);
            unsettled = 1;
        } else {
            log_info("port journal: %s install of %zu files settled",
                     journal.committed ? "committed" : "interrupted", journal.count);
        }
    }
    free(journal.lines);
    return !unsettled;
}
