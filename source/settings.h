#ifndef NXLOAD_SETTINGS_H
#define NXLOAD_SETTINGS_H

#include <stdbool.h>
#include <time.h>

#include "catalog.h"

typedef struct {
    bool install_default;
    bool delete_rar, delete_nsp;
    bool auto_catalog, source_enabled[CATALOG_SOURCE_COUNT], light_theme, english;
    bool default_sort_newest;
    /* How many times «+» has shown the «Вийти: B» toast: 0..EXIT_HINT_SHOWS. */
    unsigned exit_hint_shown;
    time_t catalog_checked[CATALOG_SOURCE_COUNT];
} Settings;

#define EXIT_HINT_SHOWS 3u

Settings load_settings(void);
bool save_settings(const Settings *s);
bool daily_check_due(time_t now, time_t checked);

#endif
