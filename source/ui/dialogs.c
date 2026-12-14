#define _GNU_SOURCE
#include "dialogs.h"

#include <stdio.h>
#include <string.h>

#include "install.h"
#include "language.h"
#include "storage.h"
#include "updater.h"
#include "app/history.h"
#include "app/queue.h"
#include "app/saved.h"
#include "app/units.h"
#include "app/selection.h"
#include "app/transfer_state.h"
#include "ui/dialog.h"
#include "ui/draw.h"
#include "ui/hints.h"
#include "ui/input_game.h"
#include "ui/layout.h"

/* GRID-1: columns 1-10 (142..1138), the text and the B box at the inset. */
#define UPDATE_X 142
#define UPDATE_W 996
#define UPDATE_TEXT_X (UPDATE_X + LAYOUT_INSET_DIALOG_UPDATE)

static void draw_update_details(const char *version) {
    /* A layer: the ring of the settings row below goes with the scrim. */
    scrim();
    rect(UPDATE_X, 106, UPDATE_W, 508, theme.surface);
    layout_box("dialog/update", UPDATE_X, 106, UPDATE_W, 508);
    text(app.large, "Деталі оновлення", UPDATE_TEXT_X, 126, UPDATE_NOTES_WIDTH, theme.text);
    text(app.small, version, UPDATE_TEXT_X, 178, UPDATE_NOTES_WIDTH, theme.text2);
    if (!app.update_line_count)
        text(app.normal, "Опис оновлення недоступний", UPDATE_TEXT_X, UPDATE_NOTES_Y, UPDATE_NOTES_WIDTH, theme.text2);
    for (int row = 0; row < UPDATE_NOTES_ROWS && app.update_details_scroll + row < app.update_line_count; ++row) {
        int i = app.update_details_scroll + row;
        char line[256];
        size_t length = app.update_lines[i].length;
        memcpy(line, app.update_check.details + app.update_lines[i].offset, length);
        line[length] = 0;
        text(app.small, line, UPDATE_TEXT_X, UPDATE_NOTES_Y + row * UPDATE_NOTES_LINE, UPDATE_NOTES_WIDTH, theme.text);
    }
    if (app.update_line_count > UPDATE_NOTES_ROWS) {
        draw_control_hints(app.small, "↑ / ↓  Прокрутити", UPDATE_TEXT_X, 576, 480, theme.text2, false);
        int height = UPDATE_NOTES_LINE * UPDATE_NOTES_ROWS;
        int thumb = SDL_max(16, height * UPDATE_NOTES_ROWS / app.update_line_count);
        int top = (height - thumb) * app.update_details_scroll / (app.update_line_count - UPDATE_NOTES_ROWS);
        rect(1107, UPDATE_NOTES_Y, 3, height, theme.track);
        layout_box("scrollbar", 1107, UPDATE_NOTES_Y, 3, height);
        rect(1107, UPDATE_NOTES_Y + top, 3, thumb, theme.accent);
    }
    rect(UPDATE_X + UPDATE_W - LAYOUT_INSET_DIALOG_UPDATE - 278, 567, 278, 38, theme.surface2);
    layout_box("button@r", UPDATE_X + UPDATE_W - LAYOUT_INSET_DIALOG_UPDATE - 278, 567, 278, 38);
    draw_control_hints(app.small, "B  Назад", 832, 576, 250, theme.text, true);
}

/* M6 (README §2.10): «Вийшла версія X», B Пізніше · A Оновити, and X «Що
 * нового» only when the release notes came with the check. */
const Dialog *update_offer_dialog(void) {
    static char offer_title[96];
    static Dialog dialog;
    const UpdateBuild *build = &app.update_check.build;
    if (build->version[0])
        snprintf(offer_title, sizeof(offer_title), tr("Вийшла версія %s"), build->version);
    else
        snprintf(offer_title, sizeof(offer_title), "%s", tr("Вийшла нова версія NXLoad"));
    dialog = (Dialog){
        .kind = DIALOG_ORDINARY, .title = offer_title,
        .lines = {"Оновлення встановиться після завершення черги.", app.update_target},
        .back = "Пізніше", .action = "Оновити",
        .extra = app.update_check.details[0] ? "Що нового" : NULL,
    };
    return &dialog;
}

