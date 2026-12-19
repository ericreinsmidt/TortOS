/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TORTOS_READSTYLE_H
#define TORTOS_READSTYLE_H

/* HOW A BOOK TO READ LOOKS (#110): its font, its size, its colors and how fast
 * it scrolls by itself. One setting each for every book, kept in the device's
 * settings under the RS_KEY_ names; the place in a book is the book's own.
 *
 * The fonts are on the card in TortOS/fonts/, from res/fonts/reading/, each
 * a regular face and an italic, credited in THIRD-PARTY-LICENSES.md. They are
 * opened when a book's page is, never at boot.
 *
 * A SIZE IS AN X-HEIGHT, the height of a small x in pixels on the 1024x768
 * screen, because that is what makes two fonts look the same size: Crimson
 * Pro's x is small for its point size, Inter's large. Each font's point size
 * for each is in its table, the smallest whose x is that tall, measured with
 * SDL_ttf; tools/readstyle-check.c measures them again and fails when a table
 * and its font disagree. The italic is set at its regular face's size.
 *
 * Pure: names, numbers and colors, nothing opened or drawn. */

#define RS_SIZES 3

typedef struct {
	const char *key, *label;
	const char *file, *italic;  /* in TortOS/fonts/ */
	int pt[RS_SIZES];           /* its point size for each of RS_SIZE_LIST */
} rs_font;

typedef struct {
	const char *key, *label;
	int x_height;
} rs_size;

/* 0xRRGGBB: the page, its words, what is dim on it (the bars' words, the
 * progress line's track) and its accent (the progress line) */
typedef struct {
	const char *key, *label;
	unsigned page, text, dim, accent;
} rs_colors;

#define RS_FONT_COUNT   4
#define RS_COLORS_COUNT 4

extern const rs_font   RS_FONT_LIST[RS_FONT_COUNT];
extern const rs_size   RS_SIZE_LIST[RS_SIZES];
extern const rs_colors RS_COLORS_LIST[RS_COLORS_COUNT];

#define RS_KEY_FONT   "read.font"
#define RS_KEY_SIZE   "read.size"
#define RS_KEY_COLORS "read.colors"
#define RS_KEY_SPEED  "read.speed"

/* Autoscroll, in words a minute */
#define RS_SPEED_MIN     200
#define RS_SPEED_MAX     600
#define RS_SPEED_STEP    50
#define RS_SPEED_DEFAULT 250

/* Where a saved key is in its list, or the default's (Literata, Medium,
 * Night) when it names none: a setting from a later version, or nothing yet */
int rs_font_index(const char *key);
int rs_size_index(const char *key);
int rs_colors_index(const char *key);

/* A saved speed, put on a step between the two ends; the default when it is
 * not a number */
int rs_speed(const char *saved);

#endif
