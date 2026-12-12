#define _GNU_SOURCE
#include "log.h"

#include <ctype.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "storage.h"

#define LOG_PATH NXLOAD_APP_DIR "/log.txt"
#define LOG_DEBUG_FLAG NXLOAD_APP_DIR "/debug.flag"
#define LOG_LINE 1024

static const char truncated_line[] = "log truncated\n";

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static FILE *file;
static bool debug_on;
static bool truncated;
static size_t written;
static struct timespec started;
// Under the lock: no allocation while writing.
static char message[LOG_LINE], clean[LOG_LINE], line[LOG_LINE + 64];
// The stream's buffer, so stdio does not allocate one on the first write.
static char stream_buffer[4096];

// Called with the lock held. The file is closed and logging stays off.
static void turn_off(void) {
    if (file) fclose(file);
    file = NULL;
}

// fflush, then fsync. Only a failing fflush counts: a card or device that
// cannot fsync still gets the lines.
static bool sync_file(void) {
    if (fflush(file) != 0) return false;
    (void)fsync(fileno(file));
    return true;
}

void log_open(void) {
    pthread_mutex_lock(&lock);
    turn_off();
    written = 0;
    truncated = false;
    clock_gettime(CLOCK_MONOTONIC, &started);
    // The folders the app creates anyway (nxload_ensure_storage); the log may
    // start before that.
    mkdir(NXLOAD_SWITCH_DIR, 0777);
    mkdir(NXLOAD_APP_DIR, 0777);
    // Keep LOG_KEEP_SESSIONS sessions: log.txt and, older, log.1.txt ...
    // log.4.txt. Shift them from the oldest on; rename() onto an existing
    // file fails on the Switch card, so the target is removed first. Errors
    // are ignored: a missing or stuck file only leaves a gap.
    const char *sessions[] = {
        LOG_PATH, NXLOAD_APP_DIR "/log.1.txt", NXLOAD_APP_DIR "/log.2.txt", NXLOAD_APP_DIR "/log.3.txt",
        NXLOAD_APP_DIR "/log.4.txt",
    };
    _Static_assert(sizeof(sessions) / sizeof(*sessions) == LOG_KEEP_SESSIONS, "one name per kept session");
    for (int i = LOG_KEEP_SESSIONS - 1; i > 0; --i) {
        unlink(sessions[i]);
        rename(sessions[i - 1], sessions[i]);
    }
    file = fopen(LOG_PATH, "w");
    if (file) setvbuf(file, stream_buffer, _IOFBF, sizeof(stream_buffer));
    // The time zone is read now, not in the first log line.
    time_t now = time(NULL);
    struct tm local;
    localtime_r(&now, &local);
    debug_on = file && access(LOG_DEBUG_FLAG, F_OK) == 0;
    pthread_mutex_unlock(&lock);
}

void log_close(void) {
    pthread_mutex_lock(&lock);
    if (file && !sync_file()) turn_off();
    turn_off();
    pthread_mutex_unlock(&lock);
}

void log_sync(void) {
    pthread_mutex_lock(&lock);
    if (file && !sync_file()) turn_off();
    pthread_mutex_unlock(&lock);
}

static bool starts_with_word(const char *at, const char *word) {
    for (; *word; ++at, ++word)
        if (tolower((unsigned char)*at) != *word) return false;
    return true;
}

static bool is_space(char c) {
    return isspace((unsigned char)c);
}

// Appends to clean (under the lock), never past its end.
static void put(size_t *out, char c) {
    if (*out + 1 < sizeof(clean)) clean[(*out)++] = c;
}

static void put_text(size_t *out, const char *text) {
    while (*text) put(out, *text++);
}

// A secret's label at `at`: "token", "cookie" or "authorization" (also
// inside a longer name such as access_token or X-Auth-Token, plural, or as
// a quoted JSON key), then ':' or '='. Returns where the value starts.
static const char *secret_value(const char *at) {
    static const char *const labels[] = {"authorization", "cookie", "token"};
    for (size_t i = 0; i < sizeof(labels) / sizeof(*labels); ++i) {
        if (!starts_with_word(at, labels[i])) continue;
        const char *p = at + strlen(labels[i]);
        if (*p == 's' || *p == 'S') ++p;
        while (*p == '"' || *p == '\'' || is_space(*p)) ++p;
        if (*p == ':' || *p == '=') return p + 1;
    }
    return NULL;
}

