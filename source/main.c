#define _GNU_SOURCE
#define SDL_MAIN_HANDLED
#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_image.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>
#include <dirent.h>
#include <ctype.h>
#include <inttypes.h>
#include <malloc.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

#include "catalog.h"
#include "cover_cache.h"
#include "game_info.h"
#include "install.h"
#include "storage.h"
#include "settings.h"
#include "novelty.h"
#include "platform/keyboard.h"
#include "platform/thread.h"
#include "platform/log.h"
#include "platform/safe_file.h"
#include "port_journal.h"
#include "language.h"
#include "unpack.h"
#include "updater.h"
#include "trailers.h"

#include "app/app.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/layout.h"
#include "ui/widgets.h"
#include "ui/header.h"
#include "ui/layers.h"
#include "app/favorites.h"
#include "app/queue_file.h"
#include "app/grid.h"
#include "app/view.h"
#include "app/transfer_state.h"
#include "app/power.h"
#include "app/covers.h"
#include "app/game_page.h"
#include "app/queue.h"
#include "app/saved.h"
#include "app/update_flow.h"
#include "app/jobs.h"
#include "ui/frame.h"
#include "ui/screen_library.h"
#include "ui/screen_settings.h"
#include "ui/screen_game.h"
#include "ui/screen_downloads.h"
#include "ui/dialogs.h"
#include "ui/input.h"
#include "ui/input_dialogs.h"
#include "ui/input_game.h"
#include "ui/input_downloads.h"
#include "ui/input_settings.h"
#include "ui/input_library.h"


static void apply_update_worker(void *arg) {
    bool *installed = arg;
    *installed = apply_update(app.update_target, app.staged_update_sha);
}

static TTF_Font *font_open(const PlFontData *font, int points) {
    SDL_RWops *memory = SDL_RWFromConstMem(font->address, font->size);
    return memory ? TTF_OpenFontRW(memory, 1, points) : NULL;
}

void nx_tls_threading_init(void);
void nx_tls_threading_exit(void);

static const char *applet_type_name(AppletType type) {
    switch (type) {
    case AppletType_None: return "None";
    case AppletType_Default: return "Default";
    case AppletType_Application: return "Application";
    case AppletType_SystemApplet: return "SystemApplet";
    case AppletType_LibraryApplet: return "LibraryApplet";
    case AppletType_OverlayApplet: return "OverlayApplet";
    case AppletType_SystemApplication: return "SystemApplication";
    }
    return "unknown";
}

// The first lines of the session log, before any service that may fail in
// applet mode: version, firmware, applet type and the memory of the process.
static void log_start(void) {
    log_info("start: NXLoad %s, build %.12s", NXLOAD_VERSION, NXLOAD_BUILD_SHA);
    u32 firmware = hosversionGet();
    if (firmware)
        log_info("firmware: %u.%u.%u", (unsigned)HOSVER_MAJOR(firmware), (unsigned)HOSVER_MINOR(firmware),
                 (unsigned)HOSVER_MICRO(firmware));
    else
        log_info("firmware: unknown");
    AppletType type = appletGetAppletType();
    log_info("applet: %s (%d)", applet_type_name(type), (int)type);
    u64 total = 0, used = 0;
    Result total_result = svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    Result used_result = svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    log_info("memory: heap override %llu MiB", (unsigned long long)(envGetHeapOverrideSize() >> 20));
    if (R_SUCCEEDED(total_result) && R_SUCCEEDED(used_result))
        log_info("memory: total %llu MiB, used %llu MiB", (unsigned long long)(total >> 20),
                 (unsigned long long)(used >> 20));
    else
        log_error("memory: svcGetInfo total rc 0x%x, used rc 0x%x", (unsigned)total_result, (unsigned)used_result);
    log_sync();
}

