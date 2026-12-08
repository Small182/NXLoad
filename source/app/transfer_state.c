#define _GNU_SOURCE
#include "transfer_state.h"

unsigned transfer_stage(void) {
    if (atomic_load(&app.download.installing)) return 2;
    if (atomic_load(&app.download.unpacking)) return 1;
    return 0;
}

bool network_download_active(void) {
    return app.download_busy && transfer_stage() == 0;
}

// Installing NSP writes to the console, not the download network.
// Keep one low-priority image request alive so game covers can load.
bool cover_install_active(void) {
    return app.download_busy && transfer_stage() == 2 &&
           !app.active_transfer.app_update;
}

bool update_in_progress(void) {
    return app.update_ready || (app.download_busy && app.active_transfer.app_update);
}

bool update_waiting_for_install(void) {
    return app.update_ready || (app.download_busy && app.active_transfer.app_update &&
                               atomic_load(&app.download.update_received));
}

void update_download_speed(void) {
    if (app.download_busy) {
        unsigned stage = transfer_stage();
        uint64_t now = SDL_GetTicks64();
        // Restored bytes count toward progress, not the current transfer speed.
        // For unpack/install stages keep the existing progress-based estimator.
        uint64_t bytes = atomic_load(stage == 0 ? &app.download.transferred :
                                     &app.download.received);
        if (stage != app.speed_stage || bytes < app.previous_bytes) {
            app.speed = 0;
            app.speed_stage = stage;
            app.previous_bytes = bytes;
            app.speed_time = now;
        } else if (now - app.speed_time >= 500) {
            double sample = (bytes - app.previous_bytes) * 1000.0 / (now - app.speed_time);
            app.speed = sample && app.speed ? 0.7 * app.speed + 0.3 * sample : sample;
            app.previous_bytes = bytes;
            app.speed_time = now;
        }
    }
}
