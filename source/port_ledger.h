#ifndef NXLOAD_PORT_LEDGER_H
#define NXLOAD_PORT_LEDGER_H

// Which files under /switch homebrew-port archives wrote, so a port update
// replaces only its own files (DEF-1).
//
// File NXLOAD_APP_DIR "/ports.ledger", saved only through safe_file_replace:
//   NXLDPORTS2
//   <size> <sha256 hex> <owner> <key>
//   ...
// The owner is the port id that wrote the file (see port_owner_from_page), or
// "-" for none. A version 1 ledger (NXLDPORTS1, lines without the owner) is
// still read, its records without an owner; the next save writes version 2.
// A line with a bad owner token is skipped.
// The key is the path relative to switch/ with '/' separators and ASCII
// letters in lower case (FAT on the card ignores case; folding of non-ASCII
// letters is not covered). A malformed line is skipped. A ledger that cannot
// be read, has no header or is over PORT_LEDGER_MAX_LINES lines or
// PORT_LEDGER_MAX_BYTES bytes counts as empty: files then count as not owned.
// Only one unpack runs at a time (one download worker), so there is no lock.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "storage.h"

#define PORT_LEDGER_PATH NXLOAD_APP_DIR "/ports.ledger"
#define PORT_LEDGER_MAX_LINES 32768
#define PORT_LEDGER_MAX_BYTES (8 * 1024 * 1024)
#define PORT_LEDGER_KEY 320
#define PORT_LEDGER_HASH 32
// A port owner id: [a-z0-9._-], 1..PORT_OWNER_SIZE - 1 characters, not "-".
// An empty string means "no owner".
#define PORT_OWNER_SIZE 64
// Download-only of a port keeps its owner next to the archive in <archive>.port:
//   NXLDPORT1
//   <owner>
#define PORT_SIDECAR_SUFFIX ".port"

typedef struct {
    uint64_t size;
    unsigned char hash[PORT_LEDGER_HASH];
    char key[PORT_LEDGER_KEY];
    char owner[PORT_OWNER_SIZE]; // empty: no owner (a version 1 record or "-")
    bool conflict; // the ledger had the key twice with different records: not owned
} PortLedgerEntry;

typedef struct {
    PortLedgerEntry *entries;
    size_t count, capacity;
} PortLedger;

// True when `id` is a valid owner id.
bool port_owner_valid(const char *id);
// The owner of a catalogue port: the last path component of its page URL (a
// trailing '/' dropped), letters in lower case. False, and `owner` empty, when
// that is not a valid id.
bool port_owner_from_page(const char *page, char owner[PORT_OWNER_SIZE]);
// The owner in the contents of a sidecar file. False, and `owner` empty, for
// anything but the exact format above (a last '\n' is optional).
bool port_owner_from_sidecar(const char *text, size_t length, char owner[PORT_OWNER_SIZE]);
// Reads the sidecar of `archive`; no file or a bad one gives an empty owner.
void port_owner_read_sidecar(const char *archive, char owner[PORT_OWNER_SIZE]);
// Writes the sidecar of `archive` through safe_file_replace.
bool port_owner_write_sidecar(const char *archive, const char *owner);
// Removes the sidecar of `archive`, if any.
void port_owner_remove_sidecar(const char *archive);
// The only place that decides from a record's owner: whether an archive of
// `owner` (empty: none) may replace the file `record` describes.
bool port_may_replace(const PortLedgerEntry *record, const char *owner);

// The ledger key for a path relative to switch/. False when it does not fit.
bool port_ledger_key(const char *relative, char key[PORT_LEDGER_KEY]);
// Reads the ledger; any problem leaves it empty. False only when out of memory.
bool port_ledger_load(PortLedger *ledger);
// As port_ledger_load, but false (and empty) also when a ledger file is there
// and cannot be read as one: no ledger at all is an empty ledger.
bool port_ledger_load_whole(PortLedger *ledger);
// The usable record for `key`, or NULL (none, or conflicting duplicates).
const PortLedgerEntry *port_ledger_find(const PortLedger *ledger, const char *key);
bool port_ledger_set(PortLedger *ledger, const char *key, uint64_t size,
                     const unsigned char hash[PORT_LEDGER_HASH], const char *owner);
// Saves the ledger. False (and nothing written) when it would be over the limits.
bool port_ledger_save(const PortLedger *ledger);
void port_ledger_free(PortLedger *ledger);

#endif
