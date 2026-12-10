#ifndef NET_FAILURE_H
#define NET_FAILURE_H

#include <stdbool.h>
#include <stddef.h>

/*
 * Whether a failed transfer may stay in the queue, and what the screen says.
 *
 * KEEP_NETWORK and KEEP_STORAGE leave the item as the paused active transfer
 * with its .part and range journal: A resumes it, Y cancels it. FINAL removes
 * it from the queue with its message. The curl code and its strerror belong in
 * the log only; the screen gets one of the texts below.
 */
typedef enum {
    NET_FINAL,
    NET_KEEP_NETWORK,
    NET_KEEP_STORAGE
} NetFailureKind;

typedef struct {
    NetFailureKind kind;
    /* Ukrainian source text, shown through tr(). NULL for a final HTTP
       answer: the caller keeps its own host-specific final text. */
    const char *text;
} NetFailure;

#define NET_TEXT_NETWORK "Збій мережі. Завантажене збережено · A — повторити"
#define NET_TEXT_SERVER "Сервер тимчасово недоступний. Завантажене збережено · A — повторити"
/* The same failures before anything was saved. */
#define NET_TEXT_NETWORK_NONE "Збій мережі · A — повторити"
#define NET_TEXT_SERVER_NONE "Сервер тимчасово недоступний · A — повторити"
#define NET_TEXT_STORAGE "Не вдалося записати на microSD. Звільни місце або перевір картку · A — продовжити"
#define NET_TEXT_RATE_LIMIT "Файловий сервер обмежив кількість запитів · A — повторити"
#define NET_TEXT_UNMAPPED "Помилка мережі (код %d)"

/*
 * curl_code: a CURLcode (0 when the request itself completed).
 * http: the HTTP status of the answer, 0 for none.
 * sd_write: writing to microSD failed (space, card or file size).
 * buffer: receives the text of a curl code with no mapping, «Помилка мережі
 * (код N)», already translated; text then points into buffer.
 */
NetFailure net_failure_classify(int curl_code, long http, bool sd_write,
                                char *buffer, size_t size);

static inline bool net_failure_keep(NetFailure failure) {
    return failure.kind != NET_FINAL;
}

#endif
