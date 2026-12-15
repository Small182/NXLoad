#define _GNU_SOURCE
#include "unpack.h"
#include "port_journal.h"
#include "port_ledger.h"
#include "storage.h"
#include "platform/log.h"

#include <archive.h>
#include <archive_entry.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <switch.h>
#ifdef __SWITCH__
#include <fcntl.h>
#endif

#define OUTPUT_PATH 320
#define COPY_BUFFER (256 * 1024)
#define BACKUP_SUFFIX ".previous"
#define BACKUP_PATH (OUTPUT_PATH + sizeof(BACKUP_SUFFIX))

// What publication does with a port asset; decided by check_port_assets().
typedef enum {
    PORT_WRITE,   // the destination is absent
    PORT_SAME,    // the destination already holds the staged bytes, recorded for this owner
    PORT_LEAVE,   // the destination already holds the staged bytes, not ours: not recorded
    PORT_REPLACE, // the destination is ours and unchanged since we wrote it
    PORT_KEEP,    // the destination is ours but the user changed it
} PortAction;

typedef struct {
    char name[160], temporary[OUTPUT_PATH], destination[OUTPUT_PATH];
    bool published, backed_up;
    // Port assets only: size and SHA-256 of the staged file, and the action.
    uint64_t size;
    unsigned char hash[PORT_LEDGER_HASH];
    char key[PORT_LEDGER_KEY];
    PortAction action;
} ExtractedFile;

typedef struct {
    ExtractedFile *files;
    size_t count, capacity;
} PortAssets;

bool package_name(const char *name) {
    const char *ext = strrchr(name, '.');
    return ext && (!strcasecmp(ext, ".nsp") || !strcasecmp(ext, ".xci") ||
                   !strcasecmp(ext, ".nsz") || !strcasecmp(ext, ".xcz"));
}

bool archive_name(const char *name) {
    const char *ext = strrchr(name, '.');
    return ext && (!strcasecmp(ext, ".rar") || !strcasecmp(ext, ".zip"));
}

bool archive_signature(const char *path) {
    unsigned char signature[8];
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    size_t size = fread(signature, 1, sizeof(signature), file);
    fclose(file);
    if (size >= 4 && (!memcmp(signature, "PK\x03\x04", 4) || !memcmp(signature, "PK\x05\x06", 4)))
        return true;
    return size >= 7 && !memcmp(signature, "Rar!\x1a\x07", 6) &&
           (signature[6] == 0 || (size == 8 && signature[6] == 1 && signature[7] == 0));
}

static bool entry_name(const char *path, char *name, size_t capacity) {
    if (!path || !*path || *path == '/' || *path == '\\') return false;
    unsigned char first = (unsigned char)path[0];
    if (((first >= 'A' && first <= 'Z') || (first >= 'a' && first <= 'z')) &&
        path[1] == ':') return false;

    const char *base = path;
    for (const char *p = path; ; ++p) {
        if (*p == '/' || *p == '\\' || !*p) {
            size_t length = (size_t)(p - base);
            if (length == 2 && base[0] == '.' && base[1] == '.') return false;
            if (!*p) break;
            base = p + 1;
        }
    }
    if (!package_name(base) || *base == '.') return false;

    const char *ext = strrchr(base, '.');
    size_t stem = (size_t)(ext - base), extension = strlen(ext);
    if (capacity <= extension + 1) return false;
    size_t max_stem = capacity - extension - 1;
    if (stem > max_stem) {
        stem = max_stem;
        while (stem && ((unsigned char)base[stem] & 0xc0) == 0x80) --stem;
    }
    // Only the basename is written. Map characters FAT does not accept.
    for (size_t i = 0; i < stem; ++i) {
        unsigned char c = (unsigned char)base[i];
        name[i] = c < 32 || c == 127 || strchr(":<>|?*\"", c) ? '_' : (char)c;
    }
    memcpy(name + stem, ext, extension + 1);
    return stem != 0;
}

static void entry_detail(FichierJob *job, const char *reason, const char *path) {
    snprintf(job->tls_detail, sizeof(job->tls_detail), "%s: ", reason);
    size_t prefix = strlen(job->tls_detail);
    size_t length = strnlen(path, sizeof(job->tls_detail) - prefix - 1);
    while (length && ((unsigned char)path[length] & 0xc0) == 0x80) --length;
    memcpy(job->tls_detail + prefix, path, length);
    job->tls_detail[prefix + length] = 0;
    for (char *c = job->tls_detail; *c; ++c)
        if ((unsigned char)*c < 32 || *c == 127) *c = '?';
}

static bool unused_path(const char *path) {
    struct stat entry;
    return lstat(path, &entry) != 0 && errno == ENOENT;
}

