#ifndef NXLOAD_UI_INPUT_GAME_H
#define NXLOAD_UI_INPUT_GAME_H

#include "app/app.h"

/* The game page's buttons (tabs, files, media, trailer, full-screen shot), split out of main.c's input(). */
void input_trailer(u64 buttons);
/* Stops the trailer and closes it, as leaving the page does; nothing if none is open. */
void close_trailer(void);
void input_fullscreen_shot(u64 buttons);
void input_game(u64 buttons);
/* R5 game page: focus each frame, «+» items, and the set the dialog adds. */
void game_page_settle(void);
void game_page_mark_all(void);
bool game_page_all_marked(void);
void game_page_retry(void);
bool game_page_failed(void);
void game_batch_enqueue(size_t choice);
/* R5b: 0 not queued, 1 waiting, 2 the active transfer. */
int game_file_queued(CatalogSource source, size_t file);
/* The marked set as M2 and M9 describe it. */
typedef struct {
    size_t count, unknown;      /* files; files without a known size */
    uint64_t bytes;             /* known sizes only */
    bool all_xci, all_archive;  /* every file is, by its name */
    char first[96];             /* the first file: «Base», «Update v1.3.2», «DLC «…»» */
    char sources[320];          /* «Base з NSRoms · Update v1.3.2 з ROMsHQ · 2 DLC» */
} GameSet;
void game_set_describe(GameSet *set);
void game_batch_cancel(void);

#endif
