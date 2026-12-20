/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "readpage.h"

#include <stdlib.h>
#include <string.h>

static bool add(rp_pages *p, int *cap, rp_line l)
{
	if (p->nlines == *cap) {
		int n = *cap ? *cap * 2 : 64;
		rp_line *more = realloc(p->lines, (size_t)n * sizeof *more);

		if (!more) return false;
		p->lines = more;
		*cap = n;
	}
	p->lines[p->nlines++] = l;
	return true;
}

bool rp_layout(const epub_text *t, const rp_box *box, rp_measure measure, void *ctx,
               rp_pages *out)
{
	int cap = 0, y = 0, page = 0, i;
	bool first = true;

	memset(out, 0, sizeof *out);
	for (i = 0; i < t->nparas; i++) {
		const epub_para *pa = &t->paras[i];
		int h = pa->heading ? box->head_h : box->line_h;
		int at = pa->from;
		bool opens = true;        /* the paragraph's first line */

		while (at < pa->to) {
			int end = at, next = at, k = at;

			/* As many words as fit, and always one. A '\n' inside the
			 * paragraph ends the line where it stands. */
			for (;;) {
				int w = k;

				while (w < pa->to && t->text[w] != ' ' && t->text[w] != '\n') w++;
				if (end > at && measure(ctx, t->text + at, w - at, pa->heading) > box->width)
					break;
				end = w;
				next = w;
				if (w >= pa->to) break;
				next = w + 1;
				if (t->text[w] == '\n') break;
				k = w + 1;
			}
			if (end > at) {
				if (!first) y += opens ? out->lines[out->nlines - 1].heading ? box->head_h + box->gap
				                                                           : box->line_h + box->gap
				                       : h;
				if (y + h > box->height && y > 0) { page++; y = 0; }
				if (!add(out, &cap, (rp_line){ at, end, y, page, pa->heading })) {
					rp_free(out);
					return false;
				}
				first = false;
				opens = false;
			}
			at = next > at ? next : at + 1;
		}
	}
	out->npages = out->nlines ? page + 1 : 0;
	return true;
}

void rp_free(rp_pages *p)
{
	free(p->lines);
	memset(p, 0, sizeof *p);
}

int rp_line_of(const rp_pages *p, int byte)
{
	int lo = 0, hi = p->nlines - 1;

	if (p->nlines == 0) return -1;
	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;

		if (p->lines[mid].from <= byte) lo = mid;
		else                            hi = mid - 1;
	}
	return lo;
}

void rp_sentences(const epub_text *t, int n, bool *starts)
{
	int i;

	for (i = 0; i < n; i++) {
		const unsigned char *s = (const unsigned char *)t->text;
		int k = t->marks[i].from - 1;

		starts[i] = true;
		if (i == 0 || t->marks[i].from < 0) continue;
		for (;;) {
			/* a curly closing quote, double or single */
			if (k >= 2 && s[k - 2] == 0xE2 && s[k - 1] == 0x80 && (s[k] == 0x9D || s[k] == 0x99)) k -= 3;
			else if (k >= 0 && (s[k] == ' ' || s[k] == '"' || s[k] == '\'' || s[k] == ')' || s[k] == ']')) k--;
			else break;
		}
		if (k < 0 || s[k] == '.' || s[k] == '!' || s[k] == '?' || s[k] == '\n') continue;
		if (k >= 2 && s[k - 2] == 0xE2 && s[k - 1] == 0x80 && s[k] == 0xA6) continue;   /* an ellipsis */
		starts[i] = false;
	}
}

/* ---- autoread (#110) ---------------------------------------------------- */

static int words_in(const char *s, int from, int to)
{
	int n = 1, i;

	for (i = from; i < to; i++) if (s[i] == ' ') n++;
	return n;
}

void rp_line_times(const epub_text *t, const rp_pages *p, int wpm, double *at)
{
	double full = 0, clock = 0;
	int nfull = 0, i;

	if (wpm <= 0) wpm = 250;
	for (i = 0; i < p->nlines; i++) {
		const rp_line *l = &p->lines[i];

		if (!l->heading && t->text[l->to] == ' ') { full += words_in(t->text, l->from, l->to); nfull++; }
	}
	full = nfull ? full / nfull : 9;
	for (i = 0; i < p->nlines; i++) {
		double words = words_in(t->text, p->lines[i].from, p->lines[i].to);

		if (words < full / 2) words = full / 2;
		at[i] = clock;
		clock += words * 60.0 / wpm;
	}
	at[p->nlines] = clock;
}

static int line_h(const rp_pages *p, const rp_box *box, int i)
{
	return p->lines[i].heading ? box->head_h : box->line_h;
}

double rp_read_y(const rp_pages *p, const rp_box *box, const double *at, double clock, int *line)
{
	int lo = 0, hi, cur;
	double next, frac;

	if (line) *line = 0;
	if (p->nlines == 0) return 0;
	hi = p->nlines - 1;
	while (lo < hi) {
		int mid = (lo + hi + 1) / 2;

		if (at[mid] <= clock) lo = mid;
		else                  hi = mid - 1;
	}
	cur = lo;
	if (line) *line = cur;
	next = cur + 1 < p->nlines ? p->lines[cur + 1].y : p->lines[cur].y + line_h(p, box, cur);
	if (clock <= at[cur]) return p->lines[cur].y;
	if (clock >= at[cur + 1] || at[cur + 1] <= at[cur]) return next;
	frac = (clock - at[cur]) / (at[cur + 1] - at[cur]);
	return p->lines[cur].y + frac * (next - p->lines[cur].y);
}
