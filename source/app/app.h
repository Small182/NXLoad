#ifndef NXLOAD_APP_H
#define NXLOAD_APP_H

#include <switch.h>
#include <SDL2/SDL.h>
#include <SDL2/SDL_ttf.h>
#include <curl/curl.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "catalog.h"
#include "game_info.h"
#include "port_ledger.h"
#include "storage.h"
#include "settings.h"
#include "novelty.h"
#include "updater.h"
#include "trailers.h"

#define GRID_COLUMNS 6
#define GRID_ROWS 2
#define GRID_X 40
#define GRID_Y 208
#define GRID_STEP_X 204
#define GRID_STEP_Y 204
#define GRID_WIDTH 180
#define GRID_HEIGHT 180
#define GRID_VIEW_TOP (GRID_Y - 6)
#define GRID_VIEW_BOTTOM (GRID_Y + (GRID_ROWS - 1) * GRID_STEP_Y + GRID_HEIGHT + 6)
#define FILE_ROWS 5
#define FILE_LIST_Y 259
#define FILE_LIST_BOTTOM 592
#define FILE_STEP 48
#define FAVORITES_PATH NXLOAD_APP_DIR "/favorites.txt"
#define FAVORITES_TAB GENRE_COUNT
#define HISTORY_LIMIT 96
/* The tabs of «Завантаження», left to right (HIST-1: «Історія» third). */
typedef enum { TAB_QUEUE, TAB_SAVED, TAB_HISTORY, DOWNLOADS_TAB_COUNT } DownloadsTab;
#define COVER_SLOTS 72
#define COVER_LOOKAHEAD (2 * GRID_ROWS * GRID_COLUMNS)
#define TEXT_SLOTS 128
#define COVER_WORKERS 3
#define GRID_THUMB_SIZE 180
#define DOWNLOAD_QUEUE_LIMIT 24
#define DOWNLOAD_QUEUE_PATH NXLOAD_APP_DIR "/downloads.queue"
#define DOWNLOAD_QUEUE_TEMP DOWNLOAD_QUEUE_PATH ".tmp"
#define DOWNLOAD_QUEUE_BACKUP DOWNLOAD_QUEUE_PATH ".prev"
#define UPDATE_NOTES_WIDTH 920
#define UPDATE_NOTES_Y 211
#define UPDATE_NOTES_LINE 23
#define UPDATE_NOTES_ROWS 15
#define UPDATE_SPINNER_FRAME_MS 75

typedef enum { LIBRARY, GAME, DOWNLOADS } Screen;
typedef enum { SLEEP_UNCHANGED, SLEEP_APPLET, SLEEP_MEDIA } SleepControl;
/* R6 Settings (design README §2.10): four tabs, L/R between them; the rows
 * of each tab are in ui/input_settings.c. install_default and delete_nsp
 * have no row: their fields stay in Settings and in settings.cfg. */
typedef enum {
    SETTINGS_RAR, SETTINGS_NSROMS, SETTINGS_ROMSHQ, SETTINGS_ROMSNS, SETTINGS_AUTO_CATALOG,
    SETTINGS_REFRESH_CATALOG, SETTINGS_THEME, SETTINGS_LANGUAGE, SETTINGS_INITIAL_SORT,
    SETTINGS_UPDATE, SETTINGS_ROWS
} SettingRow;
typedef enum {
    SETTINGS_TAB_DOWNLOADS, SETTINGS_TAB_CATALOGS, SETTINGS_TAB_LOOK, SETTINGS_TAB_ABOUT, SETTINGS_TABS
} SettingsTab;
#define SETTINGS_TAB_ROWS 5

/* R7 catalogue (board 01): the tab row under the header line (y 72), the
 * chip row, then the 6×2 grid of 180 px tiles on a 204 px step. */
#define TAB_Y 97
#define TAB_HEIGHT 41
#define TAB_GAP 4
#define CHIP_Y 152
#define CHIP_HEIGHT 36
typedef enum { SORT_RATING, SORT_NAME, SORT_RELEASE, SORT_ADDED, SORT_COUNT } SortMode;

enum { WORKER_PRIORITY = 0x2c, STORAGE_WORKER_PRIORITY = 0x30 };

