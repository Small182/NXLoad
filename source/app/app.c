#define _GNU_SOURCE
#include "app.h"

App app;

/* While main.c is split into modules, App and DownloadRequest (saved by
 * value in downloads.queue) must keep their size. The values are those of
 * main.c at 29856ed: the Switch build and the macOS arm64 build used for
 * refactoring checks. */
#if defined(__SWITCH__)
_Static_assert(sizeof(App) == 82524904, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2496, "DownloadRequest changed size");
#elif defined(__APPLE__) && defined(__aarch64__)
_Static_assert(sizeof(App) == 82524424, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2496, "DownloadRequest changed size");
#endif
