#include "port_ledger.h"
#include "platform/safe_file.h"

#include <errno.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define LEDGER_HEADER "NXLDPORTS2"
#define LEDGER_HEADER_V1 "NXLDPORTS1"
#define SIDECAR_HEADER "NXLDPORT1"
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

bool port_owner_valid(const char *id) {
    size_t length = strlen(id);
    if (!length || length >= PORT_OWNER_SIZE || !strcmp(id, "-")) return false;
    for (size_t i = 0; i < length; ++i) {
        char c = id[i];
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '.' || c == '_' || c == '-'))
            return false;
    }
    return true;
}

bool port_owner_from_page(const char *page, char owner[PORT_OWNER_SIZE]) {
    owner[0] = 0;
    if (!page) return false;
    size_t end = strlen(page);
    if (end && page[end - 1] == '/') --end;
    size_t start = end;
    while (start && page[start - 1] != '/') --start;
    if (end - start >= PORT_OWNER_SIZE) return false;
    for (size_t i = start; i < end; ++i) {
        char c = page[i];
        owner[i - start] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
    }
    owner[end - start] = 0;
    if (port_owner_valid(owner)) return true;
    owner[0] = 0;
    return false;
}

bool port_owner_from_sidecar(const char *text, size_t length, char owner[PORT_OWNER_SIZE]) {
    owner[0] = 0;
    const size_t header = sizeof(SIDECAR_HEADER); // with its '\n'
    if (!text || length <= header || memcmp(text, SIDECAR_HEADER "\n", header)) return false;
    size_t id = length - header;
    if (text[length - 1] == '\n') --id;
    if (!id || id >= PORT_OWNER_SIZE || memchr(text + header, 0, id)) return false;
    memcpy(owner, text + header, id);
    owner[id] = 0;
    if (port_owner_valid(owner)) return true;
    owner[0] = 0;
    return false;
}

static bool sidecar_path(char *out, size_t capacity, const char *archive, const char *suffix) {
    int length = snprintf(out, capacity, "%s" PORT_SIDECAR_SUFFIX "%s", archive, suffix);
    return length > 0 && (size_t)length < capacity;
}

void port_owner_read_sidecar(const char *archive, char owner[PORT_OWNER_SIZE]) {
    owner[0] = 0;
    char path[PORT_LEDGER_KEY], text[sizeof(SIDECAR_HEADER) + PORT_OWNER_SIZE + 1];
    struct stat info;
    // lstat first: no sidecar is the common case, and it is not traced on the desktop.
    if (!sidecar_path(path, sizeof(path), archive, "") || lstat(path, &info) || !S_ISREG(info.st_mode)) return;
    FILE *file = fopen(path, "rb");
    if (!file) return;
    size_t length = fread(text, 1, sizeof(text), file);
    fclose(file);
    if (length < sizeof(text)) port_owner_from_sidecar(text, length, owner);
}

static bool write_sidecar(FILE *file, const void *context) {
    return fprintf(file, SIDECAR_HEADER "\n%s\n", (const char *)context) > 0;
}

bool port_owner_write_sidecar(const char *archive, const char *owner) {
    char path[PORT_LEDGER_KEY], temp[PORT_LEDGER_KEY], backup[PORT_LEDGER_KEY];
    if (!port_owner_valid(owner) || !sidecar_path(path, sizeof(path), archive, "") ||
        !sidecar_path(temp, sizeof(temp), archive, ".tmp") ||
        !sidecar_path(backup, sizeof(backup), archive, ".bak")) return false;
    static const SafeFilePolicy sidecar_policy = {
        .probe = SAFE_PROBE_STAT, .require_backup_unlink = true, .unlink_temp_if_open_fails = true,
    };
    return safe_file_replace(path, temp, backup, &sidecar_policy, write_sidecar, owner);
}

void port_owner_remove_sidecar(const char *archive) {
    char path[PORT_LEDGER_KEY];
    struct stat info;
    if (sidecar_path(path, sizeof(path), archive, "") && !lstat(path, &info)) unlink(path);
}