void draw_update_dialog(void) {
    if (app.update_details_open) {
        const UpdateBuild *build = &app.update_check.build;
        char line[112];
        if (build->version[0])
            snprintf(line, sizeof(line), tr("Версія %s"), build->version);
        else
            snprintf(line, sizeof(line), "Доступне оновлення");
        draw_update_details(line);
        return;
    }
    dialog_draw(update_offer_dialog());
}

static void draw_update_spinner(int x, int y) {
    static const SDL_FPoint directions[] = {
        {0, -1}, {0.5f, -0.866f}, {0.866f, -0.5f}, {1, 0}, {0.866f, 0.5f}, {0.5f, 0.866f},
        {0, 1}, {-0.5f, 0.866f}, {-0.866f, 0.5f}, {-1, 0}, {-0.866f, -0.5f}, {-0.5f, -0.866f},
    };
    static const int triangles[] = {0, 1, 2, 0, 2, 3};
    const size_t segments = sizeof(directions) / sizeof(*directions);
    const size_t head = SDL_GetTicks64() / UPDATE_SPINNER_FRAME_MS % segments;
    for (size_t i = 0; i < segments; ++i) {
        unsigned age = (unsigned)((head + segments - i) % segments);
        unsigned bright = 100 - 6 * age;
        SDL_Color color = {
            (theme.text.r * bright + theme.surface.r * (100 - bright)) / 100,
            (theme.text.g * bright + theme.surface.g * (100 - bright)) / 100,
            (theme.text.b * bright + theme.surface.b * (100 - bright)) / 100, 255,
        };
        float dx = directions[i].x, dy = directions[i].y;
        float inner_x = x + 24 * dx, inner_y = y + 24 * dy;
        float outer_x = x + 37 * dx, outer_y = y + 37 * dy;
        SDL_Vertex spoke[] = {
            {.position = {inner_x - 3 * dy, inner_y + 3 * dx}, .color = color},
            {.position = {outer_x - 3 * dy, outer_y + 3 * dx}, .color = color},
            {.position = {outer_x + 3 * dy, outer_y - 3 * dx}, .color = color},
            {.position = {inner_x + 3 * dy, inner_y - 3 * dx}, .color = color},
        };
        SDL_RenderGeometry(app.renderer, NULL, spoke, 4, triangles, 6);
        icon_circle((int)(inner_x + 0.5f), (int)(inner_y + 0.5f), 3, 3, color);
        icon_circle((int)(outer_x + 0.5f), (int)(outer_y + 0.5f), 3, 3, color);
    }
}

void draw_update_progress(void) {
    rect(0, 0, 1280, 720, theme.background);
    layout_box("screen", 0, 0, 1280, 720);
    /* GRID-1: columns 2..9 (244..1036), text on the dialog inset. */
    enum { PX = 244, PW = 792, TX = PX + LAYOUT_INSET_DIALOG, TW = PW - 2 * LAYOUT_INSET_DIALOG };
    rect(PX, 216, PW, 268, theme.surface);
    layout_box("dialog", PX, 216, PW, 268);
    text(app.large, "Оновлення NXLoad", TX, 245, TW, theme.text);
    if (update_waiting_for_install()) {
        centered_text(app.normal, "Очікуйте встановлення", TX, 323, TW, theme.accent);
        draw_update_spinner(640, 410);
        return;
    }
    text(app.normal, "Завантаження оновлення NXLoad…", TX, 323, TW, theme.text2);
    uint64_t total = atomic_load(&app.download.total);
    if (!total) return;
    uint64_t have = atomic_load(&app.download.received);
    double progress = SDL_min(1.0, (double)have / total);
    rect(TX, 382, TW, 8, theme.track);
    rect(TX, 382, (int)(TW * progress), 8, theme.accent);
    char line[96];
    snprintf(line, sizeof(line), tr("%.1f%%  ·  %.1f / %.1f МіБ  ·  %.1f МіБ/с"),
             100 * progress, have / 1048576.0, total / 1048576.0, app.speed / 1048576.0);
    text(app.small, line, TX, 405, TW, theme.text2);
}

