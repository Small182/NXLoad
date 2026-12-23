#ifndef NXLOAD_RANGE_H
#define NXLOAD_RANGE_H

#include "fichier.h"
#include <curl/curl.h>

typedef struct {
    const char *url;
    const char *referer;
    const char *ca_path;
    CURLSH *cookies;
} RangeSource;

typedef struct {
    uint64_t length;
    char etag[160];
    char disposition[256];
    long status;
} RangeInfo;

typedef enum {
    RANGE_OK,
    RANGE_RETRY_SINGLE,
    RANGE_INTERRUPTED,
    RANGE_RATE_LIMIT,
    RANGE_SD_ERROR
} RangeResult;

typedef struct {
    long status;
    uint64_t first, last, total;
    bool valid_range, encoded, has_etag, textual;
    char etag[sizeof(((RangeInfo *)0)->etag)];
    char disposition[sizeof(((RangeInfo *)0)->disposition)];
} RangeResponse;

size_t range_header(char *data, size_t size, size_t count, void *ptr);
bool range_probe_result(const RangeResponse *response, size_t count, RangeInfo *info);
bool range_probe(const RangeSource *source, FichierJob *job, RangeInfo *info);
RangeResult range_download(const RangeSource *source, const RangeInfo *info, FichierJob *job, int fd, const char *partial_path);

#endif
