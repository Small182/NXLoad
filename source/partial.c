#define _GNU_SOURCE
#include "fichier.h"
#include "storage.h"

#include <inttypes.h>
#include <stdio.h>
#include <sys/stat.h>
#include <unistd.h>

/* A download's partial file and its metadata on microSD, split out of
 * fichier.c so the desktop build deletes and measures the same files. */
void fichier_partial_path(char out[256], const char *url, const char *id) {
    uint64_t hash = UINT64_C(14695981039346656037);
    const char *values[] = {url ? url : "", id ? id : ""};
    for (unsigned i = 0; i < 2; ++i) {
        for (const unsigned char *p = (const unsigned char *)values[i]; *p; ++p) {
            hash ^= *p;
            hash *= UINT64_C(1099511628211);
        }
        hash ^= 0xff;
        hash *= UINT64_C(1099511628211);
    }
    snprintf(out, 256, NXLOAD_DOWNLOAD_DIR "/.nxload-%016" PRIx64 ".part", hash);
}

void fichier_discard_partial(const char *url, const char *id) {
    char path[256], metadata[288];
    fichier_partial_path(path, url, id);
    unlink(path);
    snprintf(metadata, sizeof(metadata), "%s.range", path);
    unlink(metadata);
    snprintf(metadata, sizeof(metadata), "%s.progress", path);
    unlink(metadata);
    snprintf(metadata, sizeof(metadata), "%s.progress.prev", path);
    unlink(metadata);
    snprintf(metadata, sizeof(metadata), "%s.progress.tmp", path);
    unlink(metadata);
}

uint64_t fichier_partial_bytes(const char *url, const char *id) {
    char path[256], metadata[288];
    fichier_partial_path(path, url, id);
    static const char *const suffixes[] = {"", ".range", ".progress", ".progress.prev", ".progress.tmp"};
    uint64_t bytes = 0;
    bool found = false;
    for (size_t i = 0; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
        struct stat info;
        snprintf(metadata, sizeof(metadata), "%s%s", path, suffixes[i]);
        if (!stat(metadata, &info) && S_ISREG(info.st_mode)) {
            found = true;
            bytes += (uint64_t)info.st_size;
        }
    }
    return found && !bytes ? 1 : bytes;
}
