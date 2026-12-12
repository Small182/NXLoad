#define _GNU_SOURCE
#include "screen_game.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include "catalog.h"
#include "language.h"
#include "trailers.h"
#include "app/covers.h"
#include "app/favorites.h"
#include "app/game_page.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/widgets.h"
#include "ui/toast.h"
#include "ui/parts.h"
#include "ui/dialog.h"
#include "ui/screen_downloads.h"
#include "app/units.h"
#include "app/view.h"
#include "app/transfer_state.h"
#include "ui/input_game.h"
#include "ui/layout.h"

/* R5 (design README §2.4): one page, no tabs. A strip with the game, three
 * source cards with the same Base / Update / DLC slots, the files of the
 * active card, «Твій набір» on the right, and the L3 layer «Опис і медіа». */

enum {
    STRIP_Y = CONTENT_TOP, CARD_Y = 211, CARD_W = 384, CARD_H = 146,
    FILES_X = 40, FILES_Y = 367, FILES_W = 792, ROW_H = 64, ROW_STEP = 68, ROWS_SHOWN = 4,
    SET_X = 856, SET_W = 384, ZONE_H = 268, FILES_PAD = LAYOUT_INSET_PANEL_FILES, SET_PAD = LAYOUT_INSET_PANEL_SET,
};
static const int card_x[CATALOG_SOURCE_COUNT] = {40, 448, 856};

static const char *game_title(void) {
    return app.active_metadata ? app.active_metadata->title :
           app.metadata.title[0] ? app.metadata.title : app.active_game.title;
}

/* The text cut at the end with «…» so it fits the width. */
static void end_text(TTF_Font *font, const char *label, int x, int y, int width, SDL_Color color) {
    char line[256];
    size_t length = 0;
    while (label[length] && label[length] != '\n' && length + 4 < sizeof(line)) ++length;
    memcpy(line, label, length);
    line[length] = 0;
    if (width_of(font, line) > width) {
        while (length) {
            do --length; while (length && (line[length] & 0xc0) == 0x80);
            memcpy(line + length, "…", sizeof("…"));
            if (width_of(font, line) <= width) break;
        }
    }
    text(font, line, x, y, width, color);
}

static void fit_cover(SDL_Texture *texture, int x, int y, int width, int height) {
    int w, h;
    if (!texture || SDL_QueryTexture(texture, NULL, NULL, &w, &h) || w <= 0 || h <= 0) return;
    double scale = SDL_min((double)width / w, (double)height / h);
    int dw = SDL_max(1, (int)(w * scale)), dh = SDL_max(1, (int)(h * scale));
    SDL_Rect dst = { x + (width - dw) / 2, y + (height - dh) / 2, dw, dh };
    SDL_RenderCopy(app.renderer, texture, NULL, &dst);
}

/* Fill the box, cropping the long side (frames in the layer strip). */
static void fill_cover(SDL_Texture *texture, int x, int y, int width, int height) {
    int w, h;
    if (!texture || SDL_QueryTexture(texture, NULL, NULL, &w, &h) || w <= 0 || h <= 0) return;
    SDL_Rect src = {0, 0, w, h};
    if ((long)w * height > (long)h * width) {
        src.w = SDL_max(1, (int)((long)h * width / height));
        src.x = (w - src.w) / 2;
    } else {
        src.h = SDL_max(1, (int)((long)w * height / width));
        src.y = (h - src.h) / 2;
    }
    SDL_Rect dst = {x, y, width, height};
    SDL_RenderCopy(app.renderer, texture, &src, &dst);
}

static size_t game_media_count(void) {
    return app.gallery.count + app.trailers.count;
}

