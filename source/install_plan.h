#ifndef NXLOAD_INSTALL_PLAN_H
#define NXLOAD_INSTALL_PLAN_H

/* The install plan of an NSP/XCI package without libnx, so Mac unit tests
 * build it: the package's file table, its content metas (CNMT), the order
 * they install in, the NCAs each one needs and the bytes they take.
 * install.c does the system calls around it. */

#include "install.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#define PLAN_ENTRY_LIMIT 1024
#define PLAN_HEADER_LIMIT (1024 * 1024)
#define PLAN_META_LIMIT 64

enum {
    PLAN_META_APPLICATION = 0x80,
    PLAN_META_PATCH = 0x81,
    PLAN_META_ADDON = 0x82,
};

enum { PLAN_CONTENT_META = 0, PLAN_CONTENT_DELTA = 6 };

typedef struct {
    uint64_t offset, size;
    const char *name;
    uint8_t id[16];
} PlanEntry;

typedef struct {
    char *names;
    PlanEntry *entries;
    size_t count;
    /* Entries named *.cnmt.nca, in file order; meta_count counts every one,
       also those past PLAN_META_LIMIT. */
    size_t metas[PLAN_META_LIMIT];
    size_t meta_count;
} PlanPackage;

/* The layout of libnx's NcmContentInfo (install.c asserts it). */
typedef struct {
    uint8_t id[16];
    uint32_t size_low;
    uint8_t size_high, attr, type, id_offset;
} PlanContentInfo;

typedef struct {
    PlanContentInfo info;
    uint8_t hash[32];
    size_t entry; /* its package entry, set by plan_match */
} PlanContent;

typedef struct {
    size_t entry; /* its .cnmt.nca */
    uint64_t id, application_id;
    uint32_t version;
    uint8_t type;
    unsigned char *blob; /* the content meta database value */
    size_t blob_size;
    PlanContent *contents; /* without the Patch's delta fragments */
    size_t content_count;
    bool skip; /* already installed */
} PlanMeta;

bool plan_card_header(FILE *file, unsigned char header[64], uint64_t *base);
/* Reads the file table (NSP) or the secure partition's (XCI): false when it
   is not one, has a broken entry, or no content meta. */
bool plan_read_package(FILE *file, InstallFormat format, PlanPackage *pkg);
void plan_free_package(PlanPackage *pkg);
const PlanEntry *plan_find_name(const PlanPackage *pkg, const char *name);
void plan_hex_id(char out[33], const void *id);
uint64_t plan_content_size(const PlanContentInfo *info);

/* Checks a CNMT read from meta entry `entry` and builds its database value;
   detail gets a line about it for the error screen. Free with plan_free_meta. */
const char *plan_parse_cnmt(const PlanPackage *pkg, size_t entry, const unsigned char *data, size_t size,
                            InstallFormat format, PlanMeta *meta, char *detail, size_t detail_size);
void plan_free_meta(PlanMeta *meta);
/* The package entry of a content, or NULL when the package lacks it. */
const PlanEntry *plan_match(const PlanPackage *pkg, const PlanContentInfo *info);

/* Application, then Patch, then AddOnContent; file order inside one kind. */
void plan_order(const PlanMeta *metas, size_t count, size_t *order);
/* Bytes the metas not skipped still need on the card: their NCAs not in
   `existing` (indexed by entry), each counted once. */
uint64_t plan_needed(const PlanPackage *pkg, const PlanMeta *metas, size_t count, const bool *existing);
/* Bytes the progress bar covers for the metas not skipped: their NCAs. */
uint64_t plan_content_bytes(const PlanPackage *pkg, const PlanMeta *metas, size_t count);

/* INST-1 result texts, built with the caller's translate (tr): the line of a
   multi-part success, «Встановлено на microSD · гра, оновлення v65536, 2 DLC ·
   уже було: оновлення v65536», and of a part that failed after others were
   on the card, «Встановлено 2 з 3 частин. DLC: <error>». */
typedef const char *(*PlanTranslate)(const char *text);
void plan_summary(char *out, size_t size, const PlanMeta *metas, const size_t *order, size_t count,
                  PlanTranslate translate);
void plan_partial(char *out, size_t size, size_t done, size_t count, uint8_t type, const char *error,
                  PlanTranslate translate);

#endif