/* Ukrainian has three plural forms: 1 (21, 31...), 2-4 (22-24...), the rest. */
static const char *queue_line(size_t count) {
    if (count % 10 == 1 && count % 100 != 11)
        return "У черзі %zu завантаження. Воно стане на паузу. Продовжити можна після наступного запуску.";
    if (count % 10 >= 2 && count % 10 <= 4 && (count % 100 < 12 || count % 100 > 14))
        return "У черзі %zu завантаження. Вони стануть на паузу. Продовжити можна після наступного запуску.";
    return "У черзі %zu завантажень. Вони стануть на паузу. Продовжити можна після наступного запуску.";
}

const Dialog *exit_dialog(void) {
    static char queued[192];
    static Dialog dialog;
    dialog = (Dialog){.kind = DIALOG_RISKY, .title = "Вийти з NXLoad?", .back = "Ні", .action = "Вийти"};
    size_t line = 0;
    if (app.download_busy && app.active_transfer.app_update) {
        /* R3 item 8: main.c at exit sets download.cancelled for this transfer
         * too, and stage_update() then unlinks NXLoad.nro.new; the running
         * NXLoad.nro is never touched. */
        dialog.lines[line++] = "Оновлення NXLoad буде перервано.";
        dialog.lines[line++] = "Поточна версія лишиться; оновлення можна почати знову.";
    } else if (app.download_busy && transfer_stage() != 0) {
        dialog.lines[line++] = app.confirm_exit_installing ?
            "Встановлення буде перервано." : "Розпакування буде перервано.";
        dialog.lines[line++] = "Незавершену операцію не можна буде продовжити з цього місця.";
    }
    if (app.queue_count) {
        snprintf(queued, sizeof(queued), tr(queue_line(app.queue_count)), app.queue_count);
        dialog.lines[line++] = queued;
    }
    return &dialog;
}

void draw_exit_confirmation(void) {
    dialog_draw(exit_dialog());
}

const Dialog *installer_dialog(void) {
    static char guide[148];
    static Dialog dialog;
    bool busy = app.download_busy || queue_runnable();
    snprintf(guide, sizeof(guide), "%s%s", tr("У DBI відкрий Browse SD Card → "), NXLOAD_DOWNLOAD_RELATIVE);
    dialog = (Dialog){
        .kind = DIALOG_RISKY, .title = "Відкрити встановлювач DBI?",
        .lines = {app.installer_file,
                  "NXLoad закриється, і відкриється DBI. Після DBI ви опинитеся на HOME, а не в NXLoad.",
                  busy ? "DBI можна відкрити після завершення черги" :
                  app.installer_error ? app.installer_error : guide},
        .back = "Ні", .action = "Відкрити DBI", .disabled = busy,
    };
    if (app.installer_reason[0]) {
        dialog.lines[3] = dialog.lines[2];
        dialog.lines[2] = dialog.lines[1];
        dialog.lines[1] = app.installer_reason;
    }
    return &dialog;
}

void draw_installer_dialog(void) {
    dialog_draw(installer_dialog());
}

static bool space_short;

void add_space_short(bool open) {
    space_short = open;
}

bool add_space_is_short(void) {
    return space_short;
}

/* «5,6 ГБ», or «≥ 5,6 ГБ» when some file has no known size. */
static void set_bytes(char *out, size_t size, uint64_t bytes, bool partial) {
    char number[32];
    format_bytes(number, sizeof(number), bytes);
    snprintf(out, size, "%s%s", partial ? "≥ " : "", number);
}