static void draw_strip(void) {
    rect(40, STRIP_Y, 104, 104, theme.surface);
    layout_box("tile@l", 40, STRIP_Y, 104, 104);
    fit_cover(cover_peek(&app.active_game, app.active_metadata), 40, STRIP_Y, 104, 104);
    bool favorite = favorite_index(app.favorite_key) < app.favorites_count;
    int title_x = 164;
    if (favorite) {
        draw_favorite_star(title_x, STRIP_Y + 6);
        title_x += 34;
    }
    end_text(app.large, game_title(), title_x, STRIP_Y - 4, 1240 - 300 - title_x, theme.text);
    /* One meta line from what is already known: genre, year, studio, rating. */
    char meta[CATALOG_TEXT * 2 + 96] = "";
    size_t used = 0;
    const CatalogMetadata *m = app.active_metadata;
    if (m && m->genres)
        for (size_t g = 1; g < GENRE_COUNT; ++g)
            if (m->genres & (1u << (g - 1))) {
                used += (size_t)snprintf(meta + used, sizeof(meta) - used, "%s", tr(genre_names[g]));
                break;
            }
    unsigned date = m ? m->released : 0;
    char year[8] = "";
    if (app.metadata.released[0]) snprintf(year, sizeof(year), "%.4s", app.metadata.released);
    else if (date) snprintf(year, sizeof(year), "%04u", date / 10000);
    const char *studio = app.metadata.developer[0] ? app.metadata.developer : app.metadata.publisher;
    const char *parts[] = {year, studio};
    for (size_t k = 0; k < 2; ++k)
        if (parts[k][0] && used < sizeof(meta))
            used += (size_t)snprintf(meta + used, sizeof(meta) - used, "%s%s", used ? " · " : "", parts[k]);
    if (m && m->rating && used < sizeof(meta))
        snprintf(meta + used, sizeof(meta) - used, "%s%u,%u / 10", used ? " · " : "", m->rating / 10, m->rating % 10);
    end_text(app.small, meta, 164, STRIP_Y + 44, 760, theme.text2);
    const char *description = app.show_original && app.metadata.original[0] ? app.metadata.original :
                              app.metadata.description[0] ? app.metadata.description : app.port_description;
    if (description[0]) end_text(app.small, description, 164, STRIP_Y + 72, 760, theme.text3);
    char layer[64];
    snprintf(layer, sizeof(layer), tr("L3  Опис і медіа · %zu"), game_media_count());
    draw_control_hints(app.small, layer, 940, STRIP_Y + 8, 300, theme.text, true);
    if (app.notice[0]) right_text(app.small, app.notice, 940, STRIP_Y + 72, 300, theme.text2);
}

static SDL_Color kind_color(enum file_kind kind) {
    switch (kind) {
    case FILE_KIND_BASE: return theme.accent;
    case FILE_KIND_UPDATE: return theme.update;
    case FILE_KIND_DLC: return theme.dlc;
    default: return theme.text3;
    }
}

static const char *kind_label(enum file_kind kind) {
    switch (kind) {
    case FILE_KIND_BASE: return "Base";
    case FILE_KIND_UPDATE: return "Update";
    case FILE_KIND_DLC: return "DLC";
    default: return "Файл";
    }
}

/* A type label 74×28: filled in its colour when present, dashed when not. */
static void kind_box(int x, int y, enum file_kind kind, bool present, SDL_Color fill_back) {
    if (present) {
        round_rect(x, y, 74, 28, 6, kind_color(kind));
        centered_text(app.small, kind_label(kind), x, y + 3, 74, theme.on_accent);
    } else {
        ring(x, y, 74, 28, 6, 1, theme.separator);
        rect(x + 8, y, 10, 1, fill_back);
        rect(x + 30, y, 10, 1, fill_back);
        rect(x + 52, y, 10, 1, fill_back);
        rect(x + 8, y + 27, 10, 1, fill_back);
        rect(x + 30, y + 27, 10, 1, fill_back);
        rect(x + 52, y + 27, 10, 1, fill_back);
        centered_text(app.small, kind_label(kind), x, y + 3, 74, theme.text3);
    }
}

static void size_text(char *out, size_t size, uint64_t bytes, bool partial) {
    char number[32];
    if (!bytes) {
        snprintf(out, size, "%s", tr("розмір ?"));
        return;
    }
    format_bytes(number, sizeof(number), bytes);
    snprintf(out, size, "%s%s", partial ? "≈ " : "", number);
}

/* A size the catalogue page printed («443.5 MB», «4 GiB»; catalog.c
 * labeled_size) in the app's own units (app/units.h): «443,5 МБ». */