// The heap of newlib malloc. Under hbloader the whole heap is mapped at start,
// so the process "used" size above barely moves; malloc's own numbers do.
// fake_heap_start/end: the heap bounds (devkitPro libsysbase, no header).
// __malloc_max_sbrked_mem: the most heap malloc has ever taken (newlib
// mallocr.c, no header; mallinfo's usmblks is always 0).
extern char *fake_heap_start, *fake_heap_end;
extern unsigned long __malloc_max_sbrked_mem;

// The memory of the process now (DEF-4: does NXLoad run out of it later).
static void log_memory(const char *when) {
    u64 total = 0, used = 0;
    Result total_result = svcGetInfo(&total, InfoType_TotalMemorySize, CUR_PROCESS_HANDLE, 0);
    Result used_result = svcGetInfo(&used, InfoType_UsedMemorySize, CUR_PROCESS_HANDLE, 0);
    if (R_SUCCEEDED(total_result) && R_SUCCEEDED(used_result))
        log_info("memory %s: total %llu MiB, used %llu MiB", when, (unsigned long long)(total >> 20),
                 (unsigned long long)(used >> 20));
    else
        log_error("memory %s: svcGetInfo total rc 0x%x, used rc 0x%x", when, (unsigned)total_result,
                  (unsigned)used_result);
    struct mallinfo heap = mallinfo();
    log_info("heap %s: size %llu MiB, in use %llu MiB, obtained %llu MiB, peak obtained %llu MiB", when,
             (unsigned long long)((size_t)(fake_heap_end - fake_heap_start) >> 20),
             (unsigned long long)(heap.uordblks >> 20), (unsigned long long)(heap.arena >> 20),
             (unsigned long long)(__malloc_max_sbrked_mem >> 20));
}

static void log_result(const char *what, Result result) {
    if (R_SUCCEEDED(result)) log_info("%s: ok", what);
    else log_error("%s: rc 0x%x", what, (unsigned)result);
}

// " name" appended to a list of the workers stopped at exit.
static void note_worker(char *list, size_t size, bool busy, const char *name) {
    size_t used = strlen(list);
    if (busy && used < size) snprintf(list + used, size - used, " %s", name);
}

// Applet mode (DEF-4): started as a library applet (the album), NXLoad gets
// about 100 MiB of heap and SDL cannot create its window. Until applet mode
// is supported, NXLoad explains it and exits. Full mode is what Kefir Hub
// shows without "[A]": an application or a system application.
static bool full_memory_mode(void) {
    AppletType type = appletGetAppletType();
    return type == AppletType_Application || type == AppletType_SystemApplication;
}

// Shows the notice on the console and returns when + or B is pressed. The
// text is README §2.12, word for word, in English: the libnx console font is
// CP437, no Cyrillic. The gate (static_checks.py, check applet-notice) keeps
// every line ASCII and within the 80 columns of the default font.
static void show_applet_notice(void) {
    consoleInit(NULL);
    fputs(/* APPLET_NOTICE begin */
          "NXLoad cannot run in applet mode\n"
          "\n"
          "NXLoad was opened from the Album (applet mode).\n"
          "There the Switch gives homebrew too little memory\n"
          "to download and install games.\n"
          "\n"
          "Start NXLoad in title mode instead:\n"
          "  * open the Kefir Hub tile on the HOME menu, or\n"
          "  * hold R while you start any game, then choose NXLoad.\n"
          "\n"
          "Press + or B to exit.\n"
          /* APPLET_NOTICE end */,
          stdout);
    PadState pad;
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&pad);
    while (appletMainLoop()) {
        padUpdate(&pad);
        if (padGetButtonsDown(&pad) & (HidNpadButton_Plus | HidNpadButton_B)) break;
        consoleUpdate(NULL);
    }
    consoleExit(NULL);
    log_info("applet mode: notice closed");
}

/* What main()'s start, run and stop share: the results of the services
 * start() opened (stop() closes only those that opened), whether the window,
 * renderer and fonts are ready (ok), the controller and the battery service. */
