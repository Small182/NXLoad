#define _GNU_SOURCE
#include "language.h"
#include "install.h"
#include "install_plan.h"
#include "platform/log.h"

#include <switch.h>
#include <inttypes.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define CNMT_LIMIT (16 * 1024 * 1024)
#define COPY_BUFFER (256 * 1024)
#define CNMT_HEADER_SIZE 32

/* The package's file table and plan (install_plan.c), and what this run did
   to each entry on the card. */
typedef struct {
    NcmContentId id;
    NcmPlaceHolderId placeholder;
    bool pending, registered, selected;
} EntryState;

typedef struct {
    FILE *file;
    PlanPackage plan;
    EntryState *state;
    bool *existing;
} Package;

_Static_assert(sizeof(PlanContentInfo) == sizeof(NcmContentInfo), "PlanContentInfo mirrors NcmContentInfo");
_Static_assert(offsetof(PlanContentInfo, size_low) == offsetof(NcmContentInfo, size_low) &&
               offsetof(PlanContentInfo, type) == offsetof(NcmContentInfo, content_type),
               "PlanContentInfo mirrors NcmContentInfo");

static bool ends_with(const char *name, const char *suffix) {
    size_t n = strlen(name), s = strlen(suffix);
    return n >= s && !strcasecmp(name + n - s, suffix);
}

