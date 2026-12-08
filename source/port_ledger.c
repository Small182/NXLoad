#include "port_ledger.h"
#include "platform/safe_file.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define LEDGER_HEADER "NXLDPORTS1"
#define LEDGER_TEMP NXLOAD_APP_DIR "/ports.ledger.tmp"
#define LEDGER_BACKUP NXLOAD_APP_DIR "/ports.ledger.bak"

bool port_ledger_key(const char *relative, char key[PORT_LEDGER_KEY]) {
    size_t length = strlen(relative);
    if (!length || length >= PORT_LEDGER_KEY) return false;
    for (size_t i = 0; i <= length; ++i) {
        char c = relative[i];
        key[i] = c == '\\' ? '/' : c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    return true;
}

static int hex_digit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    return -1;
}

static PortLedgerEntry *find_entry(const PortLedger *ledger, const char *key) {
    for (size_t i = 0; i < ledger->count; ++i)
        if (!strcmp(ledger->entries[i].key, key)) return &ledger->entries[i];
    return NULL;
}

static PortLedgerEntry *add_entry(PortLedger *ledger) {
    if (ledger->count == ledger->capacity) {
        size_t next = ledger->capacity ? ledger->capacity * 2 : 64;
        PortLedgerEntry *entries = next <= SIZE_MAX / sizeof(*entries) ?
            realloc(ledger->entries, next * sizeof(*entries)) : NULL;
        if (!entries) return NULL;
        ledger->entries = entries;
        ledger->capacity = next;
    }
    PortLedgerEntry *entry = &ledger->entries[ledger->count++];
    memset(entry, 0, sizeof(*entry));
    return entry;
}

// "<size> <64 hex> <key>": false for anything else, also for a key that is
// not in its own normal form (upper case, '\') or has control characters.
static bool parse_line(const char *line, size_t length, PortLedgerEntry *out) {
    size_t i = 0;
    uint64_t size = 0;
    if (!length || line[0] < '0' || line[0] > '9') return false;
    for (; i < length && line[i] >= '0' && line[i] <= '9'; ++i) {
        unsigned digit = (unsigned)(line[i] - '0');
        if (size > (UINT64_MAX - digit) / 10) return false;
        size = size * 10 + digit;
    }
    if (i >= length || line[i++] != ' ' || length - i < PORT_LEDGER_HASH * 2 + 2) return false;
    for (size_t b = 0; b < PORT_LEDGER_HASH; ++b, i += 2) {
        int high = hex_digit(line[i]), low = hex_digit(line[i + 1]);
        if (high < 0 || low < 0) return false;
        out->hash[b] = (unsigned char)(high << 4 | low);
    }
    if (line[i++] != ' ') return false;
    size_t key_length = length - i;
    if (!key_length || key_length >= PORT_LEDGER_KEY) return false;
    for (size_t k = 0; k < key_length; ++k) {
        unsigned char c = (unsigned char)line[i + k];
        if (c < 32 || c == 127 || c == '\\' || (c >= 'A' && c <= 'Z')) return false;
    }
    memcpy(out->key, line + i, key_length);
    out->key[key_length] = 0;
    out->size = size;
    return true;
}

bool port_ledger_load(PortLedger *ledger) {
    *ledger = (PortLedger){0};
    struct stat info;
    if (stat(PORT_LEDGER_PATH, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        info.st_size > PORT_LEDGER_MAX_BYTES) return true;
    FILE *file = fopen(PORT_LEDGER_PATH, "rb");
    if (!file) return true;
    char *data = malloc((size_t)info.st_size + 1);
    if (!data) {
        fclose(file);
        return false;
    }
    size_t size = fread(data, 1, (size_t)info.st_size + 1, file);
    fclose(file);
    // Changed while reading, or a short read: not trusted.
    if (size != (size_t)info.st_size || size < sizeof(LEDGER_HEADER) ||
        memcmp(data, LEDGER_HEADER "\n", sizeof(LEDGER_HEADER))) {
        free(data);
        return true;
    }
    size_t lines = 0;
    for (size_t i = 0; i < size; ++i) lines += data[i] == '\n';
    if (lines > PORT_LEDGER_MAX_LINES + 1) {
        free(data);
        return true;
    }

    bool ok = true;
    for (size_t start = sizeof(LEDGER_HEADER); ok && start < size;) {
        char *end = memchr(data + start, '\n', size - start);
        // A last line without '\n' may be cut short: skipped.
        if (!end) break;
        size_t length = (size_t)(end - (data + start));
        PortLedgerEntry entry = {0};
        if (parse_line(data + start, length, &entry)) {
            PortLedgerEntry *known = find_entry(ledger, entry.key);
            if (known) {
                if (known->size != entry.size || memcmp(known->hash, entry.hash, PORT_LEDGER_HASH))
                    known->conflict = true;
            } else {
                PortLedgerEntry *added = add_entry(ledger);
                if (added) *added = entry;
                else ok = false;
            }
        }
        start += length + 1;
    }
    free(data);
    if (!ok) port_ledger_free(ledger);
    return ok;
}

const PortLedgerEntry *port_ledger_find(const PortLedger *ledger, const char *key) {
    const PortLedgerEntry *entry = find_entry(ledger, key);
    return entry && !entry->conflict ? entry : NULL;
}

bool port_ledger_set(PortLedger *ledger, const char *key, uint64_t size,
                     const unsigned char hash[PORT_LEDGER_HASH]) {
    PortLedgerEntry *entry = find_entry(ledger, key);
    if (!entry) {
        if (strlen(key) >= PORT_LEDGER_KEY || !(entry = add_entry(ledger))) return false;
        strcpy(entry->key, key);
    }
    entry->size = size;
    memcpy(entry->hash, hash, PORT_LEDGER_HASH);
    entry->conflict = false;
    return true;
}

static bool write_ledger(FILE *file, const void *context) {
    const PortLedger *ledger = context;
    if (fputs(LEDGER_HEADER "\n", file) < 0) return false;
    for (size_t i = 0; i < ledger->count; ++i) {
        const PortLedgerEntry *entry = &ledger->entries[i];
        if (entry->conflict) continue;
        char hex[PORT_LEDGER_HASH * 2 + 1];
        for (size_t b = 0; b < PORT_LEDGER_HASH; ++b)
            snprintf(hex + b * 2, 3, "%02x", entry->hash[b]);
        if (fprintf(file, "%" PRIu64 " %s %s\n", entry->size, hex, entry->key) < 0) return false;
    }
    return true;
}

bool port_ledger_save(const PortLedger *ledger) {
    // Over the limits the next load would drop the whole ledger: keep the old one.
    size_t lines = 0, bytes = sizeof(LEDGER_HEADER);
    for (size_t i = 0; i < ledger->count; ++i) {
        if (ledger->entries[i].conflict) continue;
        ++lines;
        bytes += 21 + PORT_LEDGER_HASH * 2 + 2 + strlen(ledger->entries[i].key);
    }
    if (lines > PORT_LEDGER_MAX_LINES || bytes > PORT_LEDGER_MAX_BYTES) return false;
    static const SafeFilePolicy policy = {
        .probe = SAFE_PROBE_STAT, .require_backup_unlink = true, .unlink_temp_if_open_fails = true,
    };
    return safe_file_replace(PORT_LEDGER_PATH, LEDGER_TEMP, LEDGER_BACKUP, &policy, write_ledger, ledger);
}

void port_ledger_free(PortLedger *ledger) {
    free(ledger->entries);
    *ledger = (PortLedger){0};
}
