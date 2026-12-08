#ifndef NXLOAD_PORT_LEDGER_H
#define NXLOAD_PORT_LEDGER_H

// Which files under /switch homebrew-port archives wrote, so a port update
// replaces only its own files (DEF-1).
//
// File NXLOAD_APP_DIR "/ports.ledger", saved only through safe_file_replace:
//   NXLDPORTS1
//   <size> <sha256 hex> <key>
//   ...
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

typedef struct {
    uint64_t size;
    unsigned char hash[PORT_LEDGER_HASH];
    char key[PORT_LEDGER_KEY];
    bool conflict; // the ledger had the key twice with different records: not owned
} PortLedgerEntry;

typedef struct {
    PortLedgerEntry *entries;
    size_t count, capacity;
} PortLedger;

// The ledger key for a path relative to switch/. False when it does not fit.
bool port_ledger_key(const char *relative, char key[PORT_LEDGER_KEY]);
// Reads the ledger; any problem leaves it empty. False only when out of memory.
bool port_ledger_load(PortLedger *ledger);
// The usable record for `key`, or NULL (none, or conflicting duplicates).
const PortLedgerEntry *port_ledger_find(const PortLedger *ledger, const char *key);
bool port_ledger_set(PortLedger *ledger, const char *key, uint64_t size,
                     const unsigned char hash[PORT_LEDGER_HASH]);
// Saves the ledger. False (and nothing written) when it would be over the limits.
bool port_ledger_save(const PortLedger *ledger);
void port_ledger_free(PortLedger *ledger);

#endif