/* M9: the set's known size does not fit on the microSD at all. */
static const Dialog *space_dialog(void) {
    static Dialog dialog;
    static char line[128];
    GameSet set;
    game_set_describe(&set);
    char need[40], free_text[32];
    set_bytes(need, sizeof(need), set.bytes, set.unknown != 0);
    format_bytes(free_text, sizeof(free_text), app.sd_free);
    snprintf(line, sizeof(line), tr("Потрібно %s, вільно %s"), need, free_text);
    dialog = (Dialog){
        .kind = DIALOG_ORDINARY, .title = "Бракує місця", .lines = {line},
        .back = "Назад", .action = "До збережених",
    };
    return &dialog;
}

/* M2 (design README §2.5, board 05): three ways for the whole set, each with
 * the space it takes; focus on the first, no memory of the last choice. */
static const Dialog *add_dialog(void) {
    static Dialog dialog;
    static char subtitle[CATALOG_TEXT + 160], sources[320], unknown[64], notes[3][128], status[160];
    static const char *const unknown_forms[] = {"%zu файл без розміру", "%zu файли без розміру",
                                                "%zu файлів без розміру"};
    static const char *const count_forms[] = {"%zu файл", "%zu файли", "%zu файлів"};
    GameSet set;
    game_set_describe(&set);
    const char *title = app.active_metadata ? app.active_metadata->title : app.active_game.title;
    bool partial = set.unknown != 0, known = set.bytes != 0;
    char once[40], twice[40], what[96];
    set_bytes(once, sizeof(once), set.bytes, partial);
    set_bytes(twice, sizeof(twice), set.bytes * 2, partial);
    if (set.count == 1) snprintf(what, sizeof(what), "%s", set.first);
    else snprintf(what, sizeof(what), tr(count_forms[plural_form(set.count)]), set.count);
    if (known) snprintf(subtitle, sizeof(subtitle), "%.120s · %s · %s", title, what, once);
    else snprintf(subtitle, sizeof(subtitle), "%.120s · %s", title, what);
    snprintf(sources, sizeof(sources), "%s", set.sources);
    unknown[0] = 0;
    if (partial && set.count > 1) snprintf(unknown, sizeof(unknown), tr(unknown_forms[plural_form(set.unknown)]), set.unknown);
    bool unpack = set.all_archive;
    if (known) {
        snprintf(notes[0], sizeof(notes[0]), tr("Файли лишаться в «Збережених» · займуть %s"), once);
        snprintf(notes[1], sizeof(notes[1]), tr("На час встановлення потрібно до %s"), twice);
        snprintf(notes[2], sizeof(notes[2]), tr("Після встановлення звільниться %s"), once);
    } else {
        snprintf(notes[0], sizeof(notes[0]), "%s", tr("Файли лишаться в «Збережених»"));
        snprintf(notes[1], sizeof(notes[1]), "%s", tr("На час встановлення потрібно більше місця"));
        snprintf(notes[2], sizeof(notes[2]), "%s", tr("Після встановлення файли зникнуть зі «Збережених»"));
    }
    unsigned alert = 0;
    status[0] = 0;
    bool short_install = false;
    if (app.sd_known) {
        char free_text[32], lack[40];
        format_bytes(free_text, sizeof(free_text), app.sd_free);
        if (set.bytes > app.sd_free) alert |= 1u;
        if (!known) {
            snprintf(status, sizeof(status), tr("Вільно: %s"), free_text);
        } else if (set.bytes * 2 > app.sd_free) {
            alert |= 6u;
            short_install = true;
            format_bytes(lack, sizeof(lack), set.bytes * 2 - app.sd_free);
            snprintf(status, sizeof(status), tr("Для встановлення бракує %s · вільно %s"), lack, free_text);
        } else {
            snprintf(status, sizeof(status), tr("Місця вистачає для будь-якого варіанта · вільно %s"), free_text);
        }
    }
    if (!known) alert = 0;
    dialog = (Dialog){
        .kind = DIALOG_ORDINARY, .title = "Додати в чергу",
        .lines = {subtitle, sources[0] ? sources : NULL, sources[0] && unknown[0] ? unknown : NULL},
        .rows = {unpack ? "Лише розпакувати" : "Лише завантажити",
                 unpack ? "Розпакувати й встановити" : "Завантажити й встановити",
                 unpack ? "Розпакувати, встановити й видалити NSP" : "Завантажити, встановити й видалити NSP"},
        .row_notes = {notes[0], notes[1], notes[2]}, .row_alert = alert,
        .row_count = set.all_xci ? 2 : 3, .row = &app.download_choice,
        .status = status[0] ? status : NULL, .status_alert = short_install, .status_tick = known && !short_install,
        .back = "Назад", .action = "Додати в чергу",
    };
    return &dialog;
}

