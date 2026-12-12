#ifndef NXLOAD_LOG_H
#define NXLOAD_LOG_H

#include <stddef.h>

// Session log on the microSD card: NXLOAD_APP_DIR "/log.txt".
//
// log_open() keeps the LOG_KEEP_SESSIONS - 1 previous sessions as log.1.txt
// (the last one) ... log.4.txt and starts a new log.txt. Each line is
// "[HH:MM:SS +S.mmms] LEVEL text": wall-clock time, seconds since
// log_open(), level. INFO and ERROR are always written, DEBUG
// only when NXLOAD_APP_DIR "/debug.flag" exists at log_open(). A session
// writes at most LOG_MAX_BYTES; past that one "log truncated" line and
// nothing more. ERROR lines and log_close() are fsync'ed.
//
// The calls are thread-safe and never fail: if the file cannot be opened or
// written, logging turns itself off and the app goes on as without a log.
//
// Privacy: a line never carries more of a URL than "scheme://host" (no
// user, path, query or fragment) nor any other "?query"; everything after
// "token", "cookie" or "authorization" followed by ':' or '=' (also as a
// quoted JSON key), after "Bearer " or from a GitHub token prefix (ghp_,
// github_pat_, ...) on is replaced by "<hidden>"; control characters become
// spaces. Callers still must not pass secrets.

#define LOG_MAX_BYTES (256 * 1024)
#define LOG_KEEP_SESSIONS 5

void log_open(void);
void log_close(void);
// fsync what was written so far (before a step that may crash the process).
void log_sync(void);
void log_info(const char *format, ...) __attribute__((format(printf, 1, 2)));
void log_error(const char *format, ...) __attribute__((format(printf, 1, 2)));
void log_debug(const char *format, ...) __attribute__((format(printf, 1, 2)));
// The bytes of text that fit in max without cutting a UTF-8 character, for
// "%.*s" (a log line stays short: the callers cut free text to a few dozen).
int log_cut(const char *text, size_t max);

#endif