static const char *const sort_names[] = {
    "За рейтингом", "За алфавітом", "За датою виходу", "За новизною"
};
/* One definition, in app/view.c (R7). */
#define GENRE_COUNT 20
extern const char *const genre_names[GENRE_COUNT];
#define PORTS_GENRE (GENRE_COUNT - 1)
static const size_t genre_tabs[] = {0, 1, 2, 13, 11, 12, 17, FAVORITES_TAB};
static const int tab_widths[] = {96, 122, 137, 104, 178, 125, 145, 169};
#define TAB_COUNT (sizeof(genre_tabs) / sizeof(genre_tabs[0]))

typedef struct {
    char file[256];
    uint64_t bytes; /* read by refresh_saved(), never per frame */
} SavedFile;

typedef struct {
    char name[CATALOG_TEXT], url[2048], id[DLARCHIVE_ID_CAPACITY];
    GameFileSource source;
    bool unpack, install_local, install_after_download, app_update, homebrew_port;
    UpdateBuild update;
    // A homebrew port's owner id (port_ledger.h), empty for none. Last, so
    // a queue saved before it was added still loads (queue_file.c).
    char port_owner[PORT_OWNER_SIZE];
    /* NXLDQ004 (R5b): appended after port_owner, so an NXLDQ003 item is the
     * start of this one. delete_nsp is a QueueDelete; kind an enum file_kind
     * (file_name.h); format a QueueFormat. bytes 0 = unknown. game_key is the
     * catalogue key that opens the game's page (make_favorite_key), "" when
     * unknown; alternatives counts other sources with the same kind of file;
     * catalog is the CatalogSource it came from plus one, 0 = unknown.
     * DEF-34: failed is 1 for a row that ended in a failure and waits in the
     * queue for A (continue_queue() passes it by); it took a reserved byte,
     * so the file format is the same. */
    uint8_t delete_nsp, kind, format, alternatives;
    uint8_t catalog, failed, reserved[2];
    uint64_t bytes;
    char version[24];
    char game_key[CATALOG_TEXT];
    char game_title[CATALOG_TEXT];
} DownloadRequest;

typedef enum { QUEUE_DELETE_KEEP, QUEUE_DELETE_NSP, QUEUE_DELETE_BY_SETTINGS } QueueDelete;
typedef enum {
    QUEUE_FORMAT_UNKNOWN, QUEUE_FORMAT_NSP, QUEUE_FORMAT_XCI, QUEUE_FORMAT_NSZ, QUEUE_FORMAT_ARCHIVE, QUEUE_FORMAT_COUNT
} QueueFormat;

typedef struct {
    char url[CATALOG_URL];
    SDL_Texture *texture;
    uint64_t last_used;
} CachedCover;

typedef struct {
    char url[CATALOG_URL];
    atomic_bool cancel;
    SDL_Surface *image;
    Thread thread;
    CURL *connection;
    CatalogFetchStatus screenshot_status, cover_status;
    bool screenshot, busy, from_network;
} CoverJob;

