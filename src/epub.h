/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TORTOS_EPUB_H
#define TORTOS_EPUB_H

#include <stdbool.h>
#include <stddef.h>

/* A BOOK TO READ ALONG WITH (#102). An EPUB 3 with media overlays: the book's
 * text, its audio, and SMIL files pairing each piece of the text (a word, a
 * sentence or a paragraph, whatever the book marks) with the stretch of audio
 * that reads it. Lore plays the audio and shows the text, the piece being read
 * lit.
 *
 * Making such a book is not TortOS's: it is a desktop job (Storyteller makes
 * them from an EPUB and its audiobook). This only reads them.
 *
 * Its own small zip and XML reading rather than a library: the launcher links
 * zlib already, and an EPUB uses a sliver of either format. Pure: no SDL,
 * nothing but the file, so tools/epub-check.c can hand it books it builds.
 *
 * Every path in and out is the part's name in the zip, "OEBPS/text/ch1.xhtml",
 * with the book's own relative links ("../audio/ch1.mp3", "ch%201.xhtml")
 * already resolved. */

typedef struct epub epub;

/* NULL when the file is not a zip this can read: not one at all, cut short,
 * or zip64, which no book needs */
epub *epub_open(const char *path);
void epub_close(epub *e);

/* A part, inflated when it is stored compressed, with a NUL after it that
 * `len` does not count. NULL when it is missing, damaged (its CRC does not
 * match), or bigger than EPUB_PART_MAX, which no page of text is. free() it. */
#define EPUB_PART_MAX (4u << 20)
char *epub_read(epub *e, const char *name, size_t *len);

/* Where a part's bytes are in the file, and whether they are stored as they
 * are. An audio file stored can be played where it sits. */
bool epub_where(epub *e, const char *name, long long *at, long long *size, bool *stored);

/* A part's size once inflated, in bytes; -1 when it is missing. What a
 * chapter weighs, for a place in a book given as a share of it (#110). */
long long epub_size(epub *e, const char *name);

/* A part copied out to `out_path`, inflated as it goes, of any size. False,
 * and nothing left at `out_path`, when it is missing or damaged. */
bool epub_extract(epub *e, const char *name, const char *out_path);

/* The book: from META-INF/container.xml to its package file, and from that
 * its names, its cover and its chapters in reading order. */
typedef struct {
	char text[256];     /* the chapter's XHTML */
	char overlay[256];  /* its SMIL, "" when it has none */
	double seconds;     /* its overlay's media:duration, 0 when not given */
} epub_chapter;

typedef struct {
	char title[256], author[256];
	char cover[256];    /* the cover's picture, "" when none is named */
	double seconds;     /* the whole book's media:duration, 0 when not given */
	epub_chapter *chapters;
	int nchapters;
	/* Its audio files, every item in the manifest whose media-type is audio/
	 * something, in the manifest's order */
	char (*audio)[256];
	int naudio;
} epub_book;

bool epub_book_read(epub *e, epub_book *out);
void epub_book_free(epub_book *b);

/* A chapter's overlay: its pairs in the order they are read, a seq inside a
 * seq flattened. A pair with no audio is left out. `to` is -1 when the pair
 * runs to the end of its audio. The count, or -1 when the chapter has no
 * overlay or it cannot be read. free(*out). */
typedef struct {
	char text[256];     /* the XHTML the piece is in */
	char id[64];        /* the piece's id there, without the '#' */
	char audio[256];
	double from, to;    /* seconds */
} epub_pair;

int epub_overlay(epub *e, const epub_chapter *c, epub_pair **out);

/* A chapter's words, as plain UTF-8: paragraphs (p, h1 to h6, li, blockquote,
 * div and the like) one after another, each ending in '\n'; a <br> is a '\n'
 * inside its paragraph. Runs of white space are one space, and none starts or
 * ends a paragraph or a line. Entities and character references are undone.
 * <head>, <script> and <style> are left out.
 *
 * marks[i] is where pairs[i]'s piece is in `text`, as bytes [from, to), for
 * an id on any element - a span, a p, an h1 - and -1 for both when this
 * chapter has no such id.
 *
 * italics (#110) are the stretches the book sets in italics with its own
 * tags, <em>, <i> and <cite>, as bytes [from, to) in order: none crosses the
 * end of a line, a stretch left open there starting again on the next, and
 * none takes in the space before or after it. One inside another is italic
 * all the same. What a style sheet sets in italics is not read. */
typedef struct { int from, to; bool heading; } epub_para;
typedef struct { int from, to; } epub_mark;
typedef struct { int from, to; } epub_span;
typedef struct {
	char *text;
	epub_para *paras;
	int nparas;
	epub_mark *marks;   /* npairs of them */
	epub_span *italics;
	int nitalics;
} epub_text;

bool epub_text_read(epub *e, const epub_chapter *c, const epub_pair *pairs, int npairs,
                    epub_text *out);
void epub_text_free(epub_text *t);

#endif
