#include "net_failure.h"

#include <curl/curl.h>
#include <stdio.h>

#include "language.h"

static bool network_code(int code) {
    switch (code) {
    case CURLE_COULDNT_RESOLVE_HOST:
    case CURLE_COULDNT_RESOLVE_PROXY:
    case CURLE_COULDNT_CONNECT:
    case CURLE_OPERATION_TIMEDOUT:
    case CURLE_RECV_ERROR:
    case CURLE_SEND_ERROR:
    case CURLE_PARTIAL_FILE:
    case CURLE_GOT_NOTHING:
    case CURLE_SSL_CONNECT_ERROR:
    case CURLE_HTTP2:
    case CURLE_HTTP2_STREAM:
        return true;
    default:
        return false;
    }
}

NetFailure net_failure_classify(int curl_code, long http, bool sd_write,
                                char *buffer, size_t size) {
    if (sd_write) return (NetFailure){NET_KEEP_STORAGE, NET_TEXT_STORAGE};
    // A busy or failing server is temporary whatever curl made of its answer.
    if (http == 429) return (NetFailure){NET_KEEP_NETWORK, NET_TEXT_RATE_LIMIT};
    if (http == 408 || (http >= 500 && http <= 599))
        return (NetFailure){NET_KEEP_NETWORK, NET_TEXT_SERVER};
    if (curl_code == CURLE_OK) return (NetFailure){NET_FINAL, NULL};
    if (network_code(curl_code)) return (NetFailure){NET_KEEP_NETWORK, NET_TEXT_NETWORK};
    switch (curl_code) {
    case CURLE_PEER_FAILED_VERIFICATION:
        return (NetFailure){NET_FINAL, "Сертифікат файлового сервера не пройшов перевірку"};
    case CURLE_SSL_CACERT_BADFILE:
        return (NetFailure){NET_FINAL, "Не вдалося завантажити довірені сертифікати"};
    case CURLE_TOO_MANY_REDIRECTS:
        return (NetFailure){NET_FINAL, "Забагато перенаправлень до файлу"};
    default:
        break;
    }
    if (!buffer || !size) return (NetFailure){NET_FINAL, NULL};
    snprintf(buffer, size, tr(NET_TEXT_UNMAPPED), curl_code);
    return (NetFailure){NET_FINAL, buffer};
}
