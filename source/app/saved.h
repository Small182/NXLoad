#ifndef NXLOAD_APP_SAVED_H
#define NXLOAD_APP_SAVED_H

#include "app/app.h"

/* The saved files, split out of main.c: the list of downloaded packages and
 * archives (an archive or a package inside a .bin is found by its contents),
 * sorted by name; starting a saved file (an archive opens the choice dialog,
 * a package is queued as a local install). Deleting is app/selection.c (M7). */
bool saved_archive(const char *name);
bool saved_installable(const char *name);
void refresh_saved(void);
void start_saved(const char *file, bool unpack);

/* M5 «Встановити» (R6, README §2.8): A on «Збережені» installs the marked
 * packages, else the focused one. Two rows, «Встановити · 3,4 ГБ» and
 * «Встановити й видалити NSP»; a set of XCI files only has the first.
 * saved_install_start() returns false when the set holds no package; true
 * with a notice and no dialog when files are marked but none is a package. */
bool saved_install_start(void);
bool saved_install_open(void);
void saved_install_close(void);
/* skipped: marked files that are not packages (NSZ, archives): left out. */
size_t saved_install_count(uint64_t *bytes, bool *all_xci, size_t *skipped);
const char *saved_install_name(void);
size_t *saved_install_choice(void);
void saved_install_confirm(void);

/* The installer offer for a finished package (split out of main.c in B7). */
void offer_installer(const char *filename, const char *reason);

#endif