typedef struct {
    bool romfs_ready;
    Result entropy;
    Result sockets;
    bool curl_ready;
    Result font_service;
    bool ok;
    PadState pad;
    bool battery_service;
} Session;

/* Start: the update target from argv, the log, the services, SDL, the window
 * and the fonts. Returns false in applet mode, after the notice, with the log
 * closed and nothing else started. */
static bool start(int argc, char **argv, Session *s) {
    const char *self = argc > 0 && argv && argv[0] ? argv[0] : "";
    size_t self_len = strlen(self);
    if (self_len < sizeof(app.update_target) && self_len >= 10 &&
        !strncmp(self, "sdmc:/", 6) && !strchr(self, '"') && !strstr(self, "/../") &&
        !strcasecmp(self + self_len - 4, ".nro"))
        strcpy(app.update_target, self);
    else if (self_len < sizeof(app.update_target) - 5 && self_len >= 5 && self[0] == '/' &&
             !strchr(self, '"') && !strstr(self, "/../") && !strcasecmp(self + self_len - 4, ".nro"))
        snprintf(app.update_target, sizeof(app.update_target), "sdmc:%s", self);
    unpack_set_running_nro(app.update_target);
    log_open();
    log_start();
    if (!full_memory_mode()) {
        // Nothing else is started and no file but the log is touched.
        log_info("applet mode: showing the notice and exiting");
        log_sync();
        show_applet_notice();
        log_info("exit: session ends");
        log_close();
        return false;
    }
    nx_tls_threading_init();
    Result romfs_result = romfsInit();
    s->romfs_ready = R_SUCCEEDED(romfs_result);
    log_result("romfsInit", romfs_result);
    s->entropy = csrngInitialize();
    log_result("csrngInitialize", s->entropy);
    SocketInitConfig socket_config = *socketGetDefaultInitConfig();
    socket_config.tcp_rx_buf_size = 512 * 1024;
    socket_config.tcp_rx_buf_max_size = 2 * 1024 * 1024;
    socket_config.sb_efficiency = 8;
    s->sockets = socketInitialize(&socket_config);
    if (R_FAILED(s->sockets)) {
        log_error("socketInitialize: rc 0x%x, trying the default config", (unsigned)s->sockets);
        s->sockets = socketInitializeDefault();
        log_result("socketInitializeDefault", s->sockets);
    } else {
        log_info("socketInitialize: ok");
    }
    int curl_code = -1;
    s->curl_ready = s->romfs_ready && R_SUCCEEDED(s->entropy) && R_SUCCEEDED(s->sockets) &&
        (curl_code = curl_global_init(CURL_GLOBAL_DEFAULT)) == CURLE_OK;
    if (s->curl_ready) log_info("curl_global_init: ok");
    else if (curl_code < 0) log_error("curl_global_init: not called (romfs, csrng or sockets failed)");
    else log_error("curl_global_init: curl code %d", curl_code);
    s->font_service = plInitialize(PlServiceType_User);
    log_result("plInitialize", s->font_service);
    PlFontData font = {0};
    Result font_result = (Result)-1;
    s->ok = s->curl_ready && R_SUCCEEDED(s->font_service) &&
        R_SUCCEEDED(font_result = plGetSharedFontByType(&font, PlSharedFontType_Standard));
    if (s->curl_ready && R_SUCCEEDED(s->font_service)) log_result("plGetSharedFontByType", font_result);
    bool services_ok = s->ok;
    log_sync();
    SDL_SetMainReady();
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "linear");
    s->ok = s->ok && SDL_Init(SDL_INIT_VIDEO) == 0 && TTF_Init() == 0;
    if (s->ok) {
        IMG_Init(IMG_INIT_JPG | IMG_INIT_PNG | IMG_INIT_WEBP);
        SDL_CreateWindowAndRenderer(1280, 720, 0, &app.window, &app.renderer);
        /* TOK-1 §5.2, Hub's sizes: titles 28 (screens and dialogs share
         * one font), rows and dialog bodies 20, secondary 18. */
        app.small = font_open(&font, 18);
        app.normal = font_open(&font, 20);
        app.large = font_open(&font, 28);
        dialog_title_font = app.large;
        dialog_body_font = app.normal;
        s->ok = app.window && app.renderer && app.small && app.normal && app.large &&
                dialog_title_font && dialog_body_font;
#ifdef __SWITCH__
        /* TOK-1 §5 footer glyphs: the console's own button font. Optional:
         * without it the footer keeps its drawn glyphs. */
        PlFontData ext = {0};
        Result ext_result = plGetSharedFontByType(&ext, PlSharedFontType_NintendoExt);
        if (s->ok && R_SUCCEEDED(ext_result)) app.glyphs = font_open(&ext, FOOTER_GLYPH);
        if (s->ok && !app.glyphs) log_error("footer glyphs: NintendoExt not loaded (0x%x), drawn glyphs instead",
                                            (unsigned)ext_result);
#endif
    }
    if (s->ok) {
        log_info("SDL: window, renderer and fonts ready");
        log_memory("after SDL start");
    }
    else if (services_ok)
        log_error("SDL: window %s, renderer %s, fonts %s: %s", app.window ? "ok" : "missing",
                  app.renderer ? "ok" : "missing", app.small && app.normal && app.large ? "ok" : "missing",
                  SDL_GetError());
    padConfigureInput(1, HidNpadStyleSet_NpadStandard);
    padInitializeDefault(&s->pad);
    s->battery_service = s->ok && R_SUCCEEDED(psmInitialize());
    return true;
}