static int create_staging_directory(const char *directory, char staging[OUTPUT_PATH]) {
    unsigned long long timestamp = (unsigned long long)time(NULL);
    for (unsigned attempt = 0; attempt < 64; ++attempt) {
        int length = snprintf(staging, OUTPUT_PATH, "%s/nxload-unpack-%llx-%u", directory, timestamp, attempt);
        if (length < 0 || length >= OUTPUT_PATH) return ENAMETOOLONG;
        if (!mkdir(staging, 0777)) return 0;
        if (errno != EEXIST) return errno;
    }
    return EEXIST;
}

static const char *port_path(const char *path) {
    while (path && *path) {
        size_t length = strcspn(path, "/\\");
        if (length == 6 && !strncasecmp(path, "switch", length))
            return path + length + (path[length] != 0);
        if (!path[length]) break;
        path += length + 1;
    }
    return NULL;
}

static bool port_destination(const char *path, const char *relative, char out[OUTPUT_PATH]) {
    for (const char *part = path; *part;) {
        size_t length = strcspn(part, "/\\");
        if (!length || (part[length - 1] == '.' && (length != 1 || part >= relative)) ||
            part[length - 1] == ' ') return false;
        for (size_t i = 0; i < length; ++i) {
            unsigned char c = (unsigned char)part[i];
            if (c < 32 || c == 127 || strchr(":<>|?*\"", c)) return false;
        }
        part += length;
        if (*part) ++part;
    }
    int written = snprintf(out, OUTPUT_PATH, NXLOAD_SWITCH_DIR "/%s", relative);
    if (written < 0 || written >= OUTPUT_PATH) return false;
    for (char *p = out + sizeof(NXLOAD_SWITCH_DIR); *p; ++p)
        if (*p == '\\') *p = '/';
    return true;
}

static bool port_parent_directories(char *path) {
    for (char *p = path + sizeof(NXLOAD_SWITCH_DIR) - 1; p; p = strchr(p + 1, '/')) {
        *p = 0;
        struct stat info;
        bool ok = !mkdir(path, 0777) || (errno == EEXIST && !lstat(path, &info) && S_ISDIR(info.st_mode));
        *p = '/';
        if (!ok) return false;
    }
    return true;
}

static bool same_output(const ExtractedFile *output, unsigned char *buffer, atomic_bool *cancel) {
    struct stat source, destination;
    if (stat(output->temporary, &source) || lstat(output->destination, &destination) ||
        !S_ISREG(destination.st_mode) || source.st_size != destination.st_size) return false;
    FILE *left = fopen(output->temporary, "rb"), *right = fopen(output->destination, "rb");
    bool same = left && right;
    off_t remaining = source.st_size;
    while (same && remaining && !atomic_load(cancel)) {
        size_t bytes = remaining < COPY_BUFFER / 2 ? (size_t)remaining : COPY_BUFFER / 2;
        same = fread(buffer, 1, bytes, left) == bytes &&
               fread(buffer + COPY_BUFFER / 2, 1, bytes, right) == bytes &&
               !memcmp(buffer, buffer + COPY_BUFFER / 2, bytes);
        remaining -= (off_t)bytes;
    }
    if (left) fclose(left);
    if (right) fclose(right);
    return same && !remaining && !atomic_load(cancel);
}

static void backup_path(char path[BACKUP_PATH], const ExtractedFile *output) {
    snprintf(path, BACKUP_PATH, "%s" BACKUP_SUFFIX, output->temporary);
}

// Rolls back (on *error) or removes the backups; false when a backup is left.
static bool clean_outputs(ExtractedFile *outputs, size_t count, const char **error, FichierJob *job) {
    bool rollback = *error != NULL, clean = true;
    // Reverse publication order so repeated paths recover their original contents.
    while (count) {
        ExtractedFile *output = &outputs[--count];
        bool removed = !rollback || !output->published ||
                       !unlink(output->destination) || errno == ENOENT;
        if (output->backed_up) {
            char backup[BACKUP_PATH];
            backup_path(backup, output);
            if (!rollback) {
                if (unlink(backup) && errno != ENOENT) clean = false;
            } else if (!removed || rename(backup, output->destination)) {
                *error = "Не вдалося відновити файл порту. Резервну копію збережено.";
                entry_detail(job, "BACKUP", backup);
                clean = false;
            }
        }
        if (!output->published && output->temporary[0]) unlink(output->temporary);
    }
    free(outputs);
    return clean;
}

static bool hash_file(const char *path, uint64_t *size, unsigned char hash[PORT_LEDGER_HASH],
                      unsigned char *buffer, atomic_bool *cancel) {
    FILE *file = fopen(path, "rb");
    if (!file) return false;
    Sha256Context sha;
    sha256ContextCreate(&sha);
    uint64_t total = 0;
    size_t bytes;
    while (!atomic_load(cancel) && (bytes = fread(buffer, 1, COPY_BUFFER, file)) > 0) {
        sha256ContextUpdate(&sha, buffer, bytes);
        total += bytes;
    }
    bool ok = !ferror(file) && !atomic_load(cancel);
    fclose(file);
    if (ok) {
        sha256ContextGetHash(&sha, hash);
        *size = total;
    }
    return ok;
}

