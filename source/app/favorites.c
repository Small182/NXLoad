#define _GNU_SOURCE
#include "favorites.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

size_t favorite_index(const char *key) {
    for (size_t i = 0; i < app.favorites_count; ++i)
        if (!strcasecmp(app.favorites[i], key)) return i;
    return app.favorites_count;
}

void load_favorites(void) {
    FILE *file = fopen(FAVORITES_PATH, "r");
    if (!file) file = fopen(FAVORITES_PATH ".prev", "r");
    if (!file) return;
    char key[CATALOG_TEXT + 2];
    while (fgets(key, sizeof(key), file)) {
        size_t length = strcspn(key, "\r\n");
        if (!length || length >= CATALOG_TEXT) continue;
        key[length] = 0;
        if (favorite_index(key) < app.favorites_count) continue;
        void *memory = realloc(app.favorites, (app.favorites_count + 1) * sizeof(*app.favorites));
        if (!memory) break;
        app.favorites = memory;
        strcpy(app.favorites[app.favorites_count++], key);
    }
    fclose(file);
}

void make_favorite_key(char key[CATALOG_TEXT], const char *title) {
    snprintf(key, CATALOG_TEXT, "%.191s", title);
    clean_catalog_title(key);
    for (char *c = key; *c; ++c)
        if (*c == '\n' || *c == '\r') *c = ' ';
}

bool set_favorite(const char *title) {
    char key[CATALOG_TEXT];
    make_favorite_key(key, title);
    if (!key[0] || !nxload_ensure_storage()) return false;
    size_t index = favorite_index(key);
    bool add = index == app.favorites_count;
    if (add) {
        void *memory = realloc(app.favorites, (app.favorites_count + 1) * sizeof(*app.favorites));
        if (!memory) return false;
        app.favorites = memory;
    }
    FILE *file = fopen(FAVORITES_PATH ".tmp", "w");
    if (!file) return false;
    bool ok = true;
    for (size_t i = 0; i < app.favorites_count && ok; ++i)
        if (i != index) ok = fprintf(file, "%s\n", app.favorites[i]) > 0;
    if (ok && add) ok = fprintf(file, "%s\n", key) > 0;
    if (ok) ok = !fflush(file) && !fsync(fileno(file));
    if (fclose(file)) ok = false;
    bool moved = false;
    if (ok && rename(FAVORITES_PATH ".tmp", FAVORITES_PATH)) {
        ok = errno == EEXIST &&
             (!unlink(FAVORITES_PATH ".prev") || errno == ENOENT);
        if (ok) {
            moved = !rename(FAVORITES_PATH, FAVORITES_PATH ".prev");
            ok = moved && !rename(FAVORITES_PATH ".tmp", FAVORITES_PATH);
        }
    }
    if (ok) unlink(FAVORITES_PATH ".prev");
    else if (moved) rename(FAVORITES_PATH ".prev", FAVORITES_PATH);
    if (!ok) {
        unlink(FAVORITES_PATH ".tmp");
        return false;
    }
    if (add) strcpy(app.favorites[app.favorites_count++], key);
    else {
        --app.favorites_count;
        memmove(app.favorites + index, app.favorites + index + 1,
                (app.favorites_count - index) * sizeof(*app.favorites));
    }
    return true;
}
