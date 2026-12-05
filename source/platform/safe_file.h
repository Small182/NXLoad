#ifndef NXLOAD_SAFE_FILE_H
#define NXLOAD_SAFE_FILE_H

#include <stdbool.h>
#include <stdio.h>

// Replaces a whole file through a temporary file and keeps the old one as a
// backup until the new one is in place (if step 2 finds it: see
// SAFE_PROBE_ACCESS):
//   1. write `temp` ("wb": the writer, then fflush and fsync, fclose);
//   2. if `path` exists: remove `backup`, rename `path` to `backup`;
//   3. rename `temp` to `path`; on failure the backup goes back to `path`;
//   4. remove `backup`.
// A failure returns false and tries to remove `temp` (when `temp` could not
// be opened, only if the policy asks for it); `path` then still holds the
// old contents, unless putting the backup back failed too: then they are in
// `backup`. The call keeps no state of its own, so threads may save
// different files at the same time (as far as the writer allows).
//
// The places that save files differ in details. The differences in the
// steps above come in a SafeFilePolicy, always with named fields; preparing
// the storage folder, the case of nothing to save and the contents stay in
// the caller.

typedef enum {
    SAFE_PROBE_ACCESS, // access(path, F_OK): any failure means "no file", so a file that
                       // access() cannot see is replaced without a backup (or, on a card
                       // whose rename does not overwrite, the save fails)
    SAFE_PROBE_STAT,   // stat(path): ENOENT means "no file", other errors fail the save
} SafeFileProbe;

typedef struct {
    SafeFileProbe probe;            // how step 2 finds out whether `path` exists
    bool require_backup_unlink;     // step 2 fails unless removing `backup` succeeds or gives ENOENT
    bool unlink_temp_if_open_fails; // remove `temp` also when it cannot be opened
} SafeFilePolicy;

typedef bool (*SafeFileWriter)(FILE *file, const void *context);

bool safe_file_replace(const char *path, const char *temp, const char *backup,
                       const SafeFilePolicy *policy, SafeFileWriter write, const void *context);

#endif
