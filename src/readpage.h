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

#endif
