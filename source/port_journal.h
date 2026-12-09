#ifndef NXLOAD_PORT_JOURNAL_H
#define NXLOAD_PORT_JOURNAL_H

// What a port install is doing to files under /switch, kept on the card so
// that a crash or power loss mid-install can be undone or finished (DEF-1b).
//
// File NXLOAD_APP_DIR "/ports.journal", saved only through safe_file_replace
// (so a crash in a save can leave ports.journal.bak alone: it then counts as
// the journal):
//   NXLDJOURNAL1
//   publishing | committed
//   <owner or ->
//   <staging folder>
//   <write|replace> <size> <sha256> <old size|-> <old sha256|-> <old owner|->\t<destination>\t<temporary>\t<backup|->
//   ...
//   end <number of asset lines>
// Only the assets publication writes (a new file or a replaced one) have a
// line; a replace names the ledger record it replaces. An install writes
// "publishing" before it publishes anything, "committed" once every file is
// in place, and removes the journal after the ledger is saved and the
// backups are gone, or after a rollback that restored every file.
// Only one unpack runs at a time (one download worker), so there is no lock.

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "port_ledger.h"
#include "storage.h"

#define PORT_JOURNAL_PATH NXLOAD_APP_DIR "/ports.journal"
#define PORT_JOURNAL_PATH_SIZE 336

typedef struct {
    bool replace;            // the destination was moved to `backup` first
    const char *destination; // NXLOAD_SWITCH_DIR "/..."
    const char *temporary;   // the staged file
    const char *backup;      // NULL for a plain write
    uint64_t size;           // of the staged file
    const unsigned char *hash;
    const PortLedgerEntry *replaced; // the record of the replaced file, NULL for a write
} PortJournalLine;

typedef struct {
    const char *owner;   // "" for none
    const char *staging; // the folder of the temporaries and the backups
    const PortJournalLine *lines;
    size_t count;
} PortJournal;

// Saves the journal with state "publishing" or "committed" (`committed`).
bool port_journal_write(const PortJournal *journal, bool committed);
// Removes the journal and what its save may have left (.bak, .tmp).
bool port_journal_remove(void);

// Settles a journal a crash left:
//   publishing (lines in reverse): a replaced file whose backup exists goes
//     back when the destination holds the new bytes or is absent; a written
//     file that holds the new bytes is removed; a line whose destination
//     already holds what it held before counts as settled;
//   committed: a line whose destination holds the new bytes gets its record
//     in the ledger and then loses its backup; a ledger that cannot be saved
//     leaves every line unsettled.
// Anything else is left as it is and the line stays unsettled. The empty
// staging folder and the journal go only when every line is settled.
// Deletes nothing but a destination equal to the new bytes, a restored or
// committed backup, an empty staging folder and the journal. Returns true
// when no journal is left; false (journal kept, paths logged) otherwise,
// with the folder that holds the backups in `folder`.
bool port_journal_recover(char folder[PORT_JOURNAL_PATH_SIZE]);

#endif
