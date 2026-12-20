/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Lore's reading pages (#102), laid out with a ruler that makes every byte ten
 * pixels wide and a heading's twenty:
 *
 *     make check-readpage
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/readpage.h"

static int failed;
#define CHECK(c, ...) do { if (!(c)) { failed++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

static int ruler(void *ctx, const char *s, int n, bool heading)
{
	(void)ctx; (void)s;
	return n * (heading ? 20 : 10);
}

/* Paragraphs from strings, a leading '#' marking a heading */
static void text_of(epub_text *t, const char *const *paras, int n)
{
	size_t len = 0;
	int i;

	memset(t, 0, sizeof *t);
	for (i = 0; i < n; i++) len += strlen(paras[i]) + 1;
	t->text = calloc(len + 1, 1);
	t->paras = calloc((size_t)n, sizeof *t->paras);
	t->nparas = n;
	len = 0;
	for (i = 0; i < n; i++) {
		const char *s = paras[i];
		bool head = s[0] == '#';

		if (head) s++;
		t->paras[i] = (epub_para){ (int)len, (int)(len + strlen(s)), head };
		memcpy(t->text + len, s, strlen(s));
		len += strlen(s);
		t->text[len++] = '\n';
	}
}

static void drop(epub_text *t) { free(t->text); free(t->paras); }

#define LINE(i) (int)(p.lines[i].to - p.lines[i].from), t.text + p.lines[i].from
static bool is(const epub_text *t, const rp_line *l, const char *want)
{
	return (int)strlen(want) == l->to - l->from && !strncmp(t->text + l->from, want, strlen(want));
}