// The card file is the one the ledger recorded for this key.
static bool owned_unchanged(const ExtractedFile *output, const PortLedgerEntry *record,
                            unsigned char *buffer, atomic_bool *cancel, bool *io_error) {
    uint64_t size;
    unsigned char hash[PORT_LEDGER_HASH];
    *io_error = !hash_file(output->destination, &size, hash, buffer, cancel);
    return !*io_error && size == record->size && !memcmp(hash, record->hash, PORT_LEDGER_HASH);
}

#define PORT_FILES_MOVED "Файли в папці switch змінилися під час встановлення"

static const char *publish_port_asset(ExtractedFile *output, FichierJob *job, unsigned char *buffer,
                                      const PortLedger *ledger) {
    if (atomic_load(&job->cancelled)) return "Розпакування скасовано";
    if (output->action == PORT_KEEP) return NULL;
    if (!port_parent_directories(output->destination)) return "Не вдалося створити папку для файлів порту";
    // check_port_assets() decided from the card as it was; re-check it now.
    struct stat existing;
    if (!lstat(output->destination, &existing)) {
        if (!S_ISREG(existing.st_mode)) return "Шлях файлу порту зайнятий папкою або посиланням";
        if (output->action == PORT_WRITE) return PORT_FILES_MOVED;
        if (same_output(output, buffer, &job->cancelled)) return NULL;
        if (atomic_load(&job->cancelled)) return "Розпакування скасовано";
        if (output->action == PORT_SAME || output->action == PORT_LEAVE) return PORT_FILES_MOVED;
        const PortLedgerEntry *record = port_ledger_find(ledger, output->key);
        bool io_error = false;
        if (!record || !owned_unchanged(output, record, buffer, &job->cancelled, &io_error)) {
            if (atomic_load(&job->cancelled)) return "Розпакування скасовано";
            return io_error ? "Не вдалося зберегти попередній файл порту" : PORT_FILES_MOVED;
        }

        char backup[BACKUP_PATH];
        backup_path(backup, output);
        if (rename(output->destination, backup)) return "Не вдалося зберегти попередній файл порту";
        output->backed_up = true;
    } else if (errno != ENOENT) {
        return "Не вдалося скопіювати файл порту на microSD";
    } else if (output->action != PORT_WRITE) {
        return PORT_FILES_MOVED;
    }
    if (rename(output->temporary, output->destination)) return "Не вдалося скопіювати файл порту на microSD";
    output->published = true;
    return NULL;
}

// The rules a port archive must meet, on the path relative to switch/:
// nothing under a first component that starts with '.' (.overlays,
// .packages, ...) or is NXLoad's own folder, not NXLoad.nro itself.
static bool forbidden_port_path(const char *relative) {
    size_t first = strcspn(relative, "/");
    return relative[0] == '.' || (first == 6 && !strncasecmp(relative, "nxload", 6)) ||
           !strcasecmp(relative, "NXLoad.nro") || !strcasecmp(relative, "NXLoad.nro.new") ||
           !strcasecmp(relative, "NXLoad.nro.bak");
}

static char running_nro[PORT_LEDGER_KEY]; // key of the running NRO, or ""

void unpack_set_running_nro(const char *path) {
    const char *prefix = NXLOAD_SWITCH_DIR "/";
    size_t length = strlen(prefix);
    running_nro[0] = 0;
    if (path && !strncasecmp(path, prefix, length) && !port_ledger_key(path + length, running_nro))
        running_nro[0] = 0;
}

// The running NRO or one of the files the app update writes next to it.
static bool running_nro_path(const char *key) {
    size_t length = strlen(running_nro);
    return length && !strncmp(key, running_nro, length) &&
           (!key[length] || !strcmp(key + length, ".new") || !strcmp(key + length, ".bak"));
}

// 1: a folder on the way to the destination is a file or a link; -1: lstat failed.
static int port_parent_blocked(const char *destination) {
    char path[OUTPUT_PATH];
    snprintf(path, sizeof(path), "%s", destination);
    for (char *p = strchr(path + sizeof(NXLOAD_SWITCH_DIR), '/'); p; p = strchr(p + 1, '/')) {
        *p = 0;
        struct stat info;
        if (lstat(path, &info)) return errno == ENOENT ? 0 : -1;
        if (!S_ISDIR(info.st_mode)) return 1;
        *p = '/';
    }
    return 0;
}

static int compare_keys(const void *left, const void *right) {
    const ExtractedFile *a = *(ExtractedFile *const *)left, *b = *(ExtractedFile *const *)right;
    int order = strcmp(a->key, b->key);
    return order ? order : (a < b ? -1 : a > b);
}

static int compare_key_to(const void *key, const void *element) {
    return strcmp(key, (*(ExtractedFile *const *)element)->key);
}

static const char *refuse_port(FichierJob *job, const char *reason, const ExtractedFile *output) {
    entry_detail(job, "SWITCH", output->destination);
    log_info("port archive refused: %s", output->key);
    return reason;
}

