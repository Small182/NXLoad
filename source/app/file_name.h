#ifndef NXLOAD_APP_FILE_NAME_H
#define NXLOAD_APP_FILE_NAME_H

#include <stdbool.h>
#include <stddef.h>

/* What a saved file's name says about it (design README §2.7, Збережені):
 * "Example Adventure [0100A1B2C3D40000][v0].nsp" is the game «Example
 * Adventure», a base game, version 0, NSP. A pure function of the name: no
 * file is opened. A name it cannot read keeps the raw name. */
enum file_kind { FILE_KIND_NONE, FILE_KIND_BASE, FILE_KIND_UPDATE, FILE_KIND_DLC, FILE_KIND_ARCHIVE };

typedef struct {
    char name[256];     /* the game, without the ID, brackets and extension; else the raw name */
    char title_id[17];  /* 16 hex digits, or empty */
    char version[24];   /* "v65536" as the name gives it (with or without the v), or empty */
    char display[16];   /* "1.3.0" only when the name itself carries it, or empty */
    char format[8];     /* "NSP", "XCI", "NSZ", "XCZ", "RAR", "ZIP", or empty */
    enum file_kind kind;
} FileName;

void parse_file_name(const char *file, FileName *out);
/* The grey line under the name: «Base · v0», «Update · v65536 (1.3.0)»,
 * «Архів» (translated), or empty when the name says nothing. */
void file_name_detail(const FileName *name, char *out, size_t size);

#endif