// A secret without a label: a bearer credential or a GitHub token.
static bool bare_secret(const char *at) {
    static const char *const prefixes[] = {"ghp_", "gho_", "ghu_", "ghs_", "ghr_", "github_pat_"};
    if (starts_with_word(at, "bearer") && is_space(at[6])) return true;
    for (size_t i = 0; i < sizeof(prefixes) / sizeof(*prefixes); ++i)
        if (!strncmp(at, prefixes[i], strlen(prefixes[i]))) return true;
    return false;
}

// message -> clean:
// - "scheme://user@host/path?query#part" becomes "scheme://host" (the last
//   '@' before a space ends the user part);
// - after a secret's label or at a bare secret the rest of the line becomes
//   "<hidden>";
// - any other "?..." up to a space (a query without a scheme) becomes
//   "<hidden>";
// - control characters (new lines among them) become spaces, so a message
//   is one line and cannot forge another.
static void scrub(void) {
    size_t out = 0;
    const char *at = message;
    while (*at) {
        if (!strncmp(at, "://", 3)) {
            const char *end = at + 3;
            while (*end && !is_space(*end)) ++end;
            const char *host = at + 3;
            for (const char *p = host; p < end; ++p)
                if (*p == '@') host = p + 1;
            put_text(&out, "://");
            while (host < end && *host != '/' && *host != '?' && *host != '#') put(&out, *host++);
            at = end;
            continue;
        }
        const char *value = secret_value(at);
        if (value) {
            while (at < value) put(&out, *at++);
            put_text(&out, " <hidden>");
            break;
        }
        if (bare_secret(at)) {
            put_text(&out, "<hidden>");
            break;
        }
        if (*at == '?' && at[1] && !is_space(at[1])) {
            put_text(&out, "<hidden>");
            while (*at && !is_space(*at)) ++at;
            continue;
        }
        put(&out, iscntrl((unsigned char)*at) ? ' ' : *at);
        ++at;
    }
    clean[out] = '\0';
}

static void write_line(const char *level, bool sync, const char *format, va_list args) {
    pthread_mutex_lock(&lock);
    if (!file || truncated || (level[0] == 'D' && !debug_on)) {
        pthread_mutex_unlock(&lock);
        return;
    }
    vsnprintf(message, sizeof(message), format, args);
    scrub();
    struct timespec now;
    clock_gettime(CLOCK_MONOTONIC, &now);
    long long ms = (long long)(now.tv_sec - started.tv_sec) * 1000 + (now.tv_nsec - started.tv_nsec) / 1000000;
    time_t wall = time(NULL);
    struct tm local;
    if (!localtime_r(&wall, &local)) memset(&local, 0, sizeof(local));
    int length = snprintf(line, sizeof(line), "[%02d:%02d:%02d +%lld.%03llds] %-5s %s\n", local.tm_hour,
                          local.tm_min, local.tm_sec, ms / 1000, ms % 1000, level, clean);
    if (length < 0) length = 0;
    if ((size_t)length >= sizeof(line)) {
        length = (int)sizeof(line) - 1;
        line[length - 1] = '\n';
    }
    const char *text = line;
    size_t size = (size_t)length;
    if (written + size + sizeof(truncated_line) - 1 > LOG_MAX_BYTES) {
        text = truncated_line;
        size = sizeof(truncated_line) - 1;
        truncated = true;
        sync = true;
    }
    if (fwrite(text, 1, size, file) != size || (sync ? !sync_file() : fflush(file) != 0)) {
        turn_off();
    } else {
        written += size;
    }
    pthread_mutex_unlock(&lock);
}

void log_info(const char *format, ...) {
    va_list args;
    va_start(args, format);
    write_line("INFO", false, format, args);
    va_end(args);
}

void log_error(const char *format, ...) {
    va_list args;
    va_start(args, format);
    write_line("ERROR", true, format, args);
    va_end(args);
}

void log_debug(const char *format, ...) {
    va_list args;
    va_start(args, format);
    write_line("DEBUG", false, format, args);
    va_end(args);
}

int log_cut(const char *text, size_t max) {
    size_t n = strlen(text);
    if (n <= max) return (int)n;
    while (max && ((unsigned char)text[max] & 0xC0) == 0x80) --max;
    return (int)max;
}