// Runs after staging and before anything is published, packages included,
// and decides each port asset's action. A refusal publishes nothing.
static const char *check_port_assets(FichierJob *job, PortAssets *assets, const PortLedger *ledger,
                                     unsigned char *buffer) {
    for (size_t i = 0; i < assets->count; ++i) {
        ExtractedFile *output = &assets->files[i];
        if (!port_ledger_key(output->destination + sizeof(NXLOAD_SWITCH_DIR), output->key))
            return "Неприпустимий шлях файлу порту";
        if (forbidden_port_path(output->key) || running_nro_path(output->key))
            return refuse_port(job, "Порт не встановлено: архів пише в заборонене місце. Нічого не змінено.",
                               output);
    }

    // Two entries for one file on FAT (case and '\\' folded; non-ASCII
    // letters are not folded, so those pairs are not caught here), or one
    // entry's path is a folder on the way to another's.
    ExtractedFile **sorted = malloc(assets->count * sizeof(*sorted));
    if (!sorted) return "Не вдалося підготувати розархіватор";
    for (size_t i = 0; i < assets->count; ++i) sorted[i] = &assets->files[i];
    qsort(sorted, assets->count, sizeof(*sorted), compare_keys);
    ExtractedFile *repeated = NULL;
    for (size_t i = 1; i < assets->count; ++i)
        if (!strcmp(sorted[i - 1]->key, sorted[i]->key) && (!repeated || sorted[i] < repeated))
            repeated = sorted[i];
    for (size_t i = 0; i < assets->count; ++i) {
        char prefix[PORT_LEDGER_KEY];
        snprintf(prefix, sizeof(prefix), "%s", sorted[i]->key);
        for (char *slash = strchr(prefix, '/'); slash; slash = strchr(slash + 1, '/')) {
            *slash = 0;
            ExtractedFile **file = bsearch(prefix, sorted, assets->count, sizeof(*sorted), compare_key_to);
            *slash = '/';
            if (!file) continue;
            ExtractedFile *later = *file > sorted[i] ? *file : sorted[i];
            if (!repeated || later < repeated) repeated = later;
        }
    }
    free(sorted);
    if (repeated)
        return refuse_port(job, "Порт не встановлено: архів двічі пише той самий файл. Нічого не змінено.",
                           repeated);

    for (size_t i = 0; i < assets->count; ++i) {
        ExtractedFile *output = &assets->files[i];
        int blocked = port_parent_blocked(output->destination);
        if (blocked < 0) {
            entry_detail(job, "SWITCH", output->destination);
            return "Не вдалося створити папку для файлів порту";
        }
        if (blocked)
            return refuse_port(job, "Порт не встановлено: на місці папки порту є файл або посилання. "
                                    "Нічого не змінено.", output);
    }

    // Decide each file (the table in ARCHITECTURE.md); the files this owner
    // may not replace are all named in one refusal.
    const char *owner = job->port_owner ? job->port_owner : "";
    char refused[sizeof(job->tls_detail)] = "";
    size_t refused_count = 0;
    for (size_t i = 0; i < assets->count; ++i) {
        ExtractedFile *output = &assets->files[i];
        struct stat existing;
        if (lstat(output->destination, &existing)) {
            if (errno != ENOENT) {
                entry_detail(job, "SWITCH", output->destination);
                return "Не вдалося скопіювати файл порту на microSD";
            }
            output->action = PORT_WRITE;
            continue;
        }
        const PortLedgerEntry *record = S_ISREG(existing.st_mode) ? port_ledger_find(ledger, output->key) : NULL;
        bool may_replace = port_may_replace(record, owner);
        if (S_ISREG(existing.st_mode) && same_output(output, buffer, &job->cancelled)) {
            // An identical file is never claimed: recorded only if already ours.
            output->action = may_replace ? PORT_SAME : PORT_LEAVE;
            continue;
        }
        if (atomic_load(&job->cancelled)) return "Розпакування скасовано";
        if (!may_replace) {
            log_info("port file not ours: %s", output->key);
            size_t used = strlen(refused);
            if (used + 3 < sizeof(refused))
                snprintf(refused + used, sizeof(refused) - used, "%s%s", refused_count ? ", " : "",
                         output->destination);
            ++refused_count;
            continue;
        }
        bool io_error = false;
        output->action = owned_unchanged(output, record, buffer, &job->cancelled, &io_error) ?
            PORT_REPLACE : PORT_KEEP;
        if (atomic_load(&job->cancelled)) return "Розпакування скасовано";
        if (io_error) {
            entry_detail(job, "SWITCH", output->destination);
            return "Не вдалося зберегти попередній файл порту";
        }
    }
    if (refused_count) {
        char label[32];
        snprintf(label, sizeof(label), refused_count > 1 ? "SWITCH x%zu" : "SWITCH", refused_count);
        entry_detail(job, label, refused);
        log_info("port archive refused: %zu files of another port or not written by NXLoad", refused_count);
        return "Порт не встановлено: ці файли належать іншому порту або записані не NXLoad. "
               "Перемістіть або видаліть їх і спробуйте знову. Нічого не змінено.";
    }
    return NULL;
}