typedef struct {
    SDL_Window *window;
    SDL_Renderer *renderer;
    SDL_Texture *description;
    TTF_Font *small;
    TTF_Font *normal;
    TTF_Font *large;
    /* TOK-1 phase 5: the system's button glyphs (NintendoExt, 26 px) for the
     * footer; Switch only, NULL on desktop and when loading fails. */
    TTF_Font *glyphs;
    Screen screen, previous;
    size_t rows[MERGED_CAPACITY];
    size_t game_count, genre_count, game_index, file_index, saved_count, saved_index;
    int grid_scroll, file_scroll;
    bool favorites_open, dimmed;
    SleepControl sleep_control;
    char (*favorites)[CATALOG_TEXT];
    size_t favorites_count;
    uint64_t deleted_until, prefetch_at;
    SortMode sort, draft_sort, genre_sort[GENRE_COUNT];
    bool filter_sort_changed;
    size_t genre, draft_genre, filter_row;
    bool filters_open, genre_focus, settings_open;
    size_t settings_tab, settings_row; /* settings_row: index in the tab */
    Settings settings;
    uint64_t background_check_at;
    uint64_t header_status_at;
    uint64_t sd_free, sd_capacity; /* numbers only: formatted when drawn (§3.5) */
    int battery_percent;
    bool sd_known;
    CatalogIndex catalogs[CATALOG_SOURCE_COUNT];
    CatalogEntry entries[MERGED_CAPACITY];
    NoveltyTracker novelty;
    uint64_t novelty_scores[MERGED_CAPACITY];
    size_t entry_count;
    CatalogIndexJob index_job;
    Thread index_thread;
    bool index_busy, show_partial_index;
    unsigned refresh_waiting;
    bool files_loaded[CATALOG_SOURCE_COUNT];
    char file_errors[CATALOG_SOURCE_COUNT][CATALOG_TEXT], favorite_key[CATALOG_TEXT];
    char index_notice[CATALOG_SOURCE_COUNT][CATALOG_TEXT], settings_notice[192], update_notice[192];
    Game active_game, game_sources[CATALOG_SOURCE_COUNT];
    const CatalogMetadata *active_metadata;
    /* The game page (R5, design §2.4): one page, no tabs. game_card is the
     * source whose files are listed; game_marked the ticks per source and
     * file; game_layer the L3 «Опис і медіа» layer; game_focus_moved: the
     * user moved focus, so the page no longer moves it when files arrive;
     * batch_count: files the open dialog acts on (more than one: A acts on
     * the marked set). */
    bool game_layer, game_focus_moved, batch_auto;
    /* R5b «Інше джерело»: the page was opened from a failed queue item; focus
     * goes to the same kind (and version) in the next source after `from`,
     * and B goes back to Downloads. HIST-1 same: from «Історія», the search
     * starts at `from` itself. */
    struct {
        bool pending, back, same;
        uint8_t from, kind;
        char version[24];
    } game_want;
    bool game_marked[CATALOG_SOURCE_COUNT][CATALOG_FILE_COUNT];
    size_t game_card, batch_count, game_layer_index;
    size_t screenshot_index;
    int description_scroll;
    bool show_original, fullscreen_shot;
    GameMetadata metadata;
    char port_description[PORT_DESCRIPTION_BYTES];
    bool romsns_only, romshq_catalog_match;
    GameGallery gallery;
    GalleryJob gallery_job;
    Thread gallery_thread;
    bool gallery_busy, gallery_requested;
    GameTrailers trailers;
    TrailerJob trailer_job;
    Thread trailer_thread;
    bool trailer_busy, trailer_requested, trailer_open;
    size_t trailer_index;
    uint64_t trailer_controls_until;
    TrailerState trailer_state;
    bool confirm_install, confirm_exit, confirm_exit_installing, choose_download, close, download_busy, download_finished, download_paused;
    bool catalog_busy[CATALOG_SOURCE_COUNT];
    size_t download_choice;
    char update_target[256], staged_update_sha[41];
    bool update_ready, update_checking, update_offered, update_details_open;
    bool update_parked_download;
    uint64_t update_parked_received, update_parked_total;
    UpdateCheck update_check;
    Thread update_thread;
    struct { uint16_t offset, length; } update_lines[UPDATE_DETAILS_BYTES];
    int update_line_count, update_details_scroll;
    char query[96], notice[192], cover_issue[96], delete_file[sizeof(((SavedFile *)0)->file)];
    uint64_t cover_issue_until;
    char installer_file[sizeof(((SavedFile *)0)->file)];
    char installer_reason[192];
    const char *installer_error;
    DownloadRequest active_transfer, draft_transfer, queue[DOWNLOAD_QUEUE_LIMIT];
    size_t queue_count, queue_index;
    uint8_t downloads_tab; /* DownloadsTab */
    SavedFile saved[HISTORY_LIMIT];
    GameDetails details[CATALOG_SOURCE_COUNT];
    CatalogJob pending[CATALOG_SOURCE_COUNT];
    struct {
        GameFile file;
        char page[CATALOG_URL];
        atomic_bool cancel;
        Thread thread;
        bool busy;
    } size_job;
    FichierJob download;
    Thread catalog_thread[CATALOG_SOURCE_COUNT], download_thread;
    CoverJob cover_jobs[COVER_WORKERS];
    CachedCover covers[COVER_SLOTS];
    uint64_t previous_bytes;
    double speed;
    unsigned speed_stage;
    uint64_t speed_time;
} App;

/* Declarations shared by the modules split out of main.c: layout macros,
 * enums, the tables GENRE_COUNT and TAB_COUNT count, the state types and
 * struct App. The one App is defined in app/app.c.
 * Hidden: it never leaves the module,
 * so the compiler addresses it directly, as it did when it was static in
 * main.c (with default visibility the Switch PIE build reads it through
 * the GOT). */
extern App app __attribute__((visibility("hidden")));

#endif
