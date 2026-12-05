#define _GNU_SOURCE
#include "safe_file.h"

#include <errno.h>
#include <sys/stat.h>
#include <unistd.h>

static bool path_exists(const char *path, SafeFileProbe probe, bool *exists) {
    if (probe == SAFE_PROBE_ACCESS) {
        *exists = !access(path, F_OK);
        return true;
    }
    struct stat st;
    *exists = !stat(path, &st);
    return *exists || errno == ENOENT;
}

bool safe_file_replace(const char *path, const char *temp, const char *backup,
                       const SafeFilePolicy *policy, SafeFileWriter write, const void *context) {
    FILE *file = fopen(temp, "wb");
    if (!file) {
        if (policy->unlink_temp_if_open_fails) unlink(temp);
        return false;
    }
    bool ok = write(file, context) && fflush(file) == 0 && fsync(fileno(file)) == 0;
    if (fclose(file)) ok = false;
    if (!ok) {
        unlink(temp);
        return false;
    }

    bool exists = false, moved = false;
    if (!path_exists(path, policy->probe, &exists)) {
        unlink(temp);
        return false;
    }
    if (exists) {
        bool cleared = !unlink(backup) || errno == ENOENT;
        if ((policy->require_backup_unlink && !cleared) || rename(path, backup)) {
            unlink(temp);
            return false;
        }
        moved = true;
    }
    if (rename(temp, path)) {
        if (moved) rename(backup, path);
        unlink(temp);
        return false;
    }
    unlink(backup);
    return true;
}