/* The main loop, or the startup error console when SDL or a service failed. */
static void run(Session *s) {
    if (s->ok) {
        SDL_RenderSetLogicalSize(app.renderer, 1280, 720);
        app.settings = load_settings();
        novelty_load(&app.novelty);
        SortMode initial_sort = app.settings.default_sort_newest ? SORT_ADDED : SORT_RATING;
        for (size_t i = 0; i < GENRE_COUNT; ++i) app.genre_sort[i] = initial_sort;
        app.sort = initial_sort;
        // A port install a crash or power loss stopped is undone or finished
        // before the download worker can take a job (DEF-1b).
        char journal_folder[PORT_JOURNAL_PATH_SIZE];
        bool journal_settled = port_journal_recover(journal_folder);
        load_download_queue();
        apply_theme();
        set_english(app.settings.english);
        if (!journal_settled)
            snprintf(app.notice, sizeof(app.notice), tr("Встановлення порту перервано · копії: %s"), journal_folder);
        load_favorites();
        load_catalog_metadata();
        open_catalogs();
        start_update_check(false);
        AppletHookCookie lifecycle_hook;
        appletHook(&lifecycle_hook, app_lifecycle_hook, NULL);
        keep_console_awake(appletGetFocusState() == AppletFocusState_InFocus);
        update_header_status(SDL_GetTicks64(), s->battery_service);
        uint64_t next_frame = 0, next_scroll = 0;
        u64 held = 0;
        while (appletMainLoop() && !app.close) {
            SDL_Event event;
            while (SDL_PollEvent(&event)) {}
            padUpdate(&s->pad);
            finish_jobs();
            if (app.dimmed && update_in_progress()) wake_download_screen();
            if (app.close) {
                if (app.update_ready) draw();
                break;
            }
            u64 buttons = padGetButtonsDown(&s->pad);
            u64 vertical = padGetButtons(&s->pad) & (up_buttons | down_buttons);
            uint64_t now = SDL_GetTicks64();
            pump_daily_checks(now);
            bool repeat = false;
            if (held != vertical || (buttons & (up_buttons | down_buttons))) {
                next_scroll = now + 280;
            } else if (vertical && now >= next_scroll) {
                buttons |= vertical;
                next_scroll = now + 110;
                repeat = true;
            }
            held = vertical;
            track_dialog(padGetButtons(&s->pad));
            set_held_repeat(repeat);
            input(buttons);
            update_header_status(now, s->battery_service);
            request_game_files();
            pump_file_sizes();
            pump_index();
            pump_gallery();
            pump_trailers();
            bool cover_finished = pump_covers();
            yield_unpack_for_game_requests();
            if (app.trailer_open || buttons || cover_finished || dialog_holding() || now >= next_frame) {
                draw();
                next_frame = now + (update_waiting_for_install() ? UPDATE_SPINNER_FRAME_MS : 150);
            }
            uint64_t elapsed = SDL_GetTicks64() - now;
            if (elapsed < 16) SDL_Delay((uint32_t)(16 - elapsed));
        }
        wake_download_screen();
        appletUnhook(&lifecycle_hook);
        if (app.backlight == BACKLIGHT_LBL) lblExit();
    } else {
        SDL_Quit();
        consoleInit(NULL);
        printf("NXLoad startup error: %s\n\nPress + to exit.\n", SDL_GetError());
        while (appletMainLoop()) {
            padUpdate(&s->pad);
            if (padGetButtonsDown(&s->pad) & HidNpadButton_Plus) break;
            consoleUpdate(NULL);
        }
        consoleExit(NULL);
    }
}