// After a successful publication: what the archive now owns. A failure only
// logs (`saved` false): the files are in place, a later update may be
// refused once, and the journal stays to retry the records.
static size_t record_port_assets(const PortAssets *assets, PortLedger *ledger, const char *owner, bool *saved) {
    size_t kept = 0;
    bool ok = true;
    for (size_t i = 0; i < assets->count; ++i) {
        const ExtractedFile *output = &assets->files[i];
        if (output->action == PORT_KEEP) ++kept;
        else if (output->action != PORT_LEAVE)
            ok = port_ledger_set(ledger, output->key, output->size, output->hash, owner) && ok;
    }
    *saved = ok && port_ledger_save(ledger);
    if (!*saved) log_error("port ledger not saved: %zu entries", ledger->count);
    if (kept) log_info("port installed, kept %zu files changed by the user", kept);
    return kept;
}

// With `sha` the SHA-256 of what is written goes to output->hash (port assets).
static const char *write_entry(struct archive *reader, FichierJob *job, ExtractedFile *output,
                               uint64_t size, unsigned char *buffer, Sha256Context *sha) {
    int fd = mkstemp(output->temporary);
    if (fd < 0) {
        output->temporary[0] = 0;
        return nxload_storage_error(errno, "Не вдалося створити тимчасовий файл");
    }
#ifdef __SWITCH__
    if (size > UINT32_MAX) {
        close(fd);
        if (unlink(output->temporary) ||
            R_FAILED(fsdevCreateFile(output->temporary, 0, FsCreateOption_BigFile)))
            return "Не вдалося створити великий пакет на microSD";
        fd = open(output->temporary, O_WRONLY);
        if (fd < 0) return nxload_storage_error(errno, "Не вдалося відкрити великий пакет на microSD");
    }
#endif
    FILE *file = fdopen(fd, "wb");
    if (!file) {
        close(fd);
        return "Не вдалося відкрити тимчасовий файл";
    }

    uint64_t written = 0;
    const char *error = NULL;
    while (!atomic_load(&job->cancelled)) {
        la_ssize_t bytes = archive_read_data(reader, buffer, COPY_BUFFER);
        if (!bytes) break;
        if (bytes < 0 || (uint64_t)bytes > size - written) {
            error = "Архів пошкоджений, неповний або потребує іншого тому";
            break;
        }
        if (fwrite(buffer, 1, (size_t)bytes, file) != (size_t)bytes) {
            error = nxload_storage_error(errno, "Помилка запису під час розпакування");
            break;
        }
        if (sha) sha256ContextUpdate(sha, buffer, (size_t)bytes);
        written += (uint64_t)bytes;
        atomic_fetch_add(&job->received, (uint64_t)bytes);
#ifdef __SWITCH__
        if (atomic_load(&job->yield_for_game_requests)) svcSleepThread(1000000);
#endif
    }
    if (atomic_load(&job->cancelled)) error = "Розпакування скасовано";
    if (!error && written != size) error = "Пакет в архіві неповний";
    if (fclose(file) != 0 && !error)
        error = nxload_storage_error(errno, "Не вдалося зберегти розпакований пакет");
    if (sha && !error) {
        sha256ContextGetHash(sha, output->hash);
        output->size = written;
    }
    return error;
}

static const char *archive_basename(const char *path) {
    if (!path) return NULL;
    const char *base = path;
    for (const char *p = path; *p; ++p)
        if (*p == '/' || *p == '\\') base = p + 1;
    if (!strncmp(base, "._", 2) || !strcmp(base, ".DS_Store")) return NULL;
    return base;
}

static const char *check_archive_entry(struct archive_entry *entry, bool allow_empty) {
    if (archive_entry_symlink(entry) || archive_entry_hardlink(entry))
        return "В архіві пакет є посиланням";
    if (archive_entry_filetype(entry) != AE_IFREG)
        return "Непідтримуваний тип пакета в архіві";
    if (archive_entry_is_encrypted(entry) > 0)
        return "Пакет в архіві захищений паролем";
    la_int64_t size = archive_entry_size(entry);
    if (!archive_entry_size_is_set(entry) || size < 0 || (!allow_empty && !size))
        return "В архіві некоректний розмір пакета";
    return NULL;
}

static const char *stage_entry(struct archive *reader, FichierJob *job, ExtractedFile *output,
                               const char *staging, uint64_t size, unsigned char *buffer,
                               Sha256Context *sha) {
    int n = snprintf(output->temporary, sizeof(output->temporary), "%s/file-XXXXXX", staging);
    if (n <= 0 || (size_t)n >= sizeof(output->temporary)) {
        output->temporary[0] = 0;
        return "Шлях до microSD задовгий";
    }
    return write_entry(reader, job, output, size, buffer, sha);
}

