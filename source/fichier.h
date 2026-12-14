#ifndef FICHIER_H
#define FICHIER_H

#include <stdatomic.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#define FICHIER_INPUT_CAPACITY 256
#define DLARCHIVE_ID_CAPACITY 64
#define MEGAUP_FILE_HOST "e13.megaupdownup.org"
#define BUNNY_NSWGF_URL "https://nswgf.com/a-pretty-odd-bunny-nintendo-switch-nsp-xci-nsz-download-free/"

typedef struct {
    atomic_bool cancelled;
    atomic_bool pause_requested;
    atomic_bool unpacking;
    atomic_bool copying_port_files;
    atomic_bool installing;
    atomic_bool yield_for_game_requests;
    atomic_bool update_received;
    atomic_uint_fast64_t received;
    // Only bytes newly received during this transfer (excludes restored data).
    atomic_uint_fast64_t transferred;
    atomic_uint_fast64_t total;
    atomic_uint streams;
    atomic_uint waiting;
    // INST-1: the part of a multi-part package being installed, packed by
    // install.c (INSTALL_PART_*): part, part count, meta type, meta version.
    atomic_uint_fast64_t install_part;
    const char *result;
    long http;
    long api_http;
    uint64_t avg_speed;
    char tls_detail[128];
    char install_error[192];
    char dbi_file[FICHIER_INPUT_CAPACITY];
    char path[256];
    const char *url;
    bool resume_blocked;
    // A temporary failure (network, busy server, microSD write): the item stays
    // the paused active transfer with its .part; A resumes it, Y cancels it.
    bool keep_queued;
    // Set by the worker before it unpacks a downloaded file (keep_local_stage).
    bool stage_archive;
    // RETRY-1: keep_queued for a network cause (not a microSD write); the
    // main loop may start the transfer again by itself (app/auto_retry.h).
    bool keep_network;
    int curl_code;     // the failing curl code, for the log and net_failure_classify
    char message[192]; // a formatted result text; result may point here
    bool install_summary; // INST-1: message holds the parts a package installed
    bool megaup;
    bool dlarchive;
    bool datanodes;
    bool romshq;
    bool local_unpack;
    bool local_install;
    bool install_after_download;
    bool homebrew_port;
    bool app_update, update_staged;
    bool delete_rar, delete_nsp;
    const char *dlarchive_id;
    const char *romshq_id;
    const char *port_owner; // the request's owner id of a homebrew port, "" for none
} FichierJob;

void fichier_download(FichierJob *job);
/* NXLOAD_DOWNLOAD_DIR "/.nxload-<hash>.part": the partial file of a download. */
void fichier_partial_path(char out[256], const char *url, const char *id);
void fichier_discard_partial(const char *url, const char *id);
/* Bytes on microSD of the files fichier_discard_partial() removes (the part
 * file and its metadata); 0 when none exists, at least 1 when any does. */
uint64_t fichier_partial_bytes(const char *url, const char *id);

/* The result fichier_download sets when the file is complete on the card; the
 * worker unpacks and installs only after it, and the screen shows "saved". */
#define FICHIER_RESULT_SAVED "Download saved"

static inline bool fichier_job_saved(const FichierJob *job)
{
    return !strcmp(job->result, FICHIER_RESULT_SAVED);
}

#endif
