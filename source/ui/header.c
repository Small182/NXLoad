#define _GNU_SOURCE
#include "header.h"

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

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
    const uint64_t gigabyte = UINT64_C(1000000000);
    if (sd && R_SUCCEEDED(fsFsGetFreeSpace(sd, "/", &available)) &&
        R_SUCCEEDED(fsFsGetTotalSpace(sd, "/", &capacity)) &&
        capacity > 0 && available >= 0 && available <= capacity) {
        snprintf(app.sd_status, sizeof(app.sd_status), "SD: %" PRIu64 "/%" PRIu64 "Gb",
                 (uint64_t)available / gigabyte, ((uint64_t)capacity + gigabyte / 2) / gigabyte);
    } else {
        strcpy(app.sd_status, "SD: —");
    }
}

void draw_header(void) {
    const bool focused = !app.settings_open;
    const bool downloads = app.screen == DOWNLOADS;
    const bool library = app.screen == LIBRARY;
    if (focused && app.top_focus == TOP_SEARCH) {
        const int x = downloads ? COMPACT_BACK_X : HEADER_ACTION_X;
        const int width = downloads ? COMPACT_BACK_WIDTH : HEADER_ACTION_WIDTH;
        rect(x, TOP_Y, width, TOP_HEIGHT, selected);
    }
    if (focused && app.top_focus == TOP_DOWNLOADS)
        rect(DOWNLOADS_X, TOP_Y, 57, TOP_HEIGHT, selected);
    if ((focused && app.top_focus == TOP_SETTINGS) || app.settings_open)
        rect(SETTINGS_X, TOP_Y, SETTINGS_END - SETTINGS_X, TOP_HEIGHT, selected);

    if (library && !app.settings_open) {
        right_text(app.normal, app.sd_status, HEADER_ACTION_X - SD_STATUS_WIDTH - SD_STATUS_GAP,
                   32, SD_STATUS_WIDTH, gray);
        icon_circle(HEADER_ACTION_X + 17, 42, 8, 2, white);
        for (int i = 0; i < 3; ++i)
            SDL_RenderDrawLine(app.renderer, HEADER_ACTION_X + 22 + i, 47, HEADER_ACTION_X + 28 + i, 53);
        text(app.normal, "Пошук", HEADER_ACTION_X + 35, 32, HEADER_ACTION_WIDTH - 39, white);
    } else if (downloads || app.settings_open) {
        right_text(app.normal, "‹ Назад", COMPACT_BACK_X + 8, 32, COMPACT_BACK_WIDTH - 16, white);
    } else {
        right_text(app.normal, "‹ Назад", HEADER_ACTION_X + 8, 32, HEADER_ACTION_WIDTH - 16, white);
    }
    if (!downloads && !app.settings_open) {
        const int arrow_x = DOWNLOADS_X + 28, arrow_y = TOP_ICON_Y;
        bool blink = app.download_busy && !app.active_transfer.app_update &&
                     SDL_GetTicks64() % 1600 < 800;
        SDL_Color icon = blink ? blue : white;
        if (app.download_busy && !app.active_transfer.app_update && !blink) icon = gray;
        rect(arrow_x - 4, arrow_y, 9, 16, icon);
        for (int i = 0; i < 13; ++i)
            rect(arrow_x - 12 + i, arrow_y + 14 + i, 25 - 2 * i, 1, icon);
    }

    const int gear_x = SETTINGS_X + 31, gear_y = 47;
    static const SDL_Point teeth[] = {{0,-11}, {8,-8}, {11,0}, {8,8},
                                      {0,11}, {-8,8}, {-11,0}, {-8,-8}};
    icon_circle(gear_x, gear_y, 11, 6, white);
    for (size_t i = 0; i < sizeof(teeth) / sizeof(teeth[0]); ++i)
        rect(gear_x + teeth[i].x - 2, gear_y + teeth[i].y - 2, 5, 5, white);
    if (app.update_ready) icon_circle(gear_x + 16, gear_y - 14, 4, 4, blue);

    if (app.battery_percent >= 0) {
        const int x = SETTINGS_END + (BATTERY_WIDTH - 17) / 2, y = TOP_ICON_Y + 3;
        const int fill = (app.battery_percent * 16 + 99) / 100;
        rect(x + 5, TOP_ICON_Y, 7, 3, white);
        rect(x, y, 17, 24, white);
        rect(x + 3, y + 3, 11, 18, background);
        rect(x + 4, y + 20 - fill, 9, fill, white);
    }
}