static const char *stage_port_asset(struct archive *reader, FichierJob *job, PortAssets *assets,
                                    const char *staging, const char *path, const char *relative,
                                    uint64_t size, unsigned char *buffer) {
    if (assets->count == assets->capacity) {
        size_t next = assets->capacity ? assets->capacity * 2 : 16;
        ExtractedFile *files = next > assets->capacity && next <= SIZE_MAX / sizeof(*files) ?
            realloc(assets->files, next * sizeof(*files)) : NULL;
        if (!files) return "Не вдалося підготувати розархіватор";
        assets->files = files;
        assets->capacity = next;
    }
    ExtractedFile *output = &assets->files[assets->count++];
    *output = (ExtractedFile){0};
    if (!port_destination(path, relative, output->destination)) return "Неприпустимий шлях файлу порту";
    Sha256Context sha;
    sha256ContextCreate(&sha);
    return stage_entry(reader, job, output, staging, size, buffer, &sha);
}

static const char *unpack_port_7z(FichierJob *job, const char *path, const char *staging,
                                  PortAssets *assets, unsigned char *buffer) {
    struct archive *reader = archive_read_new();
    const char *error = "Не вдалося відкрити switch.7z";
    const size_t start = assets->count;
    if (!reader) return error;
    if (archive_read_support_format_7zip(reader) != ARCHIVE_OK ||
        archive_read_open_filename(reader, path, COPY_BUFFER) != ARCHIVE_OK) goto done;

    struct archive_entry *entry;
    int status = ARCHIVE_OK;
    bool wrapped = false;
    error = NULL;
    while (!atomic_load(&job->cancelled) &&
           (status = archive_read_next_header(reader, &entry)) == ARCHIVE_OK) {
        const char *name = archive_entry_pathname(entry);
        if (!archive_basename(name)) continue;
        const char *relative = port_path(name);
        bool directory = archive_entry_filetype(entry) == AE_IFDIR;
        if (!wrapped && relative && (directory || *relative)) {
            // An explicit switch directory takes precedence over loose files.
            while (assets->count > start && !unlink(assets->files[assets->count - 1].temporary))
                --assets->count;
            if (assets->count > start) {
                error = "Не вдалося прибрати тимчасовий файл порту";
                break;
            }
            wrapped = true;
        }
        if (directory || (wrapped && (!relative || !*relative))) continue;
        if (!wrapped) {
            relative = name;
            while (relative[0] == '.' && (relative[1] == '/' || relative[1] == '\\')) relative += 2;
        }
        error = check_archive_entry(entry, true);
        if (!error) error = stage_port_asset(reader, job, assets, staging, name, relative,
                                             (uint64_t)archive_entry_size(entry), buffer);
        if (error) {
            const char *detail = archive_error_string(reader);
            entry_detail(job, "switch.7z", detail && *detail ? detail : name);
            break;
        }
    }
    if (atomic_load(&job->cancelled)) error = "Розпакування скасовано";
    if (!error && status != ARCHIVE_EOF) error = "Не вдалося розпакувати switch.7z";
    if (!error && assets->count == start) error = "У switch.7z немає файлів порту";

done:
    if (error) {
        const char *detail = archive_error_string(reader);
        if (detail && *detail) {
            if (!atomic_load(&job->cancelled) &&
                (strstr(detail, "Unexpected codec ID") || strstr(detail, "Unknown codec ID") ||
                 strstr(detail, "codec is unsupported") || strstr(detail, "Unsupported codec") ||
                 strstr(detail, "Unsupported filter")))
                error = "Непідтримуваний метод стиснення switch.7z";
            if (!job->tls_detail[0]) entry_detail(job, "switch.7z", detail);
        }
    }
    archive_read_free(reader);
    return error;
}

#define PORT_JOURNAL_REFUSED "Порт не встановлено: попереднє встановлення порту перервано, і його не вдалося " \
    "завершити. Резервні копії збережено. Нічого не змінено."

// The journal of the files this install writes or replaces (none: no
// journal, *written stays false). The replaced records are those
// check_port_assets() read; publish_port_asset() replaces nothing else.
static const char *write_port_journal(const PortAssets *assets, const PortLedger *ledger, const char *owner,
                                      const char *staging, bool committed, bool *written) {
    PortJournalLine *lines = calloc(assets->count, sizeof(*lines));
    char (*backups)[BACKUP_PATH] = calloc(assets->count, sizeof(*backups));
    size_t count = 0;
    bool ok = lines && backups;
    for (size_t i = 0; ok && i < assets->count; ++i) {
        const ExtractedFile *output = &assets->files[i];
        if (output->action != PORT_WRITE && output->action != PORT_REPLACE) continue;
        PortJournalLine *line = &lines[count];
        line->replace = output->action == PORT_REPLACE;
        line->destination = output->destination;
        line->temporary = output->temporary;
        line->size = output->size;
        line->hash = output->hash;
        if (line->replace) {
            backup_path(backups[count], output);
            line->backup = backups[count];
            line->replaced = port_ledger_find(ledger, output->key);
            ok = line->replaced != NULL;
        }
        ++count;
    }
    if (ok && count) {
        PortJournal journal = {owner, staging, lines, count};
        ok = port_journal_write(&journal, committed);
        *written = *written || ok;
    }
    free(lines);
    free(backups);
    if (ok) return NULL;
    log_error("port journal not saved (%s)", committed ? "committed" : "publishing");
    return "Не вдалося записати журнал встановлення порту";
}