int main(void)
{
	const rp_box box = { .width = 100, .height = 100, .line_h = 30, .head_h = 50, .gap = 10 };
	epub_text t;
	rp_pages p;
	int i;

	/* Lines break at spaces, and the space is in neither line */
	{
		const char *const paras[] = { "one two three four five" };

		text_of(&t, paras, 1);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		CHECK(p.nlines == 3, "three lines, got %d", p.nlines);
		if (p.nlines == 3) {
			CHECK(is(&t, &p.lines[0], "one two"), "line 0 is '%.*s'", LINE(0));
			CHECK(is(&t, &p.lines[1], "three four"), "line 1 is '%.*s'", LINE(1));
			CHECK(is(&t, &p.lines[2], "five"), "line 2 is '%.*s'", LINE(2));
			CHECK(p.lines[0].y == 0 && p.lines[1].y == 30 && p.lines[2].y == 60, "a line every 30");
			CHECK(p.npages == 1, "one page, got %d", p.npages);
			/* the space between two lines belongs to the line before */
			CHECK(rp_line_of(&p, 0) == 0 && rp_line_of(&p, 6) == 0 && rp_line_of(&p, 7) == 0 &&
			      rp_line_of(&p, 8) == 1 && rp_line_of(&p, 22) == 2 && rp_line_of(&p, 999) == 2,
			      "the line a byte is in");
		}
		rp_free(&p); drop(&t);
	}
	/* A page never cuts a line: the fourth line of 30 does not fit in 100 */
	{
		const char *const paras[] = { "aaaa bbbb cccc dddd eeee ffff gggg hhhh iiii" };

		text_of(&t, paras, 1);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		CHECK(p.nlines == 5 && p.npages == 2, "five lines on two pages, got %d on %d", p.nlines, p.npages);
		if (p.nlines == 5) {
			CHECK(p.lines[2].page == 0 && p.lines[2].y == 60, "the third line ends page 0");
			CHECK(p.lines[3].page == 1 && p.lines[3].y == 0, "the fourth opens page 1 at its top");
			CHECK(p.lines[4].y == 30, "and the fifth follows it");
		}
		rp_free(&p); drop(&t);
	}
	/* A heading is taller and measured wider; a gap follows a paragraph */
	{
		const char *const paras[] = { "#Head", "body", "more" };

		text_of(&t, paras, 3);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		CHECK(p.nlines == 3, "three lines, got %d", p.nlines);
		if (p.nlines == 3) {
			CHECK(p.lines[0].heading && !p.lines[1].heading, "the heading is marked");
			CHECK(p.lines[1].y == 60, "body 50 + 10 under the heading, got %d", p.lines[1].y);
			CHECK(p.lines[2].page == 1 && p.lines[2].y == 0,
			      "30 + 10 more would end at 130: the next page, got page %d y %d", p.lines[2].page, p.lines[2].y);
		}
		rp_free(&p); drop(&t);
	}
	/* A heading too wide at its own width breaks; the same words as body fit */
	{
		const char *const paras[] = { "#ab cd ef", "ab cd ef" };

		text_of(&t, paras, 2);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		CHECK(p.nlines == 3, "a heading of two lines and a body of one, got %d", p.nlines);
		rp_free(&p); drop(&t);
	}
	/* A '\n' inside a paragraph ends its line; a word wider than the line
	 * has one to itself */
	{
		const char *const paras[] = { "ab\ncd", "x abcdefghijklmnop y" };

		text_of(&t, paras, 2);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		CHECK(p.nlines == 5, "five lines, got %d", p.nlines);
		if (p.nlines == 5) {
			CHECK(is(&t, &p.lines[0], "ab") && is(&t, &p.lines[1], "cd"), "the break is kept");
			CHECK(p.lines[1].y == 30, "with no gap inside the paragraph");
			CHECK(is(&t, &p.lines[2], "x") && is(&t, &p.lines[3], "abcdefghijklmnop") &&
			      is(&t, &p.lines[4], "y"), "the long word alone: '%.*s'", LINE(3));
		}
		rp_free(&p); drop(&t);
	}
	/* Every byte that is not a break is in exactly one line, in order */
	{
		const char *const paras[] = { "#A Title Of Some Length", "the quick brown fox jumps over the lazy dog",
		                              "", "pack my box with five dozen liquor jugs" };
		int at = 0;

		text_of(&t, paras, 4);
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout");
		for (i = 0; i < p.nlines; i++) {
			int k;

			for (k = at; k < p.lines[i].from; k++)
				CHECK(t.text[k] == ' ' || t.text[k] == '\n', "byte %d ('%c') is in no line", k, t.text[k]);
			CHECK(p.lines[i].to > p.lines[i].from, "line %d is empty", i);
			CHECK(i == 0 || p.lines[i].page >= p.lines[i - 1].page, "pages go forward");
			CHECK(p.lines[i].y + (p.lines[i].heading ? 50 : 30) <= 100, "line %d runs off its page", i);
			at = p.lines[i].to;
		}
		rp_free(&p); drop(&t);
	}
	/* No words, no pages */
	{
		memset(&t, 0, sizeof t);
		t.text = "";
		CHECK(rp_layout(&t, &box, ruler, NULL, &p), "layout of nothing");
		CHECK(p.nlines == 0 && p.npages == 0 && rp_line_of(&p, 0) == -1, "nothing");
		rp_free(&p);
	}

	/* Sentences: words grouped, a whole sentence its own, quotes passed over */
	{
		/*                0         1         2         3         4         5         6
		 *                0123456789012345678901234567890123456789012345678901234567890123 */
		const char *s = "Call me Ishmael. Some years ago. \xE2\x80\x9CNo!\xE2\x80\x9D he said. Mr. Smith\nNext one\xE2\x80\xA6 and on";
		/* Call, me, Ishmael., Some, years ago., "No!", he said., Mr., Smith, Next, and, one with no place */
		const epub_mark marks[] = { { 0, 4 }, { 5, 7 }, { 8, 16 }, { 17, 21 }, { 22, 32 }, { 33, 42 },
		                            { 43, 51 }, { 52, 55 }, { 56, 61 }, { 62, 66 }, { 74, 77 }, { -1, -1 } };
		const bool want[] = { true, false, false, true, false, true, true, true, true, true, true, true };
		bool got[12];

		memset(&t, 0, sizeof t);
		t.text = (char *)s;
		t.marks = (epub_mark *)marks;
		rp_sentences(&t, 12, got);
		for (i = 0; i < 12; i++)
			CHECK(got[i] == want[i], "piece %d %s a sentence", i, want[i] ? "should open" : "should not open");
	}

	/* Autoread (#110): each line's time, at 60 words a minute a second a
	 * word; three words fill a line of the ruler's ten bytes */
	{
		const rp_box tall = { .width = 100, .height = 1 << 28, .line_h = 30, .head_h = 50, .gap = 10 };
		const char *paras[] = { "#Head", "aa bb cc dd ee ff gg" };
		const double want[] = { 0, 1.5, 4.5, 7.5, 9 };
		double at[5];

		text_of(&t, paras, 2);
		CHECK(rp_layout(&t, &tall, ruler, NULL, &p) && p.nlines == 4, "four lines: %d", p.nlines);
		if (p.nlines == 4) {
			rp_line_times(&t, &p, 60, at);
			for (i = 0; i < 5; i++)
				CHECK(at[i] > want[i] - 1e-9 && at[i] < want[i] + 1e-9,
				      "line %d reached at %.2f s: %.2f (a heading and a short last line take half a full line's time)",
				      i, want[i], at[i]);
		}
		rp_free(&p);
		drop(&t);
	}

	/* Where the reading is, for the page to scroll by: through a chapter of a
	 * heading and three paragraphs, the gap between paragraphs included */
	{
		const rp_box tall = { .width = 100, .height = 1 << 28, .line_h = 30, .head_h = 50, .gap = 10 };
		const char *paras[] = { "#Head", "aa bb cc dd ee ff gg hh ii jj", "kk ll", "mm nn oo pp qq rr ss tt" };
		double at[64], clock, y, was = -1e9, fastest = 0, end;
		int k, line, back = 0, jump = 0, wrong = 0;

		text_of(&t, paras, 4);
		CHECK(rp_layout(&t, &tall, ruler, NULL, &p) && p.nlines > 4, "a few lines: %d", p.nlines);
		rp_line_times(&t, &p, 300, at);
		end = p.lines[p.nlines - 1].y + 30;
		for (k = 0; k < p.nlines; k++) {
			double next = k + 1 < p.nlines ? p.lines[k + 1].y : end;

			y = rp_read_y(&p, &tall, at, at[k], &line);
			CHECK(y > p.lines[k].y - 1e-9 && y < p.lines[k].y + 1e-9 && line == k,
			      "at line %d's time the reading is at its top: %.2f, line %d", k, y, line);
			if ((next - p.lines[k].y) / (at[k + 1] - at[k]) > fastest)
				fastest = (next - p.lines[k].y) / (at[k + 1] - at[k]);
		}
		y = rp_read_y(&p, &tall, at, at[p.nlines], &line);
		CHECK(y > end - 1e-9 && y < end + 1e-9 && line == p.nlines - 1,
		      "at the end it is the last line's foot: %.2f, line %d", y, line);
		y = rp_read_y(&p, &tall, at, -5, &line);
		CHECK(y == p.lines[0].y && line == 0, "before the start it is the first line's top");
		y = rp_read_y(&p, &tall, at, at[p.nlines] + 5, &line);
		CHECK(y > end - 1e-9 && y < end + 1e-9, "after the end it stays at the foot");
		for (clock = 0; clock <= at[p.nlines]; clock += 0.01) {
			y = rp_read_y(&p, &tall, at, clock, &line);
			if (y < was - 1e-9) back++;
			if (was > -1e8 && y - was > fastest * 0.01 + 1e-6) jump++;
			if (at[line] > clock + 1e-9 || (line + 1 < p.nlines && at[line + 1] <= clock - 1e-9)) wrong++;
			was = y;
		}
		CHECK(!back, "the reading never goes back: %d times", back);
		CHECK(!jump, "nor jumps: it moves no faster than its fastest line, %d times", jump);
		CHECK(!wrong, "the line being read is the one whose time it is: %d wrong", wrong);
		{
			rp_pages none = { 0 };

			CHECK(rp_read_y(&none, &tall, at, 3, &line) == 0 && line == 0, "an empty chapter is at its top");
		}
		rp_free(&p);
		drop(&t);
	}

	/* The screenfuls, and the sweep through a chapter of ten paragraphs of
	 * four lines on a screen 300 tall, its band two lines */
	{
		const rp_box tall = { .width = 100, .height = 1 << 28, .line_h = 30, .head_h = 50, .gap = 10 };
		const char *para = "aa bb cc dd ee ff gg hh ii jj kk ll";
		const char *paras[10];
		int tops[64], n, k, band = 60, height = 300, bad = 0, wrong = 0, back = 0;
		double at[64], clock, was = -1e9;

		for (i = 0; i < 10; i++) paras[i] = para;
		text_of(&t, paras, 10);
		CHECK(rp_layout(&t, &tall, ruler, NULL, &p) && p.nlines == 40, "forty lines: %d", p.nlines);
		n = rp_screens(&p, &tall, 0, height, tops);
		CHECK(n == 5 && tops[0] == 0 && tops[1] == 9 && tops[n] == 40,
		      "five screenfuls from the first line, the second from line 9: %d, %d, %d", n, tops[0], tops[1]);
		for (k = 0; k < n; k++) {
			int last = tops[k + 1] - 1, top = p.lines[tops[k]].y;

			CHECK(p.lines[last].y + 30 - top <= height, "screenful %d is whole", k);
			if (k + 1 < n)
				CHECK(p.lines[last + 1].y + 30 - top > height, "screenful %d takes all that fits", k);
		}
		n = rp_screens(&p, &tall, 5, height, tops);
		CHECK(tops[0] == 5 && tops[n] == 40, "from line 5 they start there: %d", tops[0]);

		n = rp_screens(&p, &tall, 0, height, tops);
		rp_line_times(&t, &p, 300, at);
		for (clock = 0; clock <= at[40]; clock += 0.01) {
			rp_sweep sw;
			double reader, sweep;

			rp_sweep_at(&p, &tall, at, tops, n, clock, band, &sw);
			reader = p.lines[sw.line].y - p.lines[tops[sw.screen]].y;   /* its top on screen */
			if (sw.sweep >= 0) {
				sweep = p.lines[tops[sw.sweep]].y + sw.y;                   /* along the column */
				if (sweep < was - 1e-9) back++;
				was = sweep;
			}
			if (at[sw.line] > clock + 1e-9 || at[sw.line + 1] <= clock - 1e-9) wrong++;
			/* the line being read is never under the line or the band: below
			 * it on its own screenful, or above the line on the one coming */
			if (sw.sweep == -1) { if (sw.screen != 0) bad++; }
			else if (sw.sweep == sw.screen) { if (sw.y + band > reader + 1e-9) bad++; }
			else if (sw.sweep == sw.screen - 1) { if (sw.y < reader + 30 - 1e-9) bad++; }
			else bad++;
		}
		CHECK(!wrong, "the line being read is the one whose time it is: %d wrong", wrong);
		CHECK(!bad, "the line being read is never under the sweep or its band: %d times", bad);
		CHECK(!back, "the sweep never goes back: %d times", back);
		{
			rp_sweep sw;

			rp_sweep_at(&p, &tall, at, tops, n, 0, band, &sw);
			CHECK(sw.sweep == -1 && sw.line == 0 && sw.screen == 0, "at the start the first screenful stands whole");
			rp_sweep_at(&p, &tall, at, tops, n, at[9], band, &sw);
			CHECK(sw.screen == 1 && sw.sweep == 0, "on the second screenful's first line the sweep is still on the first's span");
			rp_sweep_at(&p, &tall, at, tops, n, at[12], band, &sw);
			CHECK(sw.screen == 1 && sw.sweep == 1, "three lines in, it has come round to the top");
		}
		rp_free(&p);
		drop(&t);
	}

	if (failed) { printf("readpage: %d failed\n", failed); return 1; }
	printf("ok: reading pages break at spaces, never cut a line, and lose no words; sentences are found; autoread's sweep never covers the line being read\n");
	return 0;
}
