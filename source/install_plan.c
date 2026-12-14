#define _GNU_SOURCE
#include "install_plan.h"

#include <inttypes.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define CARD_KEY_AREA_SIZE 0x1000

typedef struct {
    uint64_t records_start, names_start, data_start, data_size;
    size_t count, stride, names_size;
} PackageFs;

/* The CNMT file's own header. */
typedef struct {
    uint64_t id;
    uint32_t version;
    uint8_t type, platform;
    uint16_t extended_size, contents, dependencies;
    uint8_t attributes, reserved_attributes[3];
    uint32_t required_download_version;
    uint8_t reserved[4];
} PackagedMeta;

/* libnx's NcmContentMetaHeader: the start of the database value. */
typedef struct {
    uint16_t extended_header_size, content_count, content_meta_count;
    uint8_t attributes, storage_id;
} MetaHeader;

_Static_assert(sizeof(PackagedMeta) == 32, "Invalid CNMT header size");
_Static_assert(sizeof(MetaHeader) == 8, "Invalid content meta header size");
_Static_assert(sizeof(PlanContentInfo) == 0x18, "Invalid content info size");

#define PACKAGED_INFO_SIZE 0x38 /* hash[32] + content info */
#define META_INFO_SIZE 0x10     /* NcmContentMetaInfo */
#define PLATFORM_NX 0

static bool ends_with(const char *name, const char *suffix) {
    size_t n = strlen(name), s = strlen(suffix);
    return n >= s && !strcasecmp(name + n - s, suffix);
}

static uint32_t u32le(const unsigned char *data) {
    return (uint32_t)data[0] | (uint32_t)data[1] << 8 |
           (uint32_t)data[2] << 16 | (uint32_t)data[3] << 24;
}

static uint64_t u64le(const unsigned char *data) {
    return u32le(data) | (uint64_t)u32le(data + 4) << 32;
}

static bool read_at(FILE *file, uint64_t offset, void *out, size_t size) {
    return !fseeko(file, (off_t)offset, SEEK_SET) && fread(out, 1, size, file) == size;
}

bool plan_card_header(FILE *file, unsigned char header[64], uint64_t *base) {
    for (*base = 0; *base <= CARD_KEY_AREA_SIZE; *base += CARD_KEY_AREA_SIZE)
        if (read_at(file, *base + 0x100, header, 64) && !memcmp(header, "HEAD", 4)) return true;
    return false;
}

