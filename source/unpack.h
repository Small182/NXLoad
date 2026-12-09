#ifndef NXLOAD_UNPACK_H
#define NXLOAD_UNPACK_H

#include <stddef.h>

#include "fichier.h"

bool package_name(const char *name);
bool archive_name(const char *name);
bool archive_signature(const char *path);
#define ARCHIVE_PACKAGE_LIMIT 24
typedef struct {
    char paths[ARCHIVE_PACKAGE_LIMIT][320];
    size_t count;
    bool has_port_files;
    size_t kept; // port files left in place because the user changed them
} UnpackedPackages;

// The NRO this app runs from (app.update_target, "sdmc:/switch/..."), or ""
// when unknown: a port archive may not write it nor its .new and .bak
// siblings (ASCII case ignored). A path outside switch/ protects nothing
// here. Set once at start, before the download worker runs.
void unpack_set_running_nro(const char *path);

const char *unpack_archive(FichierJob *job, const char *path, const char *directory,
                       UnpackedPackages *packages);

#endif