static bool page_size(const char *label, char *out, size_t size) {
    static const struct { const char *unit; double scale; } units[] = {
        {"TiB", 1099511627776.0}, {"GiB", 1073741824.0}, {"MiB", 1048576.0}, {"KiB", 1024.0},
        {"TB", 1e12}, {"GB", 1e9}, {"MB", 1e6}, {"KB", 1e3}, {"bytes", 1}, {"B", 1},
    };
    char number[24], unit[8];
    /* The host writes an estimate as «≈ 443.5 MB»: the mark stays, the number is ours. */
    const char *approx = "\xe2\x89\x88";
    bool about = !strncmp(label, approx, 3) || label[0] == '~';
    if (about) label += label[0] == '~' ? 1 : 3;
    while (*label == ' ') ++label;
    if (sscanf(label, "%23[0-9.,] %7s", number, unit) != 2) return false;
    for (char *c = number; *c; ++c)
        if (*c == ',') *c = '.';
    char *end = NULL;
    double value = strtod(number, &end);
    if (!end || *end || value <= 0) return false;
    for (size_t i = 0; i < sizeof(units) / sizeof(*units); ++i)
        if (!strcasecmp(unit, units[i].unit)) {
            char bytes[32];
            format_bytes(bytes, sizeof(bytes), (uint64_t)(value * units[i].scale + 0.5));
            snprintf(out, size, about ? "\xe2\x89\x88 %s" : "%s", bytes);
            return true;
        }
    return false;
}

static void card_status(const GameCard *card, CatalogSource source, char *out, size_t size, SDL_Color *ink) {
    char total[40];
    *ink = theme.text2;
    switch (card->state) {
    case GAME_CARD_LOADING: snprintf(out, size, "%s", tr("Перевіряю файли…")); return;
    case GAME_CARD_ERROR: *ink = theme.error; snprintf(out, size, "%s", tr("Сторінка недоступна")); return;
    case GAME_CARD_DISABLED: snprintf(out, size, "%s", tr("Каталог вимкнено")); return;
    case GAME_CARD_NOT_IN_CATALOG: snprintf(out, size, tr("Цієї гри в %s немає"), source_name(source)); return;
    case GAME_CARD_NO_FILES: snprintf(out, size, "%s", tr("Файлів немає")); return;
    case GAME_CARD_READY: break;
    }
    size_text(total, sizeof(total), card->total_bytes, card->total_partial);
    if (card->slot[GAME_SLOT_BASE] && card->slot[GAME_SLOT_UPDATE] && card->slot[GAME_SLOT_DLC])
        snprintf(out, size, tr("Усе є · %s"), total);
    else if (card->slot[GAME_SLOT_BASE] && card->slot[GAME_SLOT_UPDATE])
        snprintf(out, size, tr("Без DLC · %s"), total);
    else snprintf(out, size, tr("Файлів: %zu · %s"), card->file_count, total);
}

static void draw_card(CatalogSource source, const GameCard *card) {
    int x = card_x[source], y = CARD_Y;
    bool active = app.game_card == (size_t)source;
    SDL_Color back = active ? theme.surface2 : theme.surface;
    if (card->state == GAME_CARD_ERROR) back = mix(back, theme.error, 12);
    rect(x, y, CARD_W, CARD_H, back);
    layout_box("card", x, y, CARD_W, CARD_H);
    if (active) rect(x, y, CARD_W, 4, theme.accent);
    bool off = card->state == GAME_CARD_DISABLED || card->state == GAME_CARD_NOT_IN_CATALOG;
    text(app.normal, source_name(source), x + 16, y + 12, 200, off ? theme.text2 : theme.text);
    if (card->marked) {
        char marks[24];
        snprintf(marks, sizeof(marks), "%zu", card->marked);
        int w = width_of(app.small, marks);
        text(app.small, marks, x + CARD_W - 16 - w, y + 16, w, theme.accent);
        mark_box(x + CARD_W - 16 - w - 30, y + 28, true);
    }
    static const enum file_kind kinds[GAME_SLOT_COUNT] = {FILE_KIND_BASE, FILE_KIND_UPDATE, FILE_KIND_DLC};
    for (int s = 0; s < GAME_SLOT_COUNT; ++s) {
        int sx = x + 16 + s * 120, sy = y + 52;
        if (card->state == GAME_CARD_LOADING) {
            round_rect(sx, sy, 74, 28, 6, theme.separator);
            rect(sx, sy + 38, 88, 14, theme.separator);
            continue;
        }
        bool present = card->state == GAME_CARD_READY && card->slot[s];
        kind_box(sx, sy, kinds[s], present, back);
        char value[40];
        SDL_Color ink = theme.text2;
        if (card->state == GAME_CARD_ERROR) strcpy(value, "?");
        else if (card->state == GAME_CARD_DISABLED) strcpy(value, "—");
        else if (!present) {
            snprintf(value, sizeof(value), "%s", tr("немає"));
            ink = theme.text3;
        } else if (s == GAME_SLOT_BASE) size_text(value, sizeof(value), card->base_bytes, false);
        else if (s == GAME_SLOT_UPDATE) {
            if (card->update_display[0]) snprintf(value, sizeof(value), "v%s", card->update_display);
            else if (card->update_version[0]) snprintf(value, sizeof(value), "%s", card->update_version);
            else size_text(value, sizeof(value), card->update_bytes, false);
        } else snprintf(value, sizeof(value), tr("%zu шт."), card->dlc_count);
        /* Update keeps 96 px free on its right for «найновіше» later (DEC-5 №4). */
        text(app.small, value, sx, sy + 36, 112, ink);
    }
    char status[96];
    SDL_Color ink;
    card_status(card, source, status, sizeof(status), &ink);
    end_text(app.small, status, x + 16, y + 118, CARD_W - 32, ink);
}