static uint32_t u32le(const unsigned char *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static bool read_at(FILE *file, uint64_t offset, void *out, size_t size) {
    return !fseeko(file, (off_t)offset, SEEK_SET) && fread(out, 1, size, file) == size;
}

InstallFormat install_format(const char *path) {
    if (ends_with(path, ".nsp")) return INSTALL_NSP;
    if (ends_with(path, ".xci")) return INSTALL_XCI;
    if (ends_with(path, ".nsz") || ends_with(path, ".xcz")) return INSTALL_UNKNOWN;
    FILE *file = fopen(path, "rb");
    if (!file) return INSTALL_UNKNOWN;
    unsigned char header[64];
    uint64_t base;
    InstallFormat format = read_at(file, 0, header, 4) && !memcmp(header, "PFS0", 4) ? INSTALL_NSP :
                           plan_card_header(file, header, &base) ? INSTALL_XCI : INSTALL_UNKNOWN;
    fclose(file);
    return format;
}

static NcmContentMetaKey meta_key(const PlanMeta *meta) {
    return (NcmContentMetaKey){.id = meta->id, .version = meta->version, .type = meta->type};
}

static const char *service_error(FichierJob *job, const char *message, Result rc) {
    snprintf(job->install_error, sizeof(job->install_error), "%s (0x%08x)", tr(message), rc);
    return job->install_error;
}

static const char *prepare_entry(NcmContentStorage *sd, Package *pkg, size_t index, FichierJob *job) {
    bool *existing = &pkg->existing[index];
    Result rc = ncmContentStorageHas(sd, existing, &pkg->state[index].id);
    if (R_SUCCEEDED(rc) && *existing) {
        s64 size = 0;
        rc = ncmContentStorageGetSizeFromContentId(sd, &size, &pkg->state[index].id);
        if (R_SUCCEEDED(rc) && (size < 0 || (uint64_t)size != pkg->plan.entries[index].size))
            return "Розмір наявного NCA відрізняється від пакета";
    }
    return R_FAILED(rc) ? service_error(job, "Не вдалося перевірити сховище", rc) : NULL;
}

static const char *write_content(NcmContentStorage *sd, Package *pkg, size_t index,
                                 const u8 *expected, void *buffer, FichierJob *job) {
    const PlanEntry *source = &pkg->plan.entries[index];
    EntryState *entry = &pkg->state[index];
    FILE *file = pkg->file;
    if (!pkg->existing[index]) {
        Result rc = ncmContentStorageGeneratePlaceHolderId(sd, &entry->placeholder);
        if (R_SUCCEEDED(rc))
            rc = ncmContentStorageCreatePlaceHolder(sd, &entry->id, &entry->placeholder, (s64)source->size);
        if (R_FAILED(rc)) return service_error(job, "Не вдалося виділити місце для NCA", rc);
        entry->pending = true;
    }
    if (fseeko(file, (off_t)source->offset, SEEK_SET)) return "Не вдалося прочитати пакет";
    Sha256Context sha;
    sha256ContextCreate(&sha);
    for (uint64_t position = 0; position < source->size;) {
        if (atomic_load(&job->cancelled)) return "Встановлення скасовано";
        size_t length = source->size - position < COPY_BUFFER ?
            (size_t)(source->size - position) : COPY_BUFFER;
        if (fread(buffer, 1, length, file) != length) return "Пакет неповний";
        sha256ContextUpdate(&sha, buffer, length);
        if (entry->pending) {
            Result rc = ncmContentStorageWritePlaceHolder(sd, &entry->placeholder, position, buffer, length);
            if (R_FAILED(rc)) return service_error(job, "Помилка запису NCA", rc);
        }
        position += length;
        atomic_fetch_add(&job->received, length);
    }
    u8 digest[SHA256_HASH_SIZE];
    sha256ContextGetHash(&sha, digest);
    if (memcmp(digest, entry->id.c, sizeof(entry->id.c)) ||
        (expected && memcmp(digest, expected, sizeof(digest))))
        return "Контрольна сума NCA не збігається";
    return NULL;
}

static Result register_content(NcmContentStorage *sd, EntryState *entry) {
    if (!entry->pending) return 0;
    Result rc = ncmContentStorageRegister(sd, &entry->id, &entry->placeholder);
    if (R_SUCCEEDED(rc)) {
        entry->pending = false;
        entry->registered = true;
    }
    return rc;
}

static const char *read_cnmt(NcmContentStorage *sd, const EntryState *meta,
                             unsigned char **data, size_t *size, FichierJob *job) {
    char path[FS_MAX_PATH];
    Result rc = ncmContentStorageGetPath(sd, path, sizeof(path), &meta->id);
    if (R_FAILED(rc)) return service_error(job, "Не вдалося прочитати CNMT", rc);

    FsFileSystem fs;
    rc = fsOpenFileSystemWithId(&fs, 0, FsFileSystemType_ContentMeta, path, FsContentAttributes_All);
    if (R_FAILED(rc)) return service_error(job, "Не вдалося прочитати CNMT", rc);

    FsDir dir;
    FsDirectoryEntry item;
    s64 count = 0;
    const char *error = NULL;
    path[0] = 0;
    rc = fsFsOpenDirectory(&fs, "/", FsDirOpenMode_ReadFiles, &dir);
    if (R_SUCCEEDED(rc)) {
        while (R_SUCCEEDED(rc = fsDirRead(&dir, &count, 1, &item)) && count == 1) {
            if (!ends_with(item.name, ".cnmt")) continue;
            if (path[0]) {
                error = "У метаданих пакета є кілька файлів CNMT";
                break;
            }
            if (strlen(item.name) >= sizeof(path) - 1) {
                error = "Назва файлу CNMT задовга";
                break;
            }
            path[0] = '/';
            strcpy(path + 1, item.name);
        }
        fsDirClose(&dir);
    }
    if (!error && R_SUCCEEDED(rc) && !path[0]) error = "У метаданих пакета немає файлу CNMT";
    if (!error && R_SUCCEEDED(rc)) {
        FsFile f;
        rc = fsFsOpenFile(&fs, path, FsOpenMode_Read, &f);
        if (R_SUCCEEDED(rc)) {
            s64 bytes = 0;
            rc = fsFileGetSize(&f, &bytes);
            if (R_SUCCEEDED(rc)) {
                if (bytes < CNMT_HEADER_SIZE || bytes > CNMT_LIMIT) {
                    error = "Некоректний розмір файлу CNMT";
                } else if (!(*data = malloc((size_t)bytes))) {
                    error = "Бракує пам’яті для встановлення";
                } else {
                    u64 copied = 0;
                    rc = fsFileRead(&f, 0, *data, (u64)bytes, FsReadOption_None, &copied);
                    if (R_SUCCEEDED(rc) && copied != (u64)bytes) error = "Файл CNMT неповний";
                    *size = (size_t)copied;
                }
            }
            fsFileClose(&f);
        }
    }
    fsFsClose(&fs);
    return R_FAILED(rc) ? service_error(job, "Не вдалося прочитати CNMT", rc) : error;
}

static Result add_application_record(Service *manager, const PlanMeta *meta) {
    const struct { u8 event; u8 padding[7]; u64 application_id; } request = {
        .event = 3, .application_id = meta->application_id,
    };
    const struct { NcmContentMetaKey key; u64 storage; } record = {
        .key = meta_key(meta), .storage = NcmStorageId_SdCard,
    };
    return serviceDispatchIn(manager, 16, request,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
            .buffers = {{&record, sizeof(record)}});
}

static const char *check_rights(NcmContentStorage *sd, Package *pkg, size_t index, FsRightsId *required,
                                 FichierJob *job) {
    const EntryState *e = &pkg->state[index];
    static const FsRightsId zero = {0};
    NcmRightsId id = {0};
    // A placeholder this part wrote, or a registered NCA (on the card before, or kept by an earlier part).
    Result rc = e->pending ?
        ncmContentStorageGetRightsIdFromPlaceHolderId(sd, &id, &e->placeholder, FsContentAttributes_All) :
        ncmContentStorageGetRightsIdFromContentId(sd, &id, &e->id, FsContentAttributes_All);
    if (R_FAILED(rc)) return service_error(job, "Система не змогла перевірити права NCA", rc);
    if (!memcmp(&id.rights_id, &zero, sizeof(zero))) return NULL;
    if (memcmp(required, &zero, sizeof(zero)) && memcmp(required, &id.rights_id, sizeof(zero)))
        return "Одна з частин пакета має кілька різних квитків. Встанови його через DBI.";
    *required = id.rights_id;
    return NULL;
}

static bool existing_ticket(Service *es, const FsRightsId *id, bool *exists) {
    for (unsigned kind = 0; kind < 2; ++kind) {
        u32 count = 0, written = 0;
        if (R_FAILED(serviceDispatchOut(es, 9 + kind, count)) || count > 65536) return false;
        if (!count) continue;
        FsRightsId *rights = calloc(count, sizeof(*rights));
        if (!rights) return false;
        Result rc = serviceDispatchOut(es, 11 + kind, written,
            .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_Out},
            .buffers = {{rights, count * sizeof(*rights)}});
        if (R_SUCCEEDED(rc) && written == count) {
            for (u32 i = 0; i < written; ++i)
                if (!memcmp(id, &rights[i], sizeof(*id))) { *exists = true; break; }
        }
        free(rights);
        if (R_FAILED(rc) || written != count) return false;
        if (*exists) break;
    }
    return true;
}