bool port_may_replace(const PortLedgerEntry *record, const char *owner) {
    // Denis's alternative (b) would also let a port take over a record without an owner.
    return record && record->owner[0] && owner && owner[0] && !strcmp(record->owner, owner);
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

// "<size> <64 hex> [<owner> ]<key>" (the owner in version 2 only): false for
// anything else, also for a bad owner token or a key that is not in its own
// normal form (upper case, '\') or has control characters.
static bool parse_line(const char *line, size_t length, bool with_owner, PortLedgerEntry *out) {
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
    if (with_owner) {
        const char *space = memchr(line + i, ' ', length - i);
        size_t owner_length = space ? (size_t)(space - (line + i)) : 0;
        if (!space || !owner_length || owner_length >= PORT_OWNER_SIZE) return false;
        memcpy(out->owner, line + i, owner_length);
        out->owner[owner_length] = 0;
        if (!strcmp(out->owner, "-")) out->owner[0] = 0;
        else if (!port_owner_valid(out->owner)) return false;
        i += owner_length + 1;
    }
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

// `*whole`: false when a ledger file is there but could not be read as one
// (port journal recovery must not save over it).
static bool load_ledger(PortLedger *ledger, bool *whole) {
    *ledger = (PortLedger){0};
    *whole = false;
    // A save stopped between its two renames leaves only the backup: it is
    // the ledger then (the port journal recovers on top of it, DEF-1b).
    const char *path = PORT_LEDGER_PATH;
    struct stat info;
    if (stat(path, &info) && errno == ENOENT) path = LEDGER_BACKUP;
    if (stat(path, &info) && errno == ENOENT) {
        *whole = true;
        return true;
    }
    if (stat(path, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
        info.st_size > PORT_LEDGER_MAX_BYTES) return true;
    FILE *file = fopen(path, "rb");
    if (!file) return true;
    char *data = malloc((size_t)info.st_size + 1);
    if (!data) {
        fclose(file);
        return false;
    }
    size_t size = fread(data, 1, (size_t)info.st_size + 1, file);
    fclose(file);
    // Changed while reading, or a short read: not trusted.
    bool version2 = size >= sizeof(LEDGER_HEADER) && !memcmp(data, LEDGER_HEADER "\n", sizeof(LEDGER_HEADER));
    bool version1 = size >= sizeof(LEDGER_HEADER_V1) &&
                    !memcmp(data, LEDGER_HEADER_V1 "\n", sizeof(LEDGER_HEADER_V1));
    if (size != (size_t)info.st_size || (!version1 && !version2)) {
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
        if (parse_line(data + start, length, version2, &entry)) {
            PortLedgerEntry *known = find_entry(ledger, entry.key);
            if (known) {
                if (known->size != entry.size || memcmp(known->hash, entry.hash, PORT_LEDGER_HASH) ||
                    strcmp(known->owner, entry.owner))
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
    *whole = ok;
    return ok;
}

bool port_ledger_load(PortLedger *ledger) {
    bool whole;
    return load_ledger(ledger, &whole);
}

bool port_ledger_load_whole(PortLedger *ledger) {
    bool whole;
    bool ok = load_ledger(ledger, &whole);
    if (ok && !whole) port_ledger_free(ledger);
    return ok && whole;
}

const PortLedgerEntry *port_ledger_find(const PortLedger *ledger, const char *key) {
    const PortLedgerEntry *entry = find_entry(ledger, key);
    return entry && !entry->conflict ? entry : NULL;
}

bool port_ledger_set(PortLedger *ledger, const char *key, uint64_t size,
                     const unsigned char hash[PORT_LEDGER_HASH], const char *owner) {
    if (owner && owner[0] && !port_owner_valid(owner)) return false;
    PortLedgerEntry *entry = find_entry(ledger, key);
    if (!entry) {
        if (strlen(key) >= PORT_LEDGER_KEY || !(entry = add_entry(ledger))) return false;
        strcpy(entry->key, key);
    }
    entry->size = size;
    memcpy(entry->hash, hash, PORT_LEDGER_HASH);
    snprintf(entry->owner, sizeof(entry->owner), "%s", owner ? owner : "");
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
        if (fprintf(file, "%" PRIu64 " %s %s %s\n", entry->size, hex, entry->owner[0] ? entry->owner : "-",
                    entry->key) < 0) return false;
    }
    return true;
}

bool port_ledger_save(const PortLedger *ledger) {
    // Over the limits the next load would drop the whole ledger: keep the old one.
    size_t lines = 0, bytes = sizeof(LEDGER_HEADER);
    for (size_t i = 0; i < ledger->count; ++i) {
        if (ledger->entries[i].conflict) continue;
        ++lines;
        bytes += 21 + PORT_LEDGER_HASH * 2 + 3 + strlen(ledger->entries[i].owner) + 1 +
                 strlen(ledger->entries[i].key);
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
