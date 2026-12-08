#ifndef NXLOAD_APP_SAVED_H
#define NXLOAD_APP_SAVED_H

#include "app/app.h"

/* The saved files, split out of main.c: the list of downloaded packages and
 * archives (an archive or a package inside a .bin is found by its contents),
 * sorted by name; starting a saved file (an archive opens the choice dialog,
 * a package is queued as a local install) and deleting one with the waiting
 * items that point at it. */
bool saved_archive(const char *name);
bool saved_installable(const char *name);
void refresh_saved(void);
void start_saved(const char *file, bool unpack);
void delete_saved_file(void);

/* The installer offer for a finished package (split out of main.c in B7). */
void offer_installer(const char *filename, const char *reason);

#endif
