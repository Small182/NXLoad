#ifndef NXLOAD_RANGE_H
#define NXLOAD_RANGE_H

#include "fichier.h"

typedef struct {
    const char *url;
    const char *referer;
    const char *ca_path;
} RangeSource;

typedef struct {
    uint64_t length;
    char etag[160];
    char disposition[256];
    long status;
    int curl_code; // the probe's curl code: a network failure is not a refusal of ranges
} RangeInfo;

typedef enum {
    RANGE_OK,
    RANGE_RETRY_SINGLE,
    RANGE_INTERRUPTED,
    RANGE_RATE_LIMIT,
    RANGE_SD_ERROR,
    // The network or the server failed (retries spent); the journal is intact
    // and job->curl_code / job->http say what failed.
    RANGE_NETWORK
} RangeResult;

bool range_probe(const RangeSource *source, FichierJob *job, RangeInfo *info);
RangeResult range_download(const RangeSource *source, const RangeInfo *info, FichierJob *job, int fd, const char *partial_path);

#endif
