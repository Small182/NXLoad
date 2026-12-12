#ifndef NXLOAD_UI_LAYOUT_H
#define NXLOAD_UI_LAYOUT_H

/* TOK-1 §5.3: the screen's zones and columns, Hub's chrome (header band
 * 0–86, content 97–636, footer band 646–720) on our 12-column grid.
 * Screens take their y values from here; GRID-1 reuses the columns. */

/* Columns: margins 40, twelve 78 px columns, gutter 24 (work area 40–1240). */
#define LAYOUT_MARGIN 40
#define LAYOUT_COLUMN 78
#define LAYOUT_GUTTER 24
#define LAYOUT_LEFT LAYOUT_MARGIN
#define LAYOUT_RIGHT (1280 - LAYOUT_MARGIN)
#define LAYOUT_WIDTH (LAYOUT_RIGHT - LAYOUT_LEFT)

/* The header and footer lines: 1 px of theme.line from x 30 to 1250. */
#define LINE_LEFT 30
#define LINE_WIDTH 1220
#define HEADER_LINE_Y 86
#define FOOTER_LINE_Y 646

/* The screen title: 28 px (app.large) at x 40, baseline y 70. */
#define TITLE_X 40
#define TITLE_BASELINE 70

/* The content band, between the two lines. */
#define CONTENT_TOP 97
#define CONTENT_BOTTOM 636

/* The footer hint row: right edge 1220, the words' top at 675 as Hub draws
 * them (BUTTON_POS.y, top-aligned); 8 px from a glyph to its words, 16 px
 * between hints. Labels shrink to 0.6 of their width before a hint drops. */
#define FOOTER_RIGHT 1220
#define FOOTER_TEXT_TOP 675
#define FOOTER_GLYPH_GAP 8
#define FOOTER_HINT_GAP 16
/* Hub's hint glyph height. */
#define FOOTER_GLYPH 26

/* List rows (Hub's game list): 70 high at a 72 pitch. */
#define LIST_ROW_H 70
#define LIST_ROW_PITCH 72

/* Corners of rows, cards, tiles, panels and dialogs; pills and round
 * glyphs keep their own shape. */
#define CORNER 5

#endif