const Dialog *choose_download_dialog(void) {
    if (app.batch_count && space_short) return space_dialog();
    if (app.batch_count && !app.draft_transfer.homebrew_port) return add_dialog();
    static Dialog dialog;
    static char title[CATALOG_TEXT + 48];
    bool unpack = app.draft_transfer.unpack;
    /* R5: several marked files on the game page: one dialog for the set. */
    if (app.batch_count > 1) {
        unsigned form = plural_form(app.batch_count);
        snprintf(title, sizeof(title), tr(form == 0 ? "%s · %zu файл" : form == 1 ? "%s · %zu файли" : "%s · %zu файлів"),
                 app.active_metadata ? app.active_metadata->title : app.active_game.title, app.batch_count);
    }
    dialog = (Dialog){
        .kind = DIALOG_ORDINARY, .title = app.batch_count > 1 ? title : "Дія з файлом",
        .lines = {app.batch_count > 1 ? "Кожен файл стане в чергу окремо, з однаковою дією." : app.draft_transfer.name},
        .rows = {unpack ? "Розпакувати" : "Завантажити",
                 unpack ? "Розпакувати й встановити" : "Завантажити й встановити"},
        .row_count = 2, .row = &app.download_choice, .back = "Назад", .action = "Обрати",
    };
    return &dialog;
}


/* M3: «Зараз» or one queued row with data; M4: a set with data in some. */
static const Dialog *cancel_dialog(void) {
    static char title[96], what[160], have_text[32], total_text[32], gone[192], rest[96], action[96];
    static Dialog dialog;
    size_t count = cancel_set_count();
    uint64_t have = 0, total = 0;
    if (count == 1) {
        if (!cancel_has_now(&have, &total) || !have) cancel_data_count(&have), total = 0;
        format_bytes(have_text, sizeof(have_text), have);
        format_bytes(total_text, sizeof(total_text), total);
        if (total > have) snprintf(what, sizeof(what), tr("Завантажено %s з %s. Цю частину буде видалено з microSD."),
                                   have_text, total_text);
        else snprintf(what, sizeof(what), tr("Завантажено %s. Цю частину буде видалено з microSD."), have_text);
        dialog = (Dialog){
            .kind = DIALOG_MICROSD, .title = "Скасувати і видалити скачане?",
            .lines = {cancel_first_name(), what},
            .back = "Ні, залишити", .action = "Так, скасувати · утримуй A",
        };
        return &dialog;
    }
    size_t with_data = cancel_data_count(&have);
    format_bytes(have_text, sizeof(have_text), have);
    snprintf(title, sizeof(title), tr(plural_form(count) == 2 ? "Скасувати %zu завантажень?" : "Скасувати %zu завантаження?"),
             count);
    snprintf(gone, sizeof(gone), tr("У %zu уже є скачане: %s буде видалено з microSD."), with_data, have_text);
    snprintf(rest, sizeof(rest), "%s", with_data < count ? tr("Решта просто зникне з черги.") : "");
    snprintf(action, sizeof(action), tr("Скасувати %zu · утримуй A"), count);
    dialog = (Dialog){
        .kind = DIALOG_MICROSD, .title = title, .lines = {gone, rest[0] ? rest : NULL},
        .back = "Ні", .action = action,
    };
    return &dialog;
}