static int hex_digit(unsigned char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

static bool content_id(const char *name, uint8_t id[16]) {
    if (strlen(name) != (ends_with(name, ".cnmt.nca") ? 41u : 36u)) return false;
    for (size_t i = 0; i < 16; ++i) {
        int high = hex_digit(name[2 * i]), low = hex_digit(name[2 * i + 1]);
        if (high < 0 || low < 0) return false;
        id[i] = (uint8_t)(high * 16 + low);
    }
    return true;
}

static bool read_package_fs(FILE *file, uint64_t offset, uint64_t size, bool hfs, PackageFs *fs) {
    unsigned char header[16];
    if (size < sizeof(header) || !read_at(file, offset, header, sizeof(header)) ||
        memcmp(header, hfs ? "HFS0" : "PFS0", 4)) return false;
    fs->count = u32le(header + 4);
    fs->names_size = u32le(header + 8);
    fs->stride = hfs ? 64 : 24;
    if (!fs->count || fs->count > PLAN_ENTRY_LIMIT || !fs->names_size || fs->names_size > PLAN_HEADER_LIMIT)
        return false;
    size_t header_size = sizeof(header) + fs->stride * fs->count + fs->names_size;
    if (header_size > size) return false;
    fs->records_start = offset + sizeof(header);
    fs->names_start = fs->records_start + fs->stride * fs->count;
    fs->data_start = offset + header_size;
    fs->data_size = size - header_size;
    return true;
}

static bool read_fs_entry(FILE *file, const PackageFs *fs, const char *names, size_t i, PlanEntry *entry) {
    unsigned char record[64];
    if (!read_at(file, fs->records_start + fs->stride * i, record, fs->stride)) return false;
    uint64_t offset = u64le(record), length = u64le(record + 8);
    uint32_t name_offset = u32le(record + 16);
    if (offset > fs->data_size || length > fs->data_size - offset || name_offset >= fs->names_size)
        return false;
    const char *name = names + name_offset;
    if (!*name || !memchr(name, 0, fs->names_size - name_offset)) return false;
    entry->offset = fs->data_start + offset;
    entry->size = length;
    entry->name = name;
    return true;
}

static bool read_xci_secure(FILE *file, uint64_t file_size, PackageFs *secure) {
    // XCI CardHeader identifies the root HFS0, which holds the secure HFS0.
    unsigned char header[64];
    uint64_t base;
    if (!plan_card_header(file, header, &base)) return false;
    uint64_t offset = u64le(header + 0x30), header_size = u64le(header + 0x38);
    if (offset < 0x200 || base > file_size || offset > file_size - base) return false;
    offset += base;
    PackageFs root;
    if (!read_package_fs(file, offset, file_size - offset, true, &root) ||
        root.data_start - offset != header_size) return false;
    char *names = malloc(root.names_size);
    if (!names) return false;
    bool valid = read_at(file, root.names_start, names, root.names_size);
    bool found = false;
    for (size_t i = 0; valid && i < root.count; ++i) {
        PlanEntry partition;
        valid = read_fs_entry(file, &root, names, i, &partition);
        if (!valid || strcmp(partition.name, "secure")) continue;
        valid = !found && read_package_fs(file, partition.offset, partition.size, true, secure);
        found = true;
    }
    free(names);
    return valid && found;
}

bool plan_read_package(FILE *file, InstallFormat format, PlanPackage *pkg) {
    if (fseeko(file, 0, SEEK_END)) return false;
    off_t size = ftello(file);
    if (size < 0) return false;
    PackageFs fs;
    bool valid = format == INSTALL_XCI ? read_xci_secure(file, (uint64_t)size, &fs) :
                 read_package_fs(file, 0, (uint64_t)size, false, &fs);
    if (!valid) return false;
    pkg->count = fs.count;
    pkg->names = malloc(fs.names_size);
    pkg->entries = calloc(pkg->count, sizeof(*pkg->entries));
    if (!pkg->names || !pkg->entries || !read_at(file, fs.names_start, pkg->names, fs.names_size))
        return false;
    for (size_t i = 0; i < pkg->count; ++i) {
        PlanEntry *e = &pkg->entries[i];
        if (!read_fs_entry(file, &fs, pkg->names, i, e)) return false;
        for (size_t j = 0; j < i; ++j) {
            const PlanEntry *previous = &pkg->entries[j];
            if (!strcasecmp(previous->name, e->name) ||
                (e->size && previous->size && e->offset < previous->offset + previous->size &&
                 previous->offset < e->offset + e->size)) return false;
        }
        if (!ends_with(e->name, ".nca")) continue;
        if (!e->size || e->size >= (UINT64_C(1) << 40) || !content_id(e->name, e->id)) return false;
        if (ends_with(e->name, ".cnmt.nca")) {
            if (pkg->meta_count < PLAN_META_LIMIT) pkg->metas[pkg->meta_count] = i;
            ++pkg->meta_count;
        }
    }
    return pkg->meta_count > 0;
}

void plan_free_package(PlanPackage *pkg) {
    free(pkg->names);
    free(pkg->entries);
    pkg->names = NULL;
    pkg->entries = NULL;
}

const PlanEntry *plan_find_name(const PlanPackage *pkg, const char *name) {
    for (size_t i = 0; i < pkg->count; ++i)
        if (!strcasecmp(pkg->entries[i].name, name)) return &pkg->entries[i];
    return NULL;
}

void plan_hex_id(char out[33], const void *id) {
    static const char digits[] = "0123456789abcdef";
    const unsigned char *bytes = id;
    for (size_t i = 0; i < 16; ++i) {
        out[i * 2] = digits[bytes[i] >> 4];
        out[i * 2 + 1] = digits[bytes[i] & 15];
    }
    out[32] = 0;
}

uint64_t plan_content_size(const PlanContentInfo *info) {
    return (uint64_t)info->size_high << 32 | info->size_low;
}

const char *plan_parse_cnmt(const PlanPackage *pkg, size_t entry, const unsigned char *data, size_t size,
                            InstallFormat format, PlanMeta *meta, char *detail, size_t detail_size) {
    PackagedMeta h;
    if (size < sizeof(h)) return "Некоректний розмір файлу CNMT";
    memcpy(&h, data, sizeof(h));
    size_t extended = sizeof(h) + h.extended_size;
    size_t dependencies = extended + (size_t)h.contents * PACKAGED_INFO_SIZE;
    size_t end = dependencies + (size_t)h.dependencies * META_INFO_SIZE;
    snprintf(detail, detail_size,
             "CNMT · ID %016" PRIx64 " · type 0x%02x · platform %u · ext %u · %u NCA",
             h.id, (unsigned)h.type, (unsigned)h.platform,
             (unsigned)h.extended_size, (unsigned)h.contents);
    if (h.platform != PLATFORM_NX) return "Непідтримувана платформа в CNMT";
    if (h.type != PLAN_META_APPLICATION && h.type != PLAN_META_PATCH &&
        h.type != PLAN_META_ADDON) return "Непідтримуваний тип вмісту в CNMT";
    if (!h.contents || h.contents >= PLAN_ENTRY_LIMIT || end > size || h.extended_size < 16 ||
        h.extended_size % _Alignof(PlanContentInfo))
        return "Некоректний заголовок або список NCA у CNMT";
    const unsigned char *extra = data + sizeof(h);
    meta->entry = entry;
    meta->id = h.id;
    meta->version = h.version;
    meta->type = h.type;
    meta->application_id = h.type == PLAN_META_APPLICATION ? h.id : u64le(extra);
    // Standalone homebrew NSPs can use the custom application ID range allowed by hacBrewPack.
    const uint64_t max_id = format == INSTALL_NSP && h.type == PLAN_META_APPLICATION ?
        UINT64_C(0x0fffffffffffffff) : UINT64_C(0x01ffffffffffffff);
    if (meta->application_id < UINT64_C(0x0100000000010000) ||
        meta->application_id > max_id) return "Непідтримуваний Title ID у CNMT";
    if (h.type == PLAN_META_PATCH && h.id != (meta->application_id | UINT64_C(0x800)))
        return "Title ID оновлення не відповідає базовій грі";
    if (h.type == PLAN_META_ADDON &&
        (h.id & ~UINT64_C(0xfff)) != (meta->application_id | UINT64_C(0x1000)))
        return "Title ID DLC не відповідає базовій грі";

    size_t actual = 0;
    for (size_t i = 0; i < h.contents; ++i) {
        const unsigned char *info = data + extended + i * PACKAGED_INFO_SIZE + 32;
        if (h.type != PLAN_META_PATCH || info[offsetof(PlanContentInfo, type)] != PLAN_CONTENT_DELTA) ++actual;
    }
    MetaHeader header = {
        .extended_header_size = h.extended_size, .content_count = (uint16_t)(actual + 1),
        .content_meta_count = h.dependencies, .attributes = h.attributes,
    };
    meta->blob_size = sizeof(header) + h.extended_size + (actual + 1) * sizeof(PlanContentInfo) +
                      (end - dependencies);
    meta->blob = malloc(meta->blob_size);
    meta->contents = actual ? calloc(actual, sizeof(*meta->contents)) : NULL;
    if (!meta->blob || (actual && !meta->contents)) return "Бракує пам’яті для встановлення";
    const PlanEntry *own = &pkg->entries[entry];
    PlanContentInfo self = {.type = PLAN_CONTENT_META};
    memcpy(self.id, own->id, sizeof(self.id));
    self.size_low = (uint32_t)(own->size & 0xffffffff);
    self.size_high = (uint8_t)(own->size >> 32);
    unsigned char *out = meta->blob;
    memcpy(out, &header, sizeof(header));
    out += sizeof(header);
    memcpy(out, extra, h.extended_size);
    out += h.extended_size;
    memcpy(out, &self, sizeof(self));
    out += sizeof(self);
    for (size_t i = 0; i < h.contents; ++i) {
        const unsigned char *packaged = data + extended + i * PACKAGED_INFO_SIZE;
        PlanContentInfo info;
        memcpy(&info, packaged + 32, sizeof(info));
        if (h.type == PLAN_META_PATCH && info.type == PLAN_CONTENT_DELTA) continue;
        memcpy(out, &info, sizeof(info));
        out += sizeof(info);
        PlanContent *content = &meta->contents[meta->content_count++];
        content->info = info;
        memcpy(content->hash, packaged, sizeof(content->hash));
    }
    memcpy(out, data + dependencies, end - dependencies);
    return NULL;
}

void plan_free_meta(PlanMeta *meta) {
    free(meta->blob);
    free(meta->contents);
    meta->blob = NULL;
    meta->contents = NULL;
    meta->content_count = 0;
}

const PlanEntry *plan_match(const PlanPackage *pkg, const PlanContentInfo *info) {
    char hex[33], name[37];
    plan_hex_id(hex, info->id);
    snprintf(name, sizeof(name), "%s.nca", hex);
    const PlanEntry *e = plan_find_name(pkg, name);
    return e && e->size == plan_content_size(info) ? e : NULL;
}

static int type_rank(uint8_t type) {
    return type == PLAN_META_APPLICATION ? 0 : type == PLAN_META_PATCH ? 1 : 2;
}

void plan_order(const PlanMeta *metas, size_t count, size_t *order) {
    size_t n = 0;
    for (int rank = 0; rank < 3; ++rank)
        for (size_t i = 0; i < count; ++i)
            if (type_rank(metas[i].type) == rank) order[n++] = i;
}

uint64_t plan_needed(const PlanPackage *pkg, const PlanMeta *metas, size_t count, const bool *existing) {
    bool counted[PLAN_ENTRY_LIMIT] = {0};
    uint64_t needed = 0;
    for (size_t m = 0; m < count; ++m) {
        if (metas[m].skip) continue;
        for (size_t i = 0; i < metas[m].content_count; ++i) {
            size_t e = metas[m].contents[i].entry;
            if (e >= pkg->count || counted[e] || existing[e]) continue;
            counted[e] = true;
            needed += pkg->entries[e].size;
        }
    }
    return needed;
}

uint64_t plan_content_bytes(const PlanPackage *pkg, const PlanMeta *metas, size_t count) {
    uint64_t total = 0;
    for (size_t m = 0; m < count; ++m) {
        if (metas[m].skip) continue;
        for (size_t i = 0; i < metas[m].content_count; ++i)
            if (metas[m].contents[i].entry < pkg->count) total += pkg->entries[metas[m].contents[i].entry].size;
    }
    return total;
}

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
                       bool skipped, PlanTranslate translate) {
    unsigned addons = 0;
    bool first = true;
    for (size_t k = 0; k < count; ++k) {
        const PlanMeta *m = &metas[order[k]];
        if (m->skip != skipped) continue;
        if (m->type == PLAN_META_ADDON) { ++addons; continue; }
        if (m->type == PLAN_META_PATCH)
            append(out, size, "%s%s v%u", first ? "" : ", ", translate("оновлення"), m->version);
        else append(out, size, "%s%s", first ? "" : ", ", translate("гра"));
        first = false;
    }
    if (addons == 1) append(out, size, "%sDLC", first ? "" : ", ");
    else if (addons) append(out, size, "%s%u DLC", first ? "" : ", ", addons);
}

void plan_summary(char *out, size_t size, const PlanMeta *metas, const size_t *order, size_t count,
                  PlanTranslate translate) {
    snprintf(out, size, "%s · ", translate("Встановлено на microSD"));
    list_parts(out, size, metas, order, count, false, translate);
    for (size_t m = 0; m < count; ++m)
        if (metas[m].skip) {
            append(out, size, " · %s ", translate("уже було:"));
            list_parts(out, size, metas, order, count, true, translate);
            break;
        }
}

void plan_partial(char *out, size_t size, size_t done, size_t count, uint8_t type, const char *error,
                  PlanTranslate translate) {
    snprintf(out, size, translate("Встановлено %zu з %zu частин. %s: %s"), done, count,
             translate(part_kind(type)), translate(error));
}