static void row_name(const GameFile *file, enum file_kind kind, const FileName *name, char *out, size_t size) {
    (void)name;
    if (kind == FILE_KIND_BASE) snprintf(out, size, "%s", tr("Базова гра"));
    else if (kind == FILE_KIND_UPDATE && name->display[0]) snprintf(out, size, tr("Оновлення v%s"), name->display);
    else if (kind == FILE_KIND_UPDATE && name->version[0]) snprintf(out, size, tr("Оновлення %s"), name->version);
    else if (kind == FILE_KIND_UPDATE) snprintf(out, size, "%s", tr("Оновлення"));
    else if (kind == FILE_KIND_DLC && name->name[0] && strcasecmp(name->name, "DLC"))
        snprintf(out, size, "DLC · %.*s", (int)(size > 8 ? size - 8 : 0), name->name);
    else snprintf(out, size, "%s", tr(file->title));
}

static void draw_file_row(const GameRow *r, const GameCard *card, int y, bool focused) {
    const GameDetails *details = &app.details[r->source];
    rect(FILES_X, y, FILES_W, ROW_H, theme.surface);
    layout_box("row/files", FILES_X, y, FILES_W, ROW_H);
    if (focused) focus_ring(FILES_X, y, FILES_W, ROW_H, CORNER);
    char name[CATALOG_TEXT + 32], detail[96], size[40];
    bool marked;
    int queued = 0;
    if (r->file < 0) {
        marked = card->marked == card->file_count;
        snprintf(name, sizeof(name), tr("Усе з %s"), source_name(r->source));
        snprintf(detail, sizeof(detail), tr(plural_form(card->file_count) == 0 ? "%zu файл" :
                                            plural_form(card->file_count) == 1 ? "%zu файли" : "%zu файлів"),
                 card->file_count);
        size_text(size, sizeof(size), card->total_bytes, card->total_partial);
        mark_box(FILES_X + 16, y + ROW_H / 2, marked);
    } else {
        const GameFile *file = &details->files[r->file];
        marked = app.game_marked[r->source][r->file];
        FileName parsed;
        enum file_kind kind = game_file_kind(file, &parsed);
        /* R5b: a queued file has no check box; its state takes the size column. */
        queued = game_file_queued(r->source, (size_t)r->file);
        if (!queued) mark_box(FILES_X + 16, y + ROW_H / 2, marked);
        kind_box(FILES_X + 56, y + 18, kind, true, theme.surface);
        row_name(file, kind, &parsed, name, sizeof(name));
        char about[64] = "";
        file_name_detail(&parsed, about, sizeof(about));
        snprintf(detail, sizeof(detail), "%s%s%s", host_label(file->source), about[0] ? " · " : "", about);
        if (file->bytes) size_text(size, sizeof(size), file->bytes, false);
        else if (!page_size(file->size, size, sizeof(size)))
            snprintf(size, sizeof(size), "%s", tr(file->size[0] ? file->size : "розмір уточнюється"));
    }
    int name_x = r->file < 0 ? FILES_X + 56 : FILES_X + 142;
    int size_w = 180;
    /* «розмір уточнюється» is wider than a size: the column grows to fit it. */
    if (!queued && width_of(app.normal, size) > size_w) size_w = width_of(app.normal, size);
    text(app.normal, cut_middle(app.normal, name, FILES_X + FILES_W - size_w - 16 - name_x),
         name_x, y + 6, FILES_X + FILES_W - size_w - 16 - name_x, theme.text);
    text(app.small, detail, name_x, y + 36, 420, theme.text2);
    if (!queued) {
        right_text(app.normal, size, FILES_X + FILES_W - size_w - 16, y + 18, size_w, theme.text);
        return;
    }
    char state[64] = "";
    SDL_Color ink = theme.text;
    if (queued == 1) snprintf(state, sizeof(state), "%s", tr("у черзі"));
    else if (downloads_failed()) {
        snprintf(state, sizeof(state), "%s", tr("не вдалося"));
        ink = theme.error;
    } else {
        uint64_t have = atomic_load(&app.download.received), total = atomic_load(&app.download.total);
        char percent[16] = "";
        if (total && transfer_stage() == 0) format_percent(percent, sizeof(percent), SDL_min(100.0, 100.0 * have / total));
        if (percent[0]) snprintf(state, sizeof(state), tr("завантажується · %s"), percent);
        else snprintf(state, sizeof(state), "%s", tr(transfer_stage() == 2 ? "встановлюється" :
                                                     transfer_stage() == 1 ? "розпаковується" : "завантажується"));
    }
    right_text(app.small, state, FILES_X + FILES_W - size_w - 16, y + 8, size_w, ink);
    right_text(app.small, size, FILES_X + FILES_W - size_w - 16, y + 34, size_w, theme.text2);
}

