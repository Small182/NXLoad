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
