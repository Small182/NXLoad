#define _GNU_SOURCE
#include "header.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "language.h"
#include "app/app.h"
#include "ui/draw.h"

void update_header_status(uint64_t now, bool battery_service) {
    if (now < app.header_status_at) return;
    app.header_status_at = now + 5000;

    u32 charge = 0;
    app.battery_percent = battery_service && R_SUCCEEDED(psmGetBatteryChargePercentage(&charge)) &&
                          charge <= 100 ? (int)charge : -1;

    FsFileSystem *sd = fsdevGetDeviceFileSystem("sdmc");
    s64 available = 0, capacity = 0;
    app.sd_known = sd && R_SUCCEEDED(fsFsGetFreeSpace(sd, "/", &available)) &&
                   R_SUCCEEDED(fsFsGetTotalSpace(sd, "/", &capacity)) &&
                   capacity > 0 && available >= 0 && available <= capacity;
    app.sd_free = app.sd_known ? (uint64_t)available : 0;
    app.sd_capacity = app.sd_known ? (uint64_t)capacity : 0;
}

/* «SD: 118/256 ГБ»: whole decimal gigabytes (§3.5), the same width as before. */
static void sd_status(char *out, size_t size) {
    const uint64_t gigabyte = UINT64_C(1000000000);
    if (!app.sd_known) {
        snprintf(out, size, "SD: —");
        return;
    }
    snprintf(out, size, "SD: %" PRIu64 "/%" PRIu64 " %s", app.sd_free / gigabyte,
             (app.sd_capacity + gigabyte / 2) / gigabyte, tr("ГБ"));
}

void draw_header(void) {
    const bool downloads = app.screen == DOWNLOADS;
    const bool library = app.screen == LIBRARY;
    /* README §3.1 selected (the current place): an accent bar, no fill. */
    if (app.settings_open)
        rect(SETTINGS_X, TOP_Y + TOP_HEIGHT - 3, SETTINGS_END - SETTINGS_X, 3, theme.accent);

    if (library && !app.settings_open) {
        char status[48];
        sd_status(status, sizeof(status));
        right_text(app.normal, status, HEADER_ACTION_X - SD_STATUS_WIDTH - SD_STATUS_GAP,
                   32, SD_STATUS_WIDTH, theme.text2);
        icon_circle(HEADER_ACTION_X + 17, 42, 8, 2, theme.text);
        for (int i = 0; i < 3; ++i)
            SDL_RenderDrawLine(app.renderer, HEADER_ACTION_X + 22 + i, 47, HEADER_ACTION_X + 28 + i, 53);
        text(app.normal, "Пошук", HEADER_ACTION_X + 35, 32, HEADER_ACTION_WIDTH - 39, theme.text);
    } else if (downloads || app.settings_open) {
        right_text(app.normal, "‹ Назад", COMPACT_BACK_X + 8, 32, COMPACT_BACK_WIDTH - 16, theme.text);
    } else {
        right_text(app.normal, "‹ Назад", HEADER_ACTION_X + 8, 32, HEADER_ACTION_WIDTH - 16, theme.text);
    }
    if (!downloads && !app.settings_open) {
        const int arrow_x = DOWNLOADS_X + 28, arrow_y = TOP_ICON_Y;
        bool blink = app.download_busy && !app.active_transfer.app_update &&
                     SDL_GetTicks64() % 1600 < 800;
        SDL_Color icon = blink ? theme.accent : theme.text;
        if (app.download_busy && !app.active_transfer.app_update && !blink) icon = theme.text2;
        rect(arrow_x - 4, arrow_y, 9, 16, icon);
        for (int i = 0; i < 13; ++i)
            rect(arrow_x - 12 + i, arrow_y + 14 + i, 25 - 2 * i, 1, icon);
    }

    const int gear_x = SETTINGS_X + 31, gear_y = 47;
    static const SDL_Point teeth[] = {{0,-11}, {8,-8}, {11,0}, {8,8},
                                      {0,11}, {-8,8}, {-11,0}, {-8,-8}};
    icon_circle(gear_x, gear_y, 11, 6, theme.text);
    for (size_t i = 0; i < sizeof(teeth) / sizeof(teeth[0]); ++i)
        rect(gear_x + teeth[i].x - 2, gear_y + teeth[i].y - 2, 5, 5, theme.text);
    if (app.update_ready) icon_circle(gear_x + 16, gear_y - 14, 4, 4, theme.accent);

    if (app.battery_percent >= 0) {
        const int x = SETTINGS_END + (BATTERY_WIDTH - 17) / 2, y = TOP_ICON_Y + 3;
        const int fill = (app.battery_percent * 16 + 99) / 100;
        rect(x + 5, TOP_ICON_Y, 7, 3, theme.text);
        rect(x, y, 17, 24, theme.text);
        rect(x + 3, y + 3, 11, 18, theme.background);
        rect(x + 4, y + 20 - fill, 9, fill, theme.text);
    }
}