static void draw_files(const GameCard *cards, const GameRow *rows, size_t count) {
    CatalogSource source = (CatalogSource)app.game_card;
    const GameCard *card = &cards[source];
    int first = -1;
    size_t shown = game_card_rows(rows, count, source, &first);
    if (shown) {
        size_t top = SDL_min((size_t)SDL_max(app.file_scroll, 0), shown - 1);
        for (size_t k = 0; k < ROWS_SHOWN && top + k < shown; ++k)
            draw_file_row(&rows[first + (int)(top + k)], card, FILES_Y + (int)k * ROW_STEP, top + k == app.file_index);
        if (shown > ROWS_SHOWN) {
            int track = ZONE_H - 6, thumb = SDL_max(24, track * ROWS_SHOWN / (int)shown);
            int at = (int)((track - thumb) * top / (shown - ROWS_SHOWN));
            rect(FILES_X + FILES_W - 4, FILES_Y, 4, track, theme.track);
            layout_box("scrollbar", FILES_X + FILES_W - 4, FILES_Y, 4, track);
            rect(FILES_X + FILES_W - 4, FILES_Y + at, 4, thumb, theme.text2);
        }
        return;
    }
    rect(FILES_X, FILES_Y, FILES_W, ZONE_H, theme.surface);
    layout_box("panel/files", FILES_X, FILES_Y, FILES_W, ZONE_H);
    char line[160];
    switch (card->state) {
    case GAME_CARD_ERROR:
        snprintf(line, sizeof(line), tr("Не вдалося отримати сторінку %s"), source_name(source));
        text(app.normal, line, FILES_X + FILES_PAD, FILES_Y + 24, FILES_W - 2 * FILES_PAD, theme.text);
        end_text(app.small, app.file_errors[source], FILES_X + FILES_PAD, FILES_Y + 62, FILES_W - 2 * FILES_PAD, theme.text2);
        rect(FILES_X + FILES_PAD, FILES_Y + 110, 220, 52, theme.surface2);
        layout_box("button@l", FILES_X + FILES_PAD, FILES_Y + 110, 220, 52);
        focus_ring(FILES_X + FILES_PAD, FILES_Y + 110, 220, 52, CORNER);
        draw_control_hints(app.normal, "A  Повторити", FILES_X + 44, FILES_Y + 121, 190, theme.text, false);
        break;
    case GAME_CARD_LOADING:
        text(app.normal, "Перевіряю файли…", FILES_X + FILES_PAD, FILES_Y + 24, FILES_W - 2 * FILES_PAD, theme.text2);
        break;
    case GAME_CARD_DISABLED:
        text(app.normal, "Каталог вимкнено в налаштуваннях", FILES_X + FILES_PAD, FILES_Y + 24, FILES_W - 2 * FILES_PAD, theme.text2);
        draw_control_hints(app.small, "+  Опції → Налаштування", FILES_X + FILES_PAD, FILES_Y + 64, FILES_W - 2 * FILES_PAD,
                           theme.text2, false);
        break;
    case GAME_CARD_NOT_IN_CATALOG:
        snprintf(line, sizeof(line), tr("Цієї гри в %s немає"), source_name(source));
        text(app.normal, line, FILES_X + FILES_PAD, FILES_Y + 24, FILES_W - 2 * FILES_PAD, theme.text2);
        break;
    default:
        text(app.normal, "Файлів немає", FILES_X + FILES_PAD, FILES_Y + 24, FILES_W - 2 * FILES_PAD, theme.text2);
        break;
    }
}

