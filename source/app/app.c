#define _GNU_SOURCE
#include "app.h"

App app;

/* While main.c is split into modules, App and DownloadRequest (saved by
 * value in downloads.queue) must keep their size. The values are those of
 * main.c at 29856ed: the Switch build and the macOS arm64 build used for
 * refactoring checks, plus DEF-1b's DownloadRequest.port_owner (64 bytes per
 * request; the queue file changed to NXLDQ003 and still reads NXLDQ002), plus
 * F1's FichierJob fields keep_queued, stage_archive, curl_code and message
 * (200 bytes; FichierJob is not saved, the queue file is unchanged). */
#if defined(__SWITCH__)
_Static_assert(sizeof(App) == 82526776, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2560, "DownloadRequest changed size");
#elif defined(__APPLE__) && defined(__aarch64__)
_Static_assert(sizeof(App) == 82526296, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2560, "DownloadRequest changed size");
#endif