static const char *ensure_ticket(Service *es, const FsRightsId *id, Package *pkg,
                                  bool *imported, FichierJob *job) {
    static const FsRightsId zero = {0};
    if (!memcmp(id, &zero, sizeof(zero))) return NULL;
    // One session for all parts of the package; a ticket an earlier part imported counts as existing.
    Result rc = serviceIsActive(es) ? 0 : smGetService(es, "es");
    if (R_FAILED(rc)) return service_error(job, "Сервіс квитків недоступний", rc);
    bool exists = false;
    if (!existing_ticket(es, id, &exists)) return "Не вдалося перевірити наявні квитки";
    if (exists) return NULL;

    char hex[33], name[40];
    plan_hex_id(hex, id);
    snprintf(name, sizeof(name), "%s.tik", hex);
    const PlanEntry *ticket = plan_find_name(&pkg->plan, name);
    snprintf(name, sizeof(name), "%s.cert", hex);
    const PlanEntry *certificate = plan_find_name(&pkg->plan, name);
    unsigned char tik[0x400], cert[0x4000];
    if (!ticket || !certificate || ticket->size < 0x2c0 || ticket->size > sizeof(tik) ||
        !certificate->size || certificate->size > sizeof(cert) ||
        !read_at(pkg->file, ticket->offset, tik, (size_t)ticket->size) ||
        !read_at(pkg->file, certificate->offset, cert, (size_t)certificate->size))
        return "Пакет потребує дійсного квитка з сертифікатом";
    // RSA-2048/SHA-256 has a 0x140-byte signature block before the ticket body.
    if (u32le(tik) != 0x010004 || memcmp(tik + 0x140 + 0x160, id, sizeof(*id)))
        return "Квиток не відповідає правам пакета або має інший формат";
    if (atomic_load(&job->cancelled)) return "Встановлення скасовано";
    rc = serviceDispatch(es, 1,
         .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In,
                          SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
         .buffers = {{tik, (size_t)ticket->size}, {cert, (size_t)certificate->size}});
    if (R_FAILED(rc)) return service_error(job, "Система відхилила квиток", rc);
    *imported = true;
    return NULL;
}