/* «Твій набір»: every marked file, from any source, with the space it needs. */
static void draw_set(const GameRow *rows, size_t count) {
    rect(SET_X, FILES_Y, SET_W, ZONE_H, theme.surface);
    layout_box("panel/set", SET_X, FILES_Y, SET_W, ZONE_H);
    size_t marked = 0;
    uint64_t bytes = 0;
    bool partial = false;
    for (size_t i = 0; i < count; ++i) {
        if (rows[i].file < 0 || !app.game_marked[rows[i].source][rows[i].file]) continue;
        const GameFile *file = &app.details[rows[i].source].files[rows[i].file];
        ++marked;
        if (file->bytes) bytes += file->bytes;
        else partial = true;
    }
    char header[96], total[40];
    if (!marked) {
        text(app.normal, "Твій набір", SET_X + SET_PAD, FILES_Y + 14, SET_W - 2 * SET_PAD, theme.text);
        int y = draw_paragraph("Познач файли кнопкою X, щоб додати кілька разом", SET_X + SET_PAD, FILES_Y + 56,
                               SET_W - 2 * SET_PAD, theme.text2);
        draw_control_hints(app.small, "ZR + X  Позначити все", SET_X + SET_PAD, y + 16, SET_W - 2 * SET_PAD,
                           theme.text2, false);
        return;
    }
    size_text(total, sizeof(total), bytes, partial);
    snprintf(header, sizeof(header), tr("Твій набір · %zu · %s"), marked, total);
    end_text(app.normal, header, SET_X + SET_PAD, FILES_Y + 14, SET_W - 2 * SET_PAD, theme.text);
    int y = FILES_Y + 56;
    size_t drawn = 0, limit = 3;
    for (size_t i = 0; i < count && drawn < marked; ++i) {
        if (rows[i].file < 0 || !app.game_marked[rows[i].source][rows[i].file]) continue;
        if (drawn == limit) {
            char more[48];
            snprintf(more, sizeof(more), tr("і ще %zu"), marked - limit);
            text(app.small, more, SET_X + SET_PAD, y, SET_W - 2 * SET_PAD, theme.text2);
            break;
        }
        const GameFile *file = &app.details[rows[i].source].files[rows[i].file];
        FileName parsed;
        enum file_kind kind = game_file_kind(file, &parsed);
        char name[CATALOG_TEXT + 32];
        row_name(file, kind, &parsed, name, sizeof(name));
        kind_box(SET_X + SET_PAD, y + 2, kind, true, theme.surface);
        end_text(app.small, name, SET_X + 104, y, SET_W - 124, theme.text);
        text(app.small, source_name(rows[i].source), SET_X + 104, y + 20, SET_W - 124, theme.text3);
        y += 44;
        ++drawn;
    }
    char need[40], free_text[40], line[128];
    format_bytes(free_text, sizeof(free_text), app.sd_free);
    /* Free space unread: no verdict. A partial sum is a lower bound, so the
     * shortfall is drawn with the same «≈» as the total. */
    if (app.sd_known && bytes > app.sd_free) {
        size_text(need, sizeof(need), bytes - app.sd_free, partial);
        snprintf(line, sizeof(line), tr("Бракує %s · вільно %s"), need, free_text);
        end_text(app.small, line, SET_X + SET_PAD, FILES_Y + ZONE_H - 34, SET_W - 2 * SET_PAD, theme.error);
    } else {
        snprintf(line, sizeof(line), tr("Потрібно місця: %s"), total);
        end_text(app.small, line, SET_X + SET_PAD, FILES_Y + ZONE_H - 56, SET_W - 2 * SET_PAD, theme.text2);
        if (!app.sd_known) return;
        snprintf(line, sizeof(line), tr("Вільно: %s"), free_text);
        end_text(app.small, line, SET_X + SET_PAD, FILES_Y + ZONE_H - 32, SET_W - 2 * SET_PAD, theme.text2);
    }
}

