/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TORTOS_READPAGE_H
#define TORTOS_READPAGE_H

#include <stdbool.h>

#include "epub.h"

/* A chapter's words laid out in pages for Lore's reading screen (#102): lines
 * broken at spaces to a width, and pages that never cut a line.
 *
 * Nothing here draws or knows a font. The caller says how wide a run of the
 * text is, which is what lets the check lay a chapter out with a ruler of its
 * own and count. */

/* The width in pixels of `n` bytes at `s`, set as a heading or as body text */
typedef int (*rp_measure)(void *ctx, const char *s, int n, bool heading);

typedef struct {
	int  from, to;      /* its bytes in the chapter's text, [from, to) */
	int  y;             /* its top, down from the page's */
	int  page;
	bool heading;
} rp_line;

typedef struct {
	rp_line *lines;
	int      nlines, npages;
} rp_pages;

typedef struct {
	int width;          /* of a line */
	int height;         /* of a page */
	int line_h;         /* a line of body text, top to top */
	int head_h;         /* a line of a heading */
	int gap;            /* more, between paragraphs */
} rp_box;

/* False when memory runs out. A word wider than a line has a line to itself,
 * and runs past its edge. rp_free what it fills. */
bool rp_layout(const epub_text *t, const rp_box *box, rp_measure measure, void *ctx,
               rp_pages *out);
void rp_free(rp_pages *p);

/* The line a byte of the text is in: the one holding it, or for a byte
 * between two lines (the space or the '\n' a line was broken at) the line
 * before. -1 with no lines. */
int rp_line_of(const rp_pages *p, int byte);

/* Which of a chapter's pieces open a sentence, for moving by one: starts[i]
 * for marks[i], `n` of them. A book marked word by word is moved through a
 * sentence at a time, its words grouped; a piece that is a whole sentence, or
 * a whole paragraph, is what it is.
 *
 * A piece opens a sentence when what is before it in the text, closing quotes
 * and brackets passed over, is a full stop, a question or exclamation mark,
 * an ellipsis, or the end of a paragraph, or nothing. So does a piece with no
 * place in the text, and the first. "Mr. Smith" is two by this rule, which
 * costs a press. */
void rp_sentences(const epub_text *t, int n, bool *starts);

/* AUTOREAD (#110): a chapter read at a speed, line after line, while a sweep
 * brings each next screenful down the page behind the reader, so the words
 * never move. `p` is the chapter laid out as one column (a page as tall as it
 * needs), and nothing here draws.
 *
 * When each line is reached, in seconds from the chapter's start: at[i] for
 * line i and at[nlines] for its end, nlines + 1 of them. A line takes the time
 * its words take at `wpm`, and never less than half a full line's, so a short
 * line of dialogue does not rush by; a full line's words are the average of
 * the lines broken at a space, which is neither a heading nor the last line
 * of a paragraph. */
void rp_line_times(const epub_text *t, const rp_pages *p, int wpm, double *at);

/* How far down the column the reading has come `clock` seconds into the
 * chapter, for the page to scroll by: line i's top at at[i], moving evenly to
 * line i + 1's top by at[i + 1], so the gap after a paragraph is passed in its
 * last line's time, and the last line's foot at at[nlines]. Before the start
 * it is the first line's top, after the end the last line's foot. `line`, when
 * not NULL, is the line being read: the last whose time has come. */
double rp_read_y(const rp_pages *p, const rp_box *box, const double *at, double clock, int *line);

/* The screenfuls from line `first` on, each as many lines as fit in `height`
 * whole and the next starting on the line after, so none is read twice:
 * tops[k] is screenful k's first line, and tops[n] is nlines. Returns n;
 * `tops` has room for nlines - first + 1. */
int rp_screens(const rp_pages *p, const rp_box *box, int first, int height, int *tops);

/* Where things are `clock` seconds into the chapter. The band, `band` tall and
 * the page's color, has its lower edge one line behind the reader: while line
 * i is read it wipes line i - 1, top to bottom. The sweep line is its upper
 * edge. Above the line is screenful `sweep` + 1, the one coming; below the
 * band, screenful `sweep`, the one being read or just read. */
typedef struct {
	int    line;        /* the line being read */
	int    screen;      /* the screenful it is in */
	int    sweep;       /* the screenful whose span the sweep line is in; -1 before
	                     * it has come onto the first, which stands whole */
	double y;           /* the sweep line, down from the top of that screenful */
} rp_sweep;

void rp_sweep_at(const rp_pages *p, const rp_box *box, const double *at, const int *tops, int n,
                 double clock, int band, rp_sweep *out);

#endif
