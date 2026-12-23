#include <curl/curl.h>
#include "fichier.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
CURL *__real_curl_easy_init(void);
static struct curl_slist *route;
CURL *__wrap_curl_easy_init(void) {
    CURL *c = __real_curl_easy_init();
    curl_easy_setopt(c, CURLOPT_CONNECT_TO, route);
    curl_easy_setopt(c, CURLOPT_PROXY, "");
    return c;
}
int main(int argc, char **argv) {
    if (argc < 3) return 2;
    curl_global_init(CURL_GLOBAL_DEFAULT);
    route = curl_slist_append(NULL, argv[1]);
    FichierJob job = { .url = argv[2], .romshq = true, .romshq_id = "41" };
    fichier_download(&job);
    printf("%s | %ld | %s | %lu\n", job.result, job.http, job.path, (unsigned long)job.received);
    curl_slist_free_all(route);
    curl_global_cleanup();
    return strcmp(job.result, "Download saved") != 0;
}