void unpacked_packages_free(UnpackedPackages *packages) {
    free(packages->paths);
    packages->paths = NULL;
    packages->count = 0;
}

const char *unpack_archive(FichierJob *job, const char *path, const char *directory,
                       UnpackedPackages *packages) {
    job->tls_detail[0] = 0;
    atomic_store(&job->received, 0);
    atomic_store(&job->total, 0);
    atomic_store(&job->streams, 0);
    atomic_store(&job->unpacking, true);
    struct archive *reader = archive_read_new();
    ExtractedFile *outputs = calloc(ARCHIVE_PACKAGE_LIMIT, sizeof(*outputs));
    char (*paths)[UNPACKED_PATH_SIZE] = NULL;
    PortAssets assets = {0};
    unsigned char *buffer = malloc(COPY_BUFFER);
    const char *error = "Не вдалося підготувати розархіватор";
    size_t count = 0;
    bool inspect_port = job->homebrew_port || job->local_unpack;
    bool has_port_files = false;
    char staging[OUTPUT_PATH];
    bool staged = false;
    PortLedger ledger = {0};
    size_t kept = 0;
    bool journal_written = false, ledger_saved = false;
    char journal_folder[PORT_JOURNAL_PATH_SIZE];
    // A journal an earlier install left is settled first; if it cannot be,
    // no port install may touch /switch until it is (packages still go).
    bool journal_blocked = inspect_port && !port_journal_recover(journal_folder);
    if (!reader || !outputs || !buffer) goto done;
    if (archive_read_support_format_rar(reader) != ARCHIVE_OK ||
        archive_read_support_format_rar5(reader) != ARCHIVE_OK ||
        archive_read_support_format_zip_seekable(reader) != ARCHIVE_OK ||
        archive_read_open_filename(reader, path, 256 * 1024) != ARCHIVE_OK) {
        error = "Не вдалося відкрити архів";
        goto done;
    }
    int directory_error = create_staging_directory(directory, staging);
    if (directory_error) {
        error = nxload_storage_error(directory_error, "Не вдалося створити тимчасову папку розпакування");
#ifdef __SWITCH__
        if (directory_error != ENAMETOOLONG)
            snprintf(job->tls_detail, sizeof(job->tls_detail), "mkdir · errno %d · FS 0x%08x",
                     directory_error, fsdevGetLastResult());
        else
#endif
            snprintf(job->tls_detail, sizeof(job->tls_detail), "mkdir · errno %d", directory_error);
        goto done;
    }
    staged = true;

    struct archive_entry *entry;
    int status = ARCHIVE_OK;
    error = NULL;
    while (!atomic_load(&job->cancelled) &&
           (status = archive_read_next_header(reader, &entry)) == ARCHIVE_OK) {
        const char *path_in_archive = archive_entry_pathname(entry);
        const char *base = archive_basename(path_in_archive);
        if (!base || archive_entry_filetype(entry) == AE_IFDIR) continue;
        const char *relative = inspect_port ? port_path(path_in_archive) : NULL;
        bool package = package_name(base);
        bool asset = relative && *relative && !package;
        bool port_archive = inspect_port && !strcasecmp(base, "switch.7z");
        if (asset || port_archive) {
            has_port_files = true;
            if (!job->install_after_download) continue;
        } else if (!package) continue;

        error = check_archive_entry(entry, asset && !port_archive);
        if (error) {
            entry_detail(job, "ARCHIVE", path_in_archive);
            break;
        }
        uint64_t size = (uint64_t)archive_entry_size(entry);
        if (port_archive) {
            ExtractedFile nested = {0};
            error = stage_entry(reader, job, &nested, staging, size, buffer, NULL);
            if (!error) error = unpack_port_7z(job, nested.temporary, staging, &assets, buffer);
            if (nested.temporary[0] && unlink(nested.temporary) && !error)
                error = "Не вдалося прибрати тимчасовий файл порту";
            if (error && !job->tls_detail[0] && !archive_error_string(reader))
                entry_detail(job, "ARCHIVE", path_in_archive);
            if (error) break;
            continue;
        }
        if (asset) {
            error = stage_port_asset(reader, job, &assets, staging, path_in_archive, relative, size, buffer);
            if (error && !archive_error_string(reader)) entry_detail(job, "SWITCH PATH", path_in_archive);
            if (error) break;
            continue;
        }
        if (count >= ARCHIVE_PACKAGE_LIMIT) {
            _Static_assert(ARCHIVE_PACKAGE_LIMIT == 256, "the text names the limit");
            error = "Забагато пакетів в одному архіві (понад 256)";
            break;
        }
        ExtractedFile *output = &outputs[count];
        if (!entry_name(path_in_archive, output->name, sizeof(output->name))) {
            error = "Неприпустимий шлях пакета в архіві";
            entry_detail(job, "ARCHIVE PATH", path_in_archive);
            break;
        }
        int n = snprintf(output->destination, sizeof(output->destination), "%s/%s", directory, output->name);
        if (n <= 0 || (size_t)n >= sizeof(output->destination) ||
            (!inspect_port && !unused_path(output->destination))) {
            error = "Пакет із такою назвою вже є або шлях недоступний";
            break;
        }
        for (size_t i = 0; i < count; ++i)
            if (!strcasecmp(outputs[i].name, output->name)) error = "В архіві повторюється назва пакета";
        if (error) break;
        ++count;
        error = stage_entry(reader, job, output, staging, size, buffer, NULL);
        if (error && !archive_error_string(reader)) entry_detail(job, "ARCHIVE", path_in_archive);
        if (error) break;
    }
    if (atomic_load(&job->cancelled)) error = "Розпакування скасовано";
    if (!error && status != ARCHIVE_EOF) error = "Архів пошкоджений, неповний або захищений";
    if (!error && !count) error = "В архіві немає пакета NSP, XCI, NSZ або XCZ";
    // Before anything is published, so a failure here only rolls back.
    if (!error && packages && !(paths = calloc(count, sizeof(*paths))))
        error = "Не вдалося підготувати розархіватор";
    for (size_t i = 0; !error && assets.count && i < count; ++i) {
        const char *ext = strrchr(outputs[i].name, '.');
        if (strcasecmp(ext, ".nsp") && strcasecmp(ext, ".xci"))
            error = "Для встановлення порту потрібен пакет NSP або XCI";
    }
    if (!error && assets.count && journal_blocked) {
        error = PORT_JOURNAL_REFUSED;
        entry_detail(job, "BACKUP", journal_folder);
    }
    if (!error && assets.count) {
        error = port_ledger_load(&ledger) ? check_port_assets(job, &assets, &ledger, buffer) :
                                            "Не вдалося підготувати розархіватор";
    }
    if (!error && assets.count)
        error = write_port_journal(&assets, &ledger, job->port_owner, staging, false, &journal_written);
    for (size_t i = 0; !error && i < count; ++i) {
        ExtractedFile *output = &outputs[i];
        if (!unused_path(output->destination)) {
            if (inspect_port && same_output(output, buffer, &job->cancelled)) continue;
            error = "Пакет із такою назвою вже є або шлях недоступний";
        } else if (rename(output->temporary, output->destination)) {
            error = "Не вдалося додати пакет до списку";
        } else {
            output->published = true;
        }
    }
    if (!error && assets.count) atomic_store(&job->copying_port_files, true);
    for (size_t i = 0; !error && i < assets.count; ++i) {
        ExtractedFile *output = &assets.files[i];
        error = publish_port_asset(output, job, buffer, &ledger);
        if (error) entry_detail(job, "SWITCH", output->destination);
    }
    if (atomic_load(&job->cancelled)) error = "Розпакування скасовано";
    if (!error && journal_written)
        error = write_port_journal(&assets, &ledger, job->port_owner, staging, true, &journal_written);
    if (!error && assets.count) kept = record_port_assets(&assets, &ledger, job->port_owner, &ledger_saved);

done:
    if (reader) {
        if (error && !job->tls_detail[0]) {
            const char *detail = archive_error_string(reader);
            if (detail && *detail) entry_detail(job, "libarchive", detail);
        }
        archive_read_free(reader);
    }
    if (packages && !error) {
        _Static_assert(sizeof(*paths) == sizeof(outputs->destination), "a destination fits a path");
        packages->paths = paths;
        paths = NULL;
        packages->count = count;
        packages->has_port_files = has_port_files;
        packages->kept = kept;
        for (size_t i = 0; i < count; ++i)
            strcpy(packages->paths[i], outputs[i].destination);
    }
    free(paths);
    bool settled = clean_outputs(assets.files, assets.count, &error, job);
    clean_outputs(outputs, count, &error, job);
    // The journal goes once every file is back (error) or every record and
    // backup is settled (success); otherwise recovery finishes it later.
    if (journal_written) {
        if (settled && (error || ledger_saved)) {
            if (!port_journal_remove()) log_error("port journal not removed: %s", PORT_JOURNAL_PATH);
        } else {
            log_error("port journal kept: %s", PORT_JOURNAL_PATH);
        }
    }
    if (staged) rmdir(staging);
    port_ledger_free(&ledger);
    atomic_store(&job->copying_port_files, false);
    free(buffer);
    return error;
}
