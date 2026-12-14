#define _GNU_SOURCE
#include "app.h"

App app;

/* While main.c is split into modules, App and DownloadRequest (saved by
 * value in downloads.queue) must keep their size. The values are those of
 * main.c at 29856ed: the Switch build and the macOS arm64 build used for
 * refactoring checks, plus DEF-1b's DownloadRequest.port_owner (64 bytes per
 * request; the queue file changed to NXLDQ003 and still reads NXLDQ002), plus
 * F1's FichierJob fields keep_queued, stage_archive, curl_code and message
 * (200 bytes; FichierJob is not saved, the queue file is unchanged), plus
 * R4's SavedFile.bytes and the SD numbers in place of sd_status (+736 bytes on
 * both: 96 x 8 for the sizes, -32 for the header fields; App is not saved),
 * plus R5's GameFile.bytes, the game page marks and focus in place of the
 * tabs (+2416 bytes on both; GameFile is not saved), plus R5b's NXLDQ004
 * fields on DownloadRequest (+424 bytes, 26 copies in App: +11024 on both), and the «Інше джерело» focus (+24),
 * plus R6's Settings tab index (+8), plus TOK-1's footer glyph font (+8),
 * minus DEF-31's backlight state (-8: the screen-off picture keeps the backlight on),
 * plus INST-1's FichierJob.install_part (+8; install_summary fits the padding). */
#if defined(__SWITCH__)
_Static_assert(sizeof(App) == 82540992, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2984, "DownloadRequest changed size");
#elif defined(__APPLE__) && defined(__aarch64__)
_Static_assert(sizeof(App) == 82540512, "App changed size");
_Static_assert(sizeof(DownloadRequest) == 2984, "DownloadRequest changed size");
#endif
