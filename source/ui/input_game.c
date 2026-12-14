#define _GNU_SOURCE
#include "input_game.h"

#include <string.h>
#include <stdio.h>

#include "ui/input.h"
#include "language.h"
#include "app/favorites.h"
#include "app/view.h"
#include "app/game_page.h"
#include "app/queue.h"
#include "app/queue_file.h"
#include "app/game_files.h"
#include "app/selection.h"
#include "ui/toast.h"
#include "ui/dialogs.h"
#include "app/units.h"

/* R5 (design README §2.4): the page keeps its focus as (active card, row of
 * that card), so rows that arrive from another source never move it. */

/* What a file is for «Інше джерело»: its kind, and the version for an Update. */
static uint8_t file_sort(const GameFile *file, char version[24]) {
    DownloadRequest sorted = {0};
    FileName parsed;
    queue_request_describe(&sorted, file->title);
    uint8_t kind = (uint8_t)game_file_kind(file, &parsed);
    snprintf(version, 24, "%s", kind == FILE_KIND_UPDATE ? sorted.version : "");
    return kind;
}

static bool same_sort(const GameFile *file, uint8_t kind, const char *version) {
    char have[24];
    return (kind == FILE_KIND_BASE || kind == FILE_KIND_UPDATE || kind == FILE_KIND_DLC) &&
           file_sort(file, have) == kind && !strcmp(have, version);
}

/* Other sources whose page lists a file of the same kind (and version). */
static uint8_t alternatives(CatalogSource source, uint8_t kind, const char *version) {
    uint8_t count = 0;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) {
        if (s == source || !app.files_loaded[s]) continue;
        for (size_t i = 0; i < app.details[s].count; ++i)
            if (same_sort(&app.details[s].files[i], kind, version)) { ++count; break; }
    }
    return count;
}

/* `queued`: the request goes into the queue, so it counts the other sources
 * for «Інше джерело»; a lookup (is this file queued?) skips that work. */
static void file_request(CatalogSource source, const GameFile *file, DownloadRequest *request, bool queued) {
    *request = (DownloadRequest){
        .source = file->source,
        .homebrew_port = romsns_is_homebrew_port(&app.game_sources[CATALOG_ROMSNS])
    };
    const char *title = app.active_metadata ? app.active_metadata->title : app.active_game.title;
    snprintf(request->name, sizeof(request->name), "%.120s · %.64s", title, tr(file->title));
    strcpy(request->id, file->id);
    strcpy(request->url, file->source == FILE_ROMSHQ_SIGNED ? app.game_sources[CATALOG_ROMSHQ].page : file->url);
    if (request->homebrew_port) port_owner_from_page(app.game_sources[CATALOG_ROMSNS].page, request->port_owner);
    /* NXLDQ004: what the queue row shows later, from the page model. */
    FileName parsed;
    queue_request_describe(request, file->title);
    request->kind = (uint8_t)game_file_kind(file, &parsed);
    /* R6: the settings row is gone; only M2 row 3 (below) asks to delete. */
    request->delete_nsp = QUEUE_DELETE_KEEP;
    request->bytes = file->bytes;
    snprintf(request->game_key, sizeof(request->game_key), "%s", app.favorite_key);
    snprintf(request->game_title, sizeof(request->game_title), "%s", title);
    request->catalog = (uint8_t)(source + 1);
    if (queued && request->game_key[0]) request->alternatives = alternatives(source, request->kind, request->version);
}

static size_t marked_total(void) {
    size_t marked = 0;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        for (size_t i = 0; i < app.details[s].count; ++i) marked += app.game_marked[s][i];
    return marked;
}

static void clear_marks(void) {
    memset(app.game_marked, 0, sizeof(app.game_marked));
    app.batch_count = 0;
    app.batch_auto = false;
}

/* R5b: a file already waiting or running in the queue (same_transfer):
 * 0 no, 1 waiting, 2 the active transfer. */
int game_file_queued(CatalogSource source, size_t file) {
    if (file >= app.details[source].count) return 0;
    DownloadRequest request;
    file_request(source, &app.details[source].files[file], &request, false);
    return transfer_queued(&request);
}

/* X on «Усе з …» and ZR+X: all files of the source that are not in the
 * queue yet, or none when all of those were. */