/* M7: the marked saved files, else the focused one. */
static const Dialog *delete_dialog(void) {
    static const char *const titles[] = {"Видалити %zu файл · %s?", "Видалити %zu файли · %s?",
                                         "Видалити %zu файлів · %s?"};
    static char title[128], names[320], also[192], space[128], bytes_text[32];
    static Dialog dialog;
    uint64_t bytes;
    size_t count = delete_set_count(&bytes);
    format_bytes(bytes_text, sizeof(bytes_text), bytes);
    snprintf(title, sizeof(title), tr(titles[plural_form(count)]), count, bytes_text);
    names[0] = 0;
    for (size_t i = 0; i < count && i < 3; ++i) {
        size_t used = strlen(names);
        snprintf(names + used, sizeof(names) - used, "%s%.90s", i ? ", " : "", delete_set_name(i));
    }
    if (count > 3) {
        size_t used = strlen(names);
        snprintf(names + used, sizeof(names) - used, tr(" і ще %zu"), count - 3);
    }
    size_t rows = delete_queue_rows(), busy = delete_busy_count();
    also[0] = 0;
    if (rows) snprintf(also, sizeof(also), tr("З черги зникне: %zu."), rows);
    if (busy) {
        size_t used = strlen(also);
        snprintf(also + used, sizeof(also) - used, tr("%sЗайнятий файл залишиться: %zu."), used ? " " : "", busy);
    }
    uint64_t available, capacity;
    space[0] = 0;
    if (sd_space(&available, &capacity)) {
        char after[32], total[32];
        format_bytes(after, sizeof(after), available + bytes < capacity ? available + bytes : capacity);
        format_bytes(total, sizeof(total), capacity);
        snprintf(space, sizeof(space), tr("Після видалення вільно %s з %s"), after, total);
    }
    dialog = (Dialog){
        .kind = DIALOG_MICROSD, .title = title,
        .lines = {names, also[0] ? also : space[0] ? space : NULL, also[0] && space[0] ? space : NULL},
        .back = "Ні", .action = "Видалити · утримуй A",
    };
    return &dialog;
}

/* M5 «Встановити» on «Збережені» (R6). */
static const Dialog *install_dialog(void) {
    static char title[64], first[64];
    static Dialog m5_dialog;
    uint64_t bytes;
    bool all_xci;
    size_t skipped;
    size_t count = saved_install_count(&bytes, &all_xci, &skipped);
    char size[32];
    format_bytes(size, sizeof(size), bytes);
    snprintf(first, sizeof(first), tr("Встановити · %s"), size);
    unsigned form = plural_form(count);
    if (count > 1) snprintf(title, sizeof(title), tr(form == 0 ? "%zu файл" : form == 1 ? "%zu файли" : "%zu файлів"), count);
    m5_dialog = (Dialog){
        .kind = DIALOG_ORDINARY, .title = count > 1 ? title : "Дія з файлом",
        .lines = {count > 1 ? "Кожен файл стане в чергу окремо, з однаковою дією." : saved_install_name(),
                  skipped ? "Інші позначені формати тут не встановлюються" : NULL},
        .rows = {first, "Встановити й видалити NSP"},
        .row_count = all_xci ? 1 : 2, .row = saved_install_choice(), .back = "Назад", .action = "Встановити",
    };
    return &m5_dialog;
}

/* HIST-1: «Очистити історію» (a record only: no file on the card goes). */
static const Dialog *clear_history_dialog(void) {
    static char lead[96];
    static Dialog clear_box;
    snprintf(lead, sizeof(lead), tr("Записів: %zu. Файли на картці залишаться."), history_count());
    clear_box = (Dialog){
        .kind = DIALOG_MICROSD, .title = "Очистити історію?", .lines = {lead},
        .back = "Ні", .action = "Очистити · утримуй A",
    };
    return &clear_box;
}

const Dialog *downloads_dialog(void) {
    if (clear_history_open()) return clear_history_dialog();
    if (saved_install_open()) return install_dialog();
    return delete_dialog_open() ? delete_dialog() : cancel_dialog();
}