/* Exit: stop the workers, apply a staged update, free and close everything. */
static void stop(Session *s) {
    char stopped[256] = "";
    note_worker(stopped, sizeof(stopped), app.update_checking, "update-check");
    note_worker(stopped, sizeof(stopped), app.index_busy, "index");
    note_worker(stopped, sizeof(stopped), app.gallery_busy, "gallery");
    note_worker(stopped, sizeof(stopped), app.trailer_busy, "trailer");
    note_worker(stopped, sizeof(stopped), app.size_job.busy, "file-size");
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        char name[32];
        snprintf(name, sizeof(name), "catalog-%u", source);
        note_worker(stopped, sizeof(stopped), app.catalog_busy[source], name);
    }
    note_worker(stopped, sizeof(stopped), app.download_busy, "download");
    for (size_t i = 0; i < COVER_WORKERS; ++i) {
        char name[32];
        snprintf(name, sizeof(name), "cover-%zu", i);
        note_worker(stopped, sizeof(stopped), app.cover_jobs[i].busy, name);
    }
    // Before the waits and before anything is freed.
    log_memory("at exit");
    // Before the waits: if one of them hangs, the log shows what it waited for.
    log_info("exit: stopping workers:%s", stopped[0] ? stopped : " none");
    log_sync();
    if (app.update_checking) atomic_store(&app.update_check.cancelled, true);
    if (app.index_busy) atomic_store(&app.index_job.cancel, true);
    if (app.gallery_busy) atomic_store(&app.gallery_job.cancel, true);
    if (app.trailer_busy) atomic_store(&app.trailer_job.cancel, true);
    trailer_shutdown();
    if (app.size_job.busy) {
        atomic_store(&app.size_job.cancel, true);
        wait_for_thread(&app.size_job.thread);
        threadClose(&app.size_job.thread);
    }
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
        if (app.catalog_busy[source]) atomic_store(&app.pending[source].cancel, true);
    for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source) {
        if (!app.catalog_busy[source]) continue;
        wait_for_thread(&app.catalog_thread[source]);
        threadClose(&app.catalog_thread[source]);
    }
    if (app.download_busy) {
        // A network download pauses; an unpack or install step is stopped and
        // kept as the local request keep_local_stage() made (D17).
        bool network = network_download_active();
        if (!app.active_transfer.app_update)
            atomic_store(&app.download.pause_requested, true);
        atomic_store(&app.download.cancelled, true);
        wait_for_thread(&app.download_thread);
        threadClose(&app.download_thread);
        keep_local_stage();
        app.download_paused = ((network && atomic_load(&app.download.pause_requested)) ||
                               app.download.resume_blocked || app.download.keep_queued) &&
                              !app.active_transfer.app_update;
        app.download_busy = false;
    }
    save_download_queue();
    for (size_t i = 0; i < COVER_WORKERS; ++i)
        if (app.cover_jobs[i].busy) atomic_store(&app.cover_jobs[i].cancel, true);
    for (size_t i = 0; i < COVER_WORKERS; ++i) {
        CoverJob *job = &app.cover_jobs[i];
        if (job->busy) finish_cover(job);
        if (job->connection) curl_easy_cleanup(job->connection);
    }
    if (app.update_checking) {
        wait_for_thread(&app.update_thread);
        threadClose(&app.update_thread);
    }
    if (app.index_busy) {
        wait_for_thread(&app.index_thread);
        threadClose(&app.index_thread);
    }
    if (app.gallery_busy) {
        wait_for_thread(&app.gallery_thread);
        threadClose(&app.gallery_thread);
    }
    if (app.trailer_busy) {
        wait_for_thread(&app.trailer_thread);
        threadClose(&app.trailer_thread);
    }
    log_info("exit: workers stopped");
    if (s->romfs_ready) romfsExit();
    bool update_installed = false;
    if (app.update_ready) {
        Thread install_thread;
        if (start_worker(&install_thread, apply_update_worker, &update_installed)) {
            wait_for_thread(&install_thread);
            threadClose(&install_thread);
        } else {
            apply_update_worker(&update_installed);
        }
    }
    if (app.update_ready)
        log_info("exit: update %s, target %s", update_installed ? "applied" : "failed", app.update_target);
    else
        log_info("exit: no update");
    keep_console_awake(false);
    for (size_t i = 0; i < COVER_SLOTS; ++i) SDL_DestroyTexture(app.covers[i].texture);
    free_text_cache();
    SDL_DestroyTexture(app.description);
    if (app.small) TTF_CloseFont(app.small);
    if (app.normal) TTF_CloseFont(app.normal);
    if (app.large) TTF_CloseFont(app.large);
    if (app.glyphs) TTF_CloseFont(app.glyphs);
    dialog_title_font = dialog_body_font = NULL; /* app.large and app.normal */
    if (app.renderer) SDL_DestroyRenderer(app.renderer);
    if (app.window) SDL_DestroyWindow(app.window);
    IMG_Quit();
    TTF_Quit();
    SDL_Quit();
    if (s->battery_service) psmExit();
    if (R_SUCCEEDED(s->font_service)) plExit();
    if (s->curl_ready) curl_global_cleanup();
    nx_tls_threading_exit();
    if (R_SUCCEEDED(s->sockets)) socketExit();
    if (R_SUCCEEDED(s->entropy)) csrngExit();
    free_catalog_metadata();
    novelty_free(&app.novelty);
    free(app.favorites);
    if (app.update_ready) {
        char arguments[sizeof(app.update_target) + 2];
        snprintf(arguments, sizeof(arguments), "\"%s\"", app.update_target);
        if (!update_installed || (envHasNextLoad() && R_FAILED(envSetNextLoad(app.update_target, arguments)))) {
            consoleInit(NULL);
            puts(tr(update_installed ? "Оновлення встановлено. Відкрий цей файл у Homebrew Menu:" :
                               "Не вдалося встановити оновлення NXLoad. Перевір файл і його резервну копію:"));
            puts(app.update_target);
            puts(tr("Натисни +, щоб вийти."));
            while (appletMainLoop()) {
                padUpdate(&s->pad);
                if (padGetButtonsDown(&s->pad) & HidNpadButton_Plus) break;
                consoleUpdate(NULL);
            }
            consoleExit(NULL);
        }
    }
    log_info("exit: session ends");
    log_close();
}

int main(int argc, char **argv) {
    Session session = {0};
    if (!start(argc, argv, &session)) return 0;
    run(&session);
    stop(&session);
    return 0;
}