/* INST-1: the parts of a package, for the result line. */
static const char *part_kind(uint8_t type) {
    return type == PLAN_META_APPLICATION ? "Гра" : type == PLAN_META_PATCH ? "Оновлення" : "DLC";
}

static void append(char *out, size_t size, const char *format, ...) __attribute__((format(printf, 3, 4)));
static void append(char *out, size_t size, const char *format, ...) {
    size_t used = strlen(out);
    if (used + 1 >= size) return;
    va_list args;
    va_start(args, format);
    vsnprintf(out + used, size - used, format, args);
    va_end(args);
}

/* «гра, оновлення v65536, 2 DLC»: the parts installed now (skipped false) or
   found on the card (skipped true), in install order. */
static void list_parts(char *out, size_t size, const PlanMeta *metas, const size_t *order, size_t count,
                       bool skipped) {
    unsigned addons = 0;
    bool first = true;
    for (size_t k = 0; k < count; ++k) {
        const PlanMeta *m = &metas[order[k]];
        if (m->skip != skipped) continue;
        if (m->type == PLAN_META_ADDON) { ++addons; continue; }
        if (m->type == PLAN_META_PATCH) append(out, size, "%s%s v%u", first ? "" : ", ", tr("оновлення"), m->version);
        else append(out, size, "%s%s", first ? "" : ", ", tr("гра"));
        first = false;
    }
    if (addons == 1) append(out, size, "%sDLC", first ? "" : ", ");
    else if (addons) append(out, size, "%s%u DLC", first ? "" : ", ", addons);
}