/* What A does on the page now, for the footer. */
static void draw_page_footer(const GameCard *cards) {
    char footer[320];
    size_t marked = 0;
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) marked += cards[s].marked;
    const GameCard *card = &cards[app.game_card];
    if (!marked && card->state == GAME_CARD_ERROR)
        snprintf(footer, sizeof(footer), "%s",
                 tr("A  Повторити    B  Назад    Y  У вибране    L / R  Джерело    L3  Опис    +  Опції"));
    else if (marked > 1)
        snprintf(footer, sizeof(footer),
                 tr("A  Додати %zu в чергу…    B  Назад    X  Позначити    Y  У вибране    L / R  Джерело    L3  Опис    +  Опції"),
                 marked);
    else
        snprintf(footer, sizeof(footer), "%s",
                 tr("A  Додати в чергу…    B  Назад    X  Позначити    Y  У вибране    L / R  Джерело    L3  Опис    +  Опції"));
    /* Already translated: draw_control_hints looks the whole line up again,
     * which finds nothing and keeps it. */
    draw_help_footer(footer);
}

/* The L3 layer «Опис і медіа»: the description and a strip of frames and trailers. */
static void draw_layer(void) {
    scrim();
    /* GRID-1: the work area, 40..1240, the content zone. */
    const int x = LAYOUT_LEFT, y = CONTENT_TOP, w = LAYOUT_WIDTH, h = CONTENT_BOTTOM - CONTENT_TOP;
    round_rect(x, y, w, h, CORNER, theme.surface);
    layout_box("dialog", x, y, w, h);
    text(app.large, "Опис і медіа", x + LAYOUT_INSET_DIALOG, y + 18, w - 2 * LAYOUT_INSET_DIALOG, theme.text);
    if (app.description) {
        int width, height;
        if (!SDL_QueryTexture(app.description, NULL, NULL, &width, &height)) {
            int visible = SDL_min(height - app.description_scroll, 244);
            SDL_Rect src = {0, app.description_scroll, width, visible};
            SDL_Rect dst = {x + LAYOUT_INSET_DIALOG, y + 80, width, visible};
            SDL_RenderCopy(app.renderer, app.description, &src, &dst);
        }
    } else {
        bool loading = (use_romsns_page_media() || (app.romshq_catalog_match && !app.metadata.description[0])) &&
                       (app.gallery_busy || !app.gallery_requested);
        text(app.normal, loading ? "Завантаження опису…" : "Опис недоступний", x + LAYOUT_INSET_DIALOG, y + 80, w - 2 * LAYOUT_INSET_DIALOG, theme.text2);
    }
    const char *about = app.port_description[0] && use_romsns_page_media() ? "Опис · ROMsNS" :
                        app.port_description[0] && app.romshq_catalog_match && !app.metadata.description[0] ? "Опис · ROMsHQ" :
                        app.metadata.original[0] ? (app.show_original ? "Англійський оригінал" : "Український опис") : "";
    text(app.small, about, x + w - LAYOUT_INSET_DIALOG - 268, y + 84, 268, theme.text2);
    size_t media = game_media_count();
    const int tile_w = 240, tile_h = 135, gap = 16, strip_y = y + 340;
    if (!media) {
        const char *status = app.gallery_busy || !app.gallery_requested ? "Пошук скриншотів…" :
                             app.gallery.issue[0] ? app.gallery.issue : "Скриншоти недоступні";
        text(app.normal, status, x + LAYOUT_INSET_DIALOG, strip_y + 50, w - 2 * LAYOUT_INSET_DIALOG, theme.text2);
    } else {
        size_t first = app.game_layer_index >= 4 ? app.game_layer_index - 3 : 0;
        for (size_t k = 0; k < 4 && first + k < media; ++k) {
            size_t i = first + k;
            int tx = x + LAYOUT_INSET_DIALOG + (int)k * (tile_w + gap);
            rect(tx, strip_y, tile_w, tile_h, theme.surface2);
            layout_box("tile@f", tx, strip_y, tile_w, tile_h);
            if (i < app.gallery.count) {
                const CachedCover *shot = cover_peek_url(app.gallery.screenshots[i]);
                if (shot && shot->texture) fill_cover(shot->texture, tx, strip_y, tile_w, tile_h);
                else text(app.small, "Завантаження…", tx + 16, strip_y + 56, tile_w - 32, theme.text2);
            } else {
                char label[48];
                snprintf(label, sizeof(label), tr("▶ Трейлер %zu"), i - app.gallery.count + 1);
                centered_text(app.normal, label, tx, strip_y + 52, tile_w, theme.text);
            }
            if (i == app.game_layer_index) focus_ring(tx, strip_y, tile_w, tile_h, CORNER);
        }
        char count[32];
        snprintf(count, sizeof(count), "%zu / %zu", app.game_layer_index + 1, media);
        right_text(app.small, count, x + w - 300, strip_y + tile_h + 12, 268, theme.text2);
    }
    if (app.metadata.original[0] && !(app.port_description[0] && use_romsns_page_media()))
        draw_help_footer(app.show_original ?
            "A  Відкрити    B  Закрити    X  Українською    ↑ / ↓  Опис    ← / →  Кадри" :
            "A  Відкрити    B  Закрити    X  Оригінал    ↑ / ↓  Опис    ← / →  Кадри");
    else draw_help_footer("A  Відкрити    B  Закрити    ↑ / ↓  Опис    ← / →  Кадри");
}