static void mark_source(CatalogSource source) {
    size_t count = app.details[source].count, marked = 0, free_rows = 0;
    bool queued[CATALOG_FILE_COUNT];
    for (size_t i = 0; i < count; ++i) {
        queued[i] = game_file_queued(source, i) != 0;
        if (queued[i]) app.game_marked[source][i] = false;
        else free_rows += 1, marked += app.game_marked[source][i];
    }
    if (!free_rows) {
        if (count) toast_show(TOAST_INFO, tr("Уже в черзі"), NULL, NULL);
        return;
    }
    for (size_t i = 0; i < count; ++i)
        if (!queued[i]) app.game_marked[source][i] = marked != free_rows;
}

/* X on one file. A queued file cannot be marked. Base, or an update of the
 * same version, marked in a second source replaces the first one. */
static void mark_file(CatalogSource source, size_t file) {
    if (app.game_marked[source][file]) {
        app.game_marked[source][file] = false;
        return;
    }
    if (game_file_queued(source, file)) {
        toast_show(TOAST_INFO, tr("Уже в черзі"), NULL, NULL);
        return;
    }
    app.game_marked[source][file] = true;
    FileName mine;
    enum file_kind kind = game_file_kind(&app.details[source].files[file], &mine);
    if (kind != FILE_KIND_BASE && kind != FILE_KIND_UPDATE) return;
    bool replaced = false;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) {
        if (s == source) continue;
        for (size_t i = 0; i < app.details[s].count; ++i) {
            if (!app.game_marked[s][i]) continue;
            FileName other;
            if (game_file_kind(&app.details[s].files[i], &other) != kind) continue;
            if (kind == FILE_KIND_UPDATE && strcmp(other.version, mine.version)) continue;
            app.game_marked[s][i] = false;
            replaced = true;
        }
    }
    if (!replaced) return;
    char line[96];
    snprintf(line, sizeof(line), tr(kind == FILE_KIND_BASE ? "Base тепер з %s" : "Update тепер з %s"),
             source_name(source));
    toast_show(TOAST_INFO, line, NULL, NULL);
}

void game_page_mark_all(void) {
    mark_source((CatalogSource)app.game_card);
}

bool game_page_all_marked(void) {
    size_t count = app.details[app.game_card].count;
    if (!count) return false;
    for (size_t i = 0; i < count; ++i)
        if (!app.game_marked[app.game_card][i]) return false;
    return true;
}

bool game_page_failed(void) {
    GameCard cards[CATALOG_SOURCE_COUNT];
    static GameRow rows[GAME_ROW_CAPACITY];
    game_page_rows(cards, rows);
    return cards[app.game_card].state == GAME_CARD_ERROR;
}

/* «Повторити»: the existing request path reads the source again. */
void game_page_retry(void) {
    CatalogSource source = (CatalogSource)app.game_card;
    if (app.catalog_busy[source]) return;
    memset(app.game_marked[source], 0, sizeof(app.game_marked[source]));
    app.files_loaded[source] = false;
    app.file_errors[source][0] = 0;
    app.details[source].count = 0;
}

/* Every frame: focus on open (README §2.4), once more when the sources
 * settle unless the user moved it; then keep the row in view. */
void game_page_settle(void) {
    if (app.screen != GAME) return;
    GameCard cards[CATALOG_SOURCE_COUNT];
    static GameRow rows[GAME_ROW_CAPACITY];
    size_t count = game_page_rows(cards, rows);
    int first;
    /* Marks live only on drawn files: a source switched off (or failed)
     * drops its marks, so A never queues a file the page does not show. */
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        if (cards[s].state != GAME_CARD_READY) memset(app.game_marked[s], 0, sizeof(app.game_marked[s]));
    if (app.game_want.pending) {
        /* «Інше джерело»: the same kind (and version) in the next source
         * after the failed one, in source order. */
        bool waiting = false;
        for (unsigned step = app.game_want.same ? 0 : 1; step < CATALOG_SOURCE_COUNT && app.game_want.pending; ++step) {
            unsigned s = (app.game_want.from + step) % CATALOG_SOURCE_COUNT;
            if (cards[s].state == GAME_CARD_LOADING) { waiting = true; break; }
            if (cards[s].state != GAME_CARD_READY) continue;
            for (size_t r = 0; r < count; ++r)
                if (rows[r].source == s && rows[r].file >= 0 &&
                    same_sort(&app.details[s].files[rows[r].file], app.game_want.kind, app.game_want.version)) {
                    app.game_card = s;
                    game_card_rows(rows, count, s, &first);
                    app.file_index = r - (size_t)first;
                    app.game_focus_moved = true;
                    app.game_want.pending = false;
                    break;
                }
        }
        if (!waiting) app.game_want.pending = false;
    }
    if (!app.game_focus_moved) {
        bool settled;
        int focus = game_files_focus(cards, rows, count, &settled);
        if (focus >= 0) {
            app.game_card = rows[focus].source;
            game_card_rows(rows, count, app.game_card, &first);
            app.file_index = (size_t)(focus - first);
        } else if (settled) {
            /* No source has files: «Повторити» of the first failed source
             * holds the focus, so A has something to act on. */
            for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
                if (cards[s].state == GAME_CARD_ERROR) { app.game_card = s; break; }
        }
    }
    size_t shown = game_card_rows(rows, count, app.game_card, &first);
    if (!shown) {
        app.file_index = 0;
        app.file_scroll = 0;
        return;
    }
    if (app.file_index >= shown) app.file_index = shown - 1;
    if ((int)app.file_index < app.file_scroll) app.file_scroll = (int)app.file_index;
    if ((int)app.file_index >= app.file_scroll + 4) app.file_scroll = (int)app.file_index - 3;
    app.file_scroll = SDL_clamp(app.file_scroll, 0, SDL_max(0, (int)shown - 4));
}