const char *install_package(FichierJob *job, const char *path, InstallFormat format) {
    const char *filename = strrchr(path, '/');
    filename = filename ? filename + 1 : path;
    snprintf(job->tls_detail, sizeof(job->tls_detail), "%.127s", filename);
    // INST-1 (decisions 8, 7a): DBI is offered for a package that failed with nothing installed;
    // the end of this function clears it on success, cancel or once a part is on the card.
    snprintf(job->dbi_file, sizeof(job->dbi_file), "%s", filename);
    job->install_summary = false;
    Package pkg = {.file = fopen(path, "rb")};
    if (!pkg.file) return "Не вдалося відкрити збережений пакет";
    PlanMeta *metas = NULL;
    size_t order[PLAN_META_LIMIT];
    size_t meta_count = 0, parts = 0, part = 0, kept = 0, skipped = 0;
    const PlanMeta *current = NULL;
    NcmContentMetaKey key = {0};
    NcmContentStorage sd = {0};
    NcmContentMetaDatabase db = {0};
    Service manager = {0}, es = {0};
    FsRightsId required = {0};
    bool ncm_ready = false, ns_ready = false, meta_written = false, imported = false;
    bool clean = true, installed = false;
    unsigned char *cnmt = NULL, *buffer = NULL;
    const char *error = format == INSTALL_XCI ? "Не вдалося прочитати розділ secure або метадані XCI" :
                         "Некоректний або непідтримуваний пакет NSP";
    atomic_store(&job->received, 0);
    atomic_store(&job->total, 0);
    atomic_store(&job->streams, 0);
    atomic_store(&job->install_part, 0);
    atomic_store(&job->unpacking, false);
    atomic_store(&job->installing, true);
    bool parsed = plan_read_package(pkg.file, format, &pkg.plan);
    if (pkg.plan.meta_count > PLAN_META_LIMIT) {
        snprintf(job->install_error, sizeof(job->install_error),
                 tr("Пакет містить %u частин — NXLoad встановлює до %u. Встанови його через DBI."),
                 (unsigned)pkg.plan.meta_count, (unsigned)PLAN_META_LIMIT);
        error = job->install_error;
        goto done;
    }
    if (!parsed) goto done;
    meta_count = pkg.plan.meta_count;
    pkg.state = calloc(pkg.plan.count, sizeof(*pkg.state));
    pkg.existing = calloc(pkg.plan.count, sizeof(*pkg.existing));
    metas = calloc(meta_count, sizeof(*metas));
    if (!pkg.state || !pkg.existing || !metas) goto done;
    for (size_t i = 0; i < pkg.plan.count; ++i)
        memcpy(pkg.state[i].id.c, pkg.plan.entries[i].id, sizeof(pkg.state[i].id.c));
    buffer = malloc(COPY_BUFFER);
    if (!buffer) { error = "Бракує пам’яті для встановлення"; goto done; }
    if (atomic_load(&job->cancelled)) { error = "Встановлення скасовано"; goto done; }
    Result rc = ncmInitialize();
    if (R_SUCCEEDED(rc)) {
        ncm_ready = true;
        rc = ncmOpenContentStorage(&sd, NcmStorageId_SdCard);
    }
    if (R_SUCCEEDED(rc)) rc = ncmOpenContentMetaDatabase(&db, NcmStorageId_SdCard);
    if (R_SUCCEEDED(rc)) {
        rc = nsInitialize();
        if (R_SUCCEEDED(rc)) {
            ns_ready = true;
            rc = nsGetApplicationManagerInterface(&manager);
        }
    }
    if (R_FAILED(rc)) {
        error = service_error(job, "Системний інсталятор або microSD недоступні", rc);
        goto done;
    }

    /* Pre-flight, in file order: every meta NCA is written, registered and
       parsed before any content, so a broken part refuses the whole package. */
    uint64_t total = 0;
    for (size_t m = 0; m < meta_count; ++m) {
        const size_t meta_entry = pkg.plan.metas[m];
        total += pkg.plan.entries[meta_entry].size;
        error = prepare_entry(&sd, &pkg, meta_entry, job);
        if (error) goto done;
        error = write_content(&sd, &pkg, meta_entry, NULL, buffer, job);
        if (error) goto done;
        rc = register_content(&sd, &pkg.state[meta_entry]);
        if (R_FAILED(rc)) { error = service_error(job, "Не вдалося відкрити метадані пакета", rc); goto done; }

        size_t cnmt_size = 0;
        error = read_cnmt(&sd, &pkg.state[meta_entry], &cnmt, &cnmt_size, job);
        if (!error) error = plan_parse_cnmt(&pkg.plan, meta_entry, cnmt, cnmt_size, format, &metas[m],
                                            job->tls_detail, sizeof(job->tls_detail));
        free(cnmt);
        cnmt = NULL;
        if (error) goto done;
        snprintf(job->tls_detail, sizeof(job->tls_detail), "%.127s", filename);
        for (size_t other = 0; other < m; ++other)
            if (metas[other].id == metas[m].id && metas[other].type == metas[m].type) {
                error = "У пакеті бракує NCA або є дублікати";
                goto done;
            }
        key = meta_key(&metas[m]);
        bool has = false;
        rc = ncmContentMetaDatabaseHas(&db, &has, &key);
        if (R_FAILED(rc)) { error = service_error(job, "Не вдалося перевірити встановлені версії", rc); goto done; }
        metas[m].skip = has;
        skipped += has;
        if (has && meta_count > 1) {
            log_info("install meta %zu/%zu: type 0x%02x id %016llx v%u skip", m + 1, meta_count,
                     metas[m].type, (unsigned long long)metas[m].id, metas[m].version);
        }
    }
    key = (NcmContentMetaKey){0};
    if (skipped == meta_count) {
        installed = true;
        error = "Ця версія вже встановлена на microSD";
        goto done;
    }
    plan_order(metas, meta_count, order);
    parts = meta_count - skipped;

    for (size_t m = 0; m < meta_count; ++m) {
        PlanMeta *meta = &metas[m];
        if (meta->skip) continue;
        // Within one part each NCA once; parts may share an NCA (the same id and size).
        for (size_t i = 0; i < pkg.plan.count; ++i) pkg.state[i].selected = false;
        for (size_t i = 0; i < meta->content_count; ++i) {
            const PlanEntry *e = plan_match(&pkg.plan, &meta->contents[i].info);
            const size_t index = e ? (size_t)(e - pkg.plan.entries) : 0;
            if (!e || pkg.state[index].selected) { error = "У пакеті бракує NCA або є дублікати"; goto done; }
            pkg.state[index].selected = true;
            meta->contents[i].entry = index;
            error = prepare_entry(&sd, &pkg, index, job);
            if (error) goto done;
        }
    }
    total += plan_content_bytes(&pkg.plan, metas, meta_count);
    const uint64_t needed = plan_needed(&pkg.plan, metas, meta_count, pkg.existing);

    s64 available = 0;
    rc = ncmContentStorageGetFreeSpaceSize(&sd, &available);
    if (R_FAILED(rc)) { error = service_error(job, "Не вдалося визначити вільне місце", rc); goto done; }
    if (available < 0 || (uint64_t)available < needed) {
        error = INSTALL_ERROR_NO_SPACE;
        goto done;
    }

    /* Each part is its own transaction: its NCAs, its ticket, its database
       record and its application record. A failure undoes only that part. */
    atomic_store(&job->total, total);
    for (size_t k = 0; k < meta_count; ++k) {
        const PlanMeta *meta = &metas[order[k]];
        if (meta->skip) continue;
        current = meta;
        ++part;
        key = meta_key(meta);
        required = (FsRightsId){0};
        if (parts > 1)
            atomic_store(&job->install_part, install_part_pack((unsigned)part, (unsigned)parts, meta->type,
                                                               meta->version));
        if (meta_count > 1)
            log_info("install meta %zu/%zu: type 0x%02x id %016llx v%u start", part, parts, meta->type,
                     (unsigned long long)meta->id, meta->version);
        if (atomic_load(&job->cancelled)) { error = "Встановлення скасовано"; goto done; }
        for (size_t i = 0; i < meta->content_count; ++i) {
            const size_t index = meta->contents[i].entry;
            error = write_content(&sd, &pkg, index, meta->contents[i].hash, buffer, job);
            if (error) goto done;
            error = check_rights(&sd, &pkg, index, &required, job);
            if (error) goto done;
        }
        if (atomic_load(&job->cancelled)) { error = "Встановлення скасовано"; goto done; }
        error = ensure_ticket(&es, &required, &pkg, &imported, job);
        if (error) goto done;

        for (size_t i = 0; i < meta->content_count; ++i) {
            rc = register_content(&sd, &pkg.state[meta->contents[i].entry]);
            if (R_FAILED(rc)) { error = service_error(job, "Не вдалося зареєструвати NCA", rc); goto done; }
        }
        rc = ncmContentMetaDatabaseSet(&db, &key, meta->blob, meta->blob_size);
        if (R_SUCCEEDED(rc)) {
            meta_written = true;
            rc = ncmContentMetaDatabaseCommit(&db);
        }
        if (R_SUCCEEDED(rc)) rc = add_application_record(&manager, meta);
        if (R_FAILED(rc)) { error = service_error(job, "Не вдалося завершити встановлення", rc); goto done; }

        // Kept: no later failure removes this part's NCAs, record or ticket.
        for (size_t i = 0; i <= meta->content_count; ++i) {
            const size_t index = i < meta->content_count ? meta->contents[i].entry : meta->entry;
            pkg.existing[index] = true;
            pkg.state[index].registered = false;
        }
        meta_written = imported = false;
        current = NULL;
        ++kept;
        if (meta_count > 1)
            log_info("install meta %zu/%zu: done", part, parts);
    }

done:
    if (error && current && meta_count > 1)
        log_error("install meta %zu/%zu: type 0x%02x id %016llx v%u failed", part, parts, current->type,
                  (unsigned long long)current->id, current->version);
    if (error && meta_written) {
        Result undo = ncmContentMetaDatabaseRemove(&db, &key);
        if (R_SUCCEEDED(undo)) undo = ncmContentMetaDatabaseCommit(&db);
        clean = R_SUCCEEDED(undo);
    }
    /* What this run left that no kept part owns: the failing part's NCAs and
       the meta NCAs of parts not installed (also of parts already on the card,
       after a success). */
    if (clean && pkg.state) {
        for (size_t i = 0; i < pkg.plan.count; ++i) {
            EntryState *e = &pkg.state[i];
            if (e->pending && R_FAILED(ncmContentStorageDeletePlaceHolder(&sd, &e->placeholder)) && error)
                clean = false;
            if (e->registered && R_FAILED(ncmContentStorageDelete(&sd, &e->id)) && error) clean = false;
        }
    }
    if (error && clean && imported && R_FAILED(serviceDispatch(&es, 3,
        .buffer_attrs = {SfBufferAttr_HipcMapAlias | SfBufferAttr_In},
        .buffers = {{&required, sizeof(required)}}))) clean = false;
    if (serviceIsActive(&es)) serviceClose(&es);
    if (serviceIsActive(&manager)) serviceClose(&manager);
    if (ns_ready) nsExit();
    if (serviceIsActive(&db.s)) ncmContentMetaDatabaseClose(&db);
    if (serviceIsActive(&sd.s)) ncmContentStorageClose(&sd);
    if (ncm_ready) ncmExit();
    atomic_store(&job->install_part, 0);
    const bool cancelled = atomic_load(&job->cancelled);
    const size_t done_parts = kept + skipped;
    if (error && cancelled && kept)
        log_info("install cancelled: %zu of %zu parts kept", kept, parts);
    if (!error && meta_count > 1) {
        // «Встановлено на microSD · гра, оновлення v65536, 2 DLC · уже було: оновлення v65536»
        snprintf(job->message, sizeof(job->message), "%s · ", tr("Встановлено на microSD"));
        list_parts(job->message, sizeof(job->message), metas, order, meta_count, false);
        if (skipped) {
            append(job->message, sizeof(job->message), " · %s ", tr("уже було:"));
            list_parts(job->message, sizeof(job->message), metas, order, meta_count, true);
        }
        job->install_summary = true;
    } else if (error && clean && !cancelled && done_parts && current) {
        // A part failed after others were installed: a failed row (not «Встановлено на microSD»), A retries
        // the rest; the parts on the card are skipped then.
        snprintf(job->message, sizeof(job->message), tr("Встановлено %zu з %zu частин. %s: %s"),
                 done_parts, meta_count, tr(part_kind(current->type)), tr(error));
        error = job->message;
    }
    fclose(pkg.file);
    plan_free_package(&pkg.plan);
    free(pkg.state);
    free(pkg.existing);
    for (size_t m = 0; metas && m < meta_count; ++m) plan_free_meta(&metas[m]);
    free(metas);
    free(cnmt);
    free(buffer);
    // A failed part after others went on the card is a failed row that A retries, not a DBI offer.
    if ((!error && clean) || installed || cancelled || (error && done_parts && current)) job->dbi_file[0] = 0;
    return clean ? error : "Встановлення перерване. Система не підтвердила очищення всіх записів.";
}