void draw_game_screenshots(void) {
    if (!screenshot_shown()) {
        const char *status = app.gallery_busy || !app.gallery_requested ? "Пошук скриншотів…" :
                             app.gallery.issue[0] ? app.gallery.issue : "Скриншоти недоступні";
        text(app.normal, status, 40, 281, 1200, theme.text2);
        return;
    }
    const CachedCover *shot = cover_peek_url(app.gallery.screenshots[app.screenshot_index]);
    SDL_Texture *texture = shot ? shot->texture : NULL;
    if (texture) fit_cover(texture, 0, 0, 1280, 720);
    else {
        const char *failure = app.gallery.issue[0] ? app.gallery.issue : "Скриншот недоступний";
        text(app.normal, shot ? failure : "Завантаження скриншота…", 40, 281, 1200, theme.text2);
    }
}

void draw_game(void) {
    GameCard cards[CATALOG_SOURCE_COUNT];
    static GameRow rows[GAME_ROW_CAPACITY];
    size_t count = game_page_rows(cards, rows);
    draw_strip();
    for (unsigned s = 0; s < CATALOG_SOURCE_COUNT; ++s) draw_card((CatalogSource)s, &cards[s]);
    draw_files(cards, rows, count);
    draw_set(rows, count);
    if (app.game_layer) draw_layer();
    else draw_page_footer(cards);
}

void draw_trailer(void) {
    /* The player stays dark in both themes. */
    const SDL_Color black = theme_oled.background, light = theme_oled.text;
    rect(0, 0, 1280, 720, black);
    layout_box("screen", 0, 0, 1280, 720);
    trailer_draw(app.renderer);
    const char *status = app.trailer_state == TRAILER_LOADING ? "Завантаження трейлера…" :
                         app.trailer_state == TRAILER_ERROR ? "Трейлер недоступний" :
                         app.trailer_state == TRAILER_ENDED ? "Трейлер завершено" : NULL;
    if (status) {
        rect(40, 320, 430, 52, black);
        text(app.normal, status, 55, 331, 400, light);
    }
    if (status || app.trailer_state == TRAILER_PAUSED || SDL_GetTicks64() < app.trailer_controls_until) {
        rect(0, 0, 153, 60, black);
        draw_control_hints(app.small, "B  Назад", 25, 17, 115, light, false);
        rect(0, 662, 1280, 58, black);
        const char *controls = app.trailer_state == TRAILER_ERROR || app.trailer_state == TRAILER_ENDED ?
            "A  Відтворити знову" : "A  Пауза / Відтворити    ← / →  ±10 с";
        draw_control_hints(app.small, controls, 40, 676, 760, light, false);
        if (app.trailers.count > 1) {
            char page[64];
            snprintf(page, sizeof(page), "L / R    %zu / %zu", app.trailer_index + 1, app.trailers.count);
            draw_control_hints(app.small, page, 1000, 676, 230, light, true);
        }
    }
}