/* What M2 and M9 say about the marked set (R5b). */
void game_set_describe(GameSet *set) {
    memset(set, 0, sizeof(*set));
    set->all_xci = set->all_archive = true;
    size_t dlc = 0;
    char dlc_name[96] = "", parts[6][128];
    size_t part_count = 0;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        for (size_t i = 0; i < app.details[s].count; ++i) {
            if (!app.game_marked[s][i]) continue;
            const GameFile *file = &app.details[s].files[i];
            FileName name;
            enum file_kind kind = game_file_kind(file, &name);
            ++set->count;
            if (file->bytes) set->bytes += file->bytes;
            else ++set->unknown;
            if (strcmp(name.format, "XCI")) set->all_xci = false;
            if (strcmp(name.format, "RAR") && strcmp(name.format, "ZIP")) set->all_archive = false;
            char label[96];
            if (kind == FILE_KIND_BASE) snprintf(label, sizeof(label), "Base");
            else if (kind == FILE_KIND_UPDATE && name.display[0]) snprintf(label, sizeof(label), "Update v%s", name.display);
            else if (kind == FILE_KIND_UPDATE && name.version[0]) snprintf(label, sizeof(label), "Update %s", name.version);
            else if (kind == FILE_KIND_UPDATE) snprintf(label, sizeof(label), "Update");
            else if (kind == FILE_KIND_DLC) snprintf(label, sizeof(label), "DLC «%.80s»", name.name);
            else snprintf(label, sizeof(label), "%.80s", tr(file->title));
            if (set->count == 1) snprintf(set->first, sizeof(set->first), "%s", label);
            if (kind == FILE_KIND_DLC) {
                if (!dlc++) snprintf(dlc_name, sizeof(dlc_name), "%s", label);
                continue;
            }
            if (part_count < 6)
                {
                char from[48];
                snprintf(from, sizeof(from), tr("з %s"), source_name((CatalogSource)s));
                snprintf(parts[part_count++], sizeof(parts[0]), "%.78s %.47s", label, from);
            }
        }
    for (size_t i = 0; i < part_count; ++i) {
        size_t used = strlen(set->sources);
        snprintf(set->sources + used, sizeof(set->sources) - used, "%s%s", used ? " · " : "", parts[i]);
    }
    if (dlc) {
        size_t used = strlen(set->sources);
        if (dlc == 1) snprintf(set->sources + used, sizeof(set->sources) - used, "%s%s", used ? " · " : "", dlc_name);
        else snprintf(set->sources + used, sizeof(set->sources) - used, "%s%zu DLC", used ? " · " : "", dlc);
    }
    if (!set->count) set->all_xci = set->all_archive = false;
}

/* A: the marked files, else the focused row («Усе з» = all of its source).
 * A homebrew port keeps today's dialog; anything else opens M2, or M9 when
 * the known size of the set does not fit at all. */
static void add_to_queue(const GameRow *focused) {
    if (!marked_total()) {
        if (!focused) return;
        if (focused->file >= 0) {
            if (game_file_queued(focused->source, (size_t)focused->file)) {
                toast_show(TOAST_INFO, tr("Уже в черзі"), NULL, NULL);
                return;
            }
            app.game_marked[focused->source][focused->file] = true;
        } else {
            mark_source(focused->source);
        }
        app.batch_auto = true;
    }
    app.batch_count = marked_total();
    if (!app.batch_count) {
        app.batch_auto = false;
        return;
    }
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        for (size_t i = 0; i < app.details[s].count; ++i)
            if (app.game_marked[s][i]) {
                DownloadRequest request;
                file_request((CatalogSource)s, &app.details[s].files[i], &request, true);
                choose_transfer(&request);
                add_space_short(false);
                if (request.homebrew_port) return;
                app.download_choice = 0;
                GameSet set;
                game_set_describe(&set);
                add_space_short(app.sd_known && set.bytes > app.sd_free);
                return;
            }
}

void game_batch_cancel(void) {
    if (app.batch_auto) memset(app.game_marked, 0, sizeof(app.game_marked));
    app.batch_count = 0;
    app.batch_auto = false;
}

/* The dialog's row for every marked file, in page order: 0 download only,
 * 1 and install, 2 install and delete the NSP (a port's dialog has 0 and 1).
 * The page stays (R5b), marks go, the focus keeps its row. Refusals
 * («уже в черзі», «черга заповнена») collapse into one toast. */
void game_batch_enqueue(size_t choice) {
    size_t added = 0, refused = 0;
    const char *refusal = NULL;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s)
        for (size_t i = 0; i < app.details[s].count; ++i) {
            if (!app.game_marked[s][i]) continue;
            DownloadRequest request;
            file_request((CatalogSource)s, &app.details[s].files[i], &request, true);
            request.install_after_download = choice >= 1;
            if (!request.homebrew_port) request.delete_nsp = choice == 2 ? QUEUE_DELETE_NSP : QUEUE_DELETE_KEEP;
            const char *last = enqueue_transfer_here(&request);
            /* A failed save still leaves the file queued: it counts as added. */
            if (!*last || !strcmp(last, "Додано до черги")) ++added;
            else if (!strcmp(last, "Не вдалося зберегти чергу завантажень")) {
                ++added;
                strcpy(app.notice, last);
            } else {
                ++refused;
                refusal = last;
            }
        }
    clear_marks();
    if (added == 1) toast_show(TOAST_SUCCESS, tr("Додано в чергу"), "ZR", NULL);
    else if (added) {
        static const char *const forms[] = {"Додано в чергу: %zu файл", "Додано в чергу: %zu файли",
                                            "Додано в чергу: %zu файлів"};
        char line[96];
        snprintf(line, sizeof(line), tr(forms[plural_form(added)]), added);
        toast_show(TOAST_SUCCESS, line, "ZR", NULL);
    }
    if (refused == 1) toast_show(TOAST_ERROR, tr(refusal), NULL, NULL);
    else if (refused) {
        char line[96];
        snprintf(line, sizeof(line), tr("Не додано: %zu · %s"), refused, tr(refusal));
        toast_show(TOAST_ERROR, line, NULL, NULL);
    }
}

static bool scroll_description(int delta) {
    int height = 0, previous = app.description_scroll;
    if (app.description) SDL_QueryTexture(app.description, NULL, NULL, NULL, &height);
    app.description_scroll = SDL_clamp(previous + delta, 0, SDL_max(0, height - 244));
    return app.description_scroll != previous;
}

static void step_screenshot(bool next) {
    if (next && app.screenshot_index + 1 < app.gallery.count) ++app.screenshot_index;
    if (!next && app.screenshot_index) --app.screenshot_index;
}

static void open_trailer(size_t index) {
    if (index >= app.trailers.count) return;
    app.trailer_index = index;
    /* The strip focus follows L / R, so closing leaves it on this trailer. */
    app.game_layer_index = app.gallery.count + index;
    app.trailer_open = true;
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
    app.trailer_state = trailer_play(app.renderer, app.trailers.urls[index]) ?
        TRAILER_LOADING : TRAILER_ERROR;
}

void close_trailer(void) {
    if (!app.trailer_open) return;
    trailer_stop();
    app.trailer_open = false;
}

static void step_trailer(bool next) {
    if (next && app.trailer_index + 1 < app.trailers.count)
        open_trailer(app.trailer_index + 1);
    else if (!next && app.trailer_index)
        open_trailer(app.trailer_index - 1);
}

static void toggle_trailer(void) {
    if (app.trailer_state == TRAILER_ENDED || app.trailer_state == TRAILER_ERROR)
        open_trailer(app.trailer_index);
    else trailer_pause();
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
}

void input_trailer(u64 buttons) {
    app.trailer_controls_until = SDL_GetTicks64() + 3000;
    if (buttons & HidNpadButton_B) close_trailer();
    else if (buttons & HidNpadButton_L) step_trailer(false);
    else if (buttons & HidNpadButton_R) step_trailer(true);
    else if (buttons & (left_buttons | right_buttons)) trailer_seek((buttons & right_buttons) != 0);
    else if (buttons & HidNpadButton_A) toggle_trailer();
}

void input_fullscreen_shot(u64 buttons) {
    if (buttons & HidNpadButton_B) app.fullscreen_shot = false;
    else if (buttons & (left_buttons | HidNpadButton_L)) step_screenshot(false);
    else if (buttons & (right_buttons | HidNpadButton_R)) step_screenshot(true);
    app.game_layer_index = app.screenshot_index;
}

/* The L3 layer: ↑/↓ the description, ←/→ the frames and trailers, A opens. */
static void input_game_layer(u64 buttons) {
    size_t media = app.gallery.count + app.trailers.count;
    if (buttons & (HidNpadButton_B | HidNpadButton_StickL)) {
        app.game_layer = false;
        return;
    }
    if ((buttons & HidNpadButton_X) && app.metadata.original[0] &&
        !(app.port_description[0] && use_romsns_page_media())) {
        app.show_original = !app.show_original;
        update_description();
    }
    if (buttons & up_buttons) scroll_description(-25);
    if (buttons & down_buttons) scroll_description(25);
    if ((buttons & left_buttons) && app.game_layer_index) --app.game_layer_index;
    if ((buttons & right_buttons) && app.game_layer_index + 1 < media) ++app.game_layer_index;
    if (app.game_layer_index < app.gallery.count) app.screenshot_index = app.game_layer_index;
    if ((buttons & HidNpadButton_A) && app.game_layer_index < media) {
        if (app.game_layer_index < app.gallery.count) app.fullscreen_shot = true;
        else open_trailer(app.game_layer_index - app.gallery.count);
    }
}

void input_game(u64 buttons) {
    if (app.game_layer) {
        input_game_layer(buttons);
        return;
    }
    GameCard cards[CATALOG_SOURCE_COUNT];
    static GameRow rows[GAME_ROW_CAPACITY];
    size_t count = game_page_rows(cards, rows);
    int first;
    size_t shown = game_card_rows(rows, count, app.game_card, &first);
    const GameRow *focused = shown ? &rows[first + (int)SDL_min(app.file_index, shown - 1)] : NULL;
    if (buttons & HidNpadButton_B) {
        for (unsigned source = 0; source < CATALOG_SOURCE_COUNT; ++source)
            if (app.catalog_busy[source]) atomic_store(&app.pending[source].cancel, true);
        if (app.gallery_busy) atomic_store(&app.gallery_job.cancel, true);
        if (app.trailer_busy) atomic_store(&app.trailer_job.cancel, true);
        if (app.size_job.busy) atomic_store(&app.size_job.cancel, true);
        if (marked_total()) toast_show(TOAST_INFO, tr("Позначки знято"), NULL, NULL);
        clear_marks();
        app.notice[0] = 0;
        app.screen = app.game_want.back ? DOWNLOADS : LIBRARY;
        app.game_want.back = false;
        return;
    }
    if (buttons & HidNpadButton_Y) {
        if (set_favorite(app.favorite_key)) {
            if (app.favorites_open) rebuild_view(app.active_game.page);
            app.notice[0] = 0;
        } else strcpy(app.notice, "Не вдалося зберегти «Вибране»");
        return;
    }
    if (buttons & HidNpadButton_StickL) {
        app.game_layer = true;
        return;
    }
    if (buttons & (HidNpadButton_L | HidNpadButton_R)) {
        if ((buttons & HidNpadButton_L) && app.game_card) --app.game_card;
        if ((buttons & HidNpadButton_R) && app.game_card + 1 < CATALOG_SOURCE_COUNT) ++app.game_card;
        app.game_focus_moved = true;
        app.file_index = 0;
        app.file_scroll = 0;
        return;
    }
    /* The header takes no focus (R1-3): Up at the top stays here. */
    if (buttons & (up_buttons | down_buttons)) {
        if (shown) app.file_index = move(SDL_min(app.file_index, shown - 1), shown, buttons);
        app.game_focus_moved = true;
        return;
    }
    if (buttons & HidNpadButton_X) {
        /* A mark pins the focus: a source that arrives later never moves it. */
        app.game_focus_moved = true;
        if (zr_held()) mark_source((CatalogSource)app.game_card);
        else if (focused && focused->file < 0) mark_source(focused->source);
        else if (focused) mark_file(focused->source, (size_t)focused->file);
        return;
    }
    if (buttons & HidNpadButton_A) {
        if (!marked_total() && cards[app.game_card].state == GAME_CARD_ERROR) game_page_retry();
        else add_to_queue(focused);
    }
}
