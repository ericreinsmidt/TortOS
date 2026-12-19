/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See epub.h. */
#define _FILE_OFFSET_BITS 64
#include "epub.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

/* ---- the zip ----------------------------------------------------------- */

typedef struct {
	char *name;
	uint32_t crc, csize, size, local;
	uint16_t method;
} entry;

struct epub {
	FILE *f;
	off_t fsize;
	entry *ents;
	int n;
};

static uint32_t le16(const unsigned char *b) { return (uint32_t)b[0] | (uint32_t)b[1] << 8; }
static uint32_t le32(const unsigned char *b)
{
	return (uint32_t)b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
}

static bool read_at(FILE *f, off_t at, void *b, size_t n)
{
	return !fseeko(f, at, SEEK_SET) && fread(b, 1, n, f) == n;
}

epub *epub_open(const char *path)
{
	unsigned char tail[22 + 65535], *cd = NULL, *p;
	struct stat st;
	epub *e = calloc(1, sizeof *e);
	size_t want;
	off_t end = -1;
	uint32_t count, cd_size, cd_at;
	int i, k;

	if (!e || !(e->f = fopen(path, "rb")) || fstat(fileno(e->f), &st) || st.st_size < 22) goto fail;
	e->fsize = st.st_size;
	/* The end record is the last thing in the file but a comment of up to
	 * 64 KB, so it is looked for from the end back */
	want = e->fsize < (off_t)sizeof tail ? (size_t)e->fsize : sizeof tail;
	if (!read_at(e->f, e->fsize - (off_t)want, tail, want)) goto fail;
	for (k = (int)want - 22; k >= 0; k--)
		if (le32(tail + k) == 0x06054b50 && k + 22 + le16(tail + k + 20) <= want) {
			end = e->fsize - (off_t)want + k;
			break;
		}
	if (end < 0) goto fail;
	p = tail + k;
	count = le16(p + 10);
	cd_size = le32(p + 12);
	cd_at = le32(p + 16);
	/* zip64 says so with all ones; one disk only */
	if (count == 0xFFFF || cd_size == 0xFFFFFFFFu || cd_at == 0xFFFFFFFFu || le16(p + 4) || le16(p + 6)) goto fail;
	if ((off_t)cd_at + cd_size > end || cd_size > (16u << 20)) goto fail;
	if (!(cd = malloc(cd_size ? cd_size : 1)) || !read_at(e->f, cd_at, cd, cd_size)) goto fail;
	if (!(e->ents = calloc(count ? count : 1, sizeof *e->ents))) goto fail;
	for (p = cd, i = 0; i < (int)count; i++) {
		entry *x = &e->ents[i];
		uint32_t nl, xl, cl;

		if (p + 46 > cd + cd_size || le32(p) != 0x02014b50) goto fail;
		nl = le16(p + 28); xl = le16(p + 30); cl = le16(p + 32);
		if (p + 46 + nl + xl + cl > cd + cd_size) goto fail;
		x->method = (uint16_t)le16(p + 10);
		x->crc = le32(p + 16);
		x->csize = le32(p + 20);
		x->size = le32(p + 24);
		x->local = le32(p + 42);
		if (x->csize == 0xFFFFFFFFu || x->size == 0xFFFFFFFFu || x->local == 0xFFFFFFFFu) goto fail;
		if (!(x->name = malloc(nl + 1))) goto fail;
		memcpy(x->name, p + 46, nl);
		x->name[nl] = '\0';
		e->n++;
		p += 46 + nl + xl + cl;
	}
	free(cd);
	return e;
fail:
	free(cd);
	epub_close(e);
	return NULL;
}

void epub_close(epub *e)
{
	int i;

	if (!e) return;
	for (i = 0; i < e->n; i++) free(e->ents[i].name);
	free(e->ents);
	if (e->f) fclose(e->f);
	free(e);
}

static const entry *find(epub *e, const char *name)
{
	int i;

	for (i = 0; i < e->n; i++)
		if (!strcmp(e->ents[i].name, name)) return &e->ents[i];
	return NULL;
}

/* Where an entry's bytes start: past its local header, whose name and extra
 * field lengths can differ from the directory's. False when they would run
 * past the end of the file, or it is compressed some way other than deflate. */
static bool data_of(epub *e, const entry *x, off_t *at)
{
	unsigned char h[30];

	if (!x || (x->method != 0 && x->method != 8) || (x->method == 0 && x->csize != x->size)) return false;
	if (!read_at(e->f, x->local, h, 30) || le32(h) != 0x04034b50) return false;
	*at = (off_t)x->local + 30 + le16(h + 26) + le16(h + 28);
	return *at + (off_t)x->csize <= e->fsize;
}

char *epub_read(epub *e, const char *name, size_t *len)
{
	const entry *x = find(e, name);
	unsigned char *packed = NULL;
	char *out = NULL;
	off_t at;

	if (len) *len = 0;
	if (!x || x->size > EPUB_PART_MAX || x->csize > EPUB_PART_MAX + (EPUB_PART_MAX >> 4) ||
	    !data_of(e, x, &at))
		return NULL;
	if (!(out = malloc((size_t)x->size + 1))) return NULL;
	if (x->method == 0) {
		if (!read_at(e->f, at, out, x->size)) goto fail;
	} else {
		z_stream s;
		int r;

		if (!(packed = malloc(x->csize ? x->csize : 1)) || !read_at(e->f, at, packed, x->csize)) goto fail;
		memset(&s, 0, sizeof s);
		if (inflateInit2(&s, -MAX_WBITS) != Z_OK) goto fail;
		s.next_in = packed; s.avail_in = x->csize;
		s.next_out = (unsigned char *)out; s.avail_out = x->size;
		r = inflate(&s, Z_FINISH);
		inflateEnd(&s);
		if (r != Z_STREAM_END || s.total_out != x->size) goto fail;
		free(packed);
		packed = NULL;
	}
	if (crc32(0, (unsigned char *)out, x->size) != x->crc) goto fail;
	out[x->size] = '\0';
	if (len) *len = x->size;
	return out;
fail:
	free(packed);
	free(out);
	return NULL;
}

bool epub_where(epub *e, const char *name, long long *at, long long *size, bool *stored)
{
	const entry *x = find(e, name);
	off_t a;

	if (!data_of(e, x, &a)) return false;
	*at = a;
	*size = x->csize;
	*stored = x->method == 0;
	return true;
}

long long epub_size(epub *e, const char *name)
{
	const entry *x = find(e, name);

	return x ? (long long)x->size : -1;
}

bool epub_extract(epub *e, const char *name, const char *out_path)
{
	const entry *x = find(e, name);
	unsigned char in[65536], out[65536];
	uint32_t left, crc = 0, total = 0;
	z_stream s;
	FILE *o;
	off_t at;
	bool ok = false, z = false;
	int r = Z_OK;

	if (!data_of(e, x, &at) || fseeko(e->f, at, SEEK_SET) || !(o = fopen(out_path, "wb"))) return false;
	memset(&s, 0, sizeof s);
	if (x->method == 8) {
		if (inflateInit2(&s, -MAX_WBITS) != Z_OK) goto done;
		z = true;
	}
	for (left = x->csize; left > 0 || (z && r != Z_STREAM_END);) {
		size_t k = left < sizeof in ? left : sizeof in;

		if (k && fread(in, 1, k, e->f) != k) goto done;
		left -= (uint32_t)k;
		if (!z) {
			if (fwrite(in, 1, k, o) != k) goto done;
			crc = (uint32_t)crc32(crc, in, (uInt)k);
			total += (uint32_t)k;
			continue;
		}
		s.next_in = in; s.avail_in = (uInt)k;
		do {
			size_t got;

			s.next_out = out; s.avail_out = sizeof out;
			r = inflate(&s, Z_NO_FLUSH);
			if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) goto done;
			got = sizeof out - s.avail_out;
			if (fwrite(out, 1, got, o) != got) goto done;
			crc = (uint32_t)crc32(crc, out, (uInt)got);
			total += (uint32_t)got;
		} while (s.avail_out == 0 && r != Z_STREAM_END);
		if (!k && r != Z_STREAM_END) goto done;   /* out of input, not finished */
	}
	ok = total == x->size && crc == x->crc;
done:
	if (z) inflateEnd(&s);
	if (fclose(o) != 0) ok = false;
	if (!ok) unlink(out_path);
	return ok;
}

/* ---- XML, as much of it as a book uses ---------------------------------- */

typedef enum { X_END, X_OPEN, X_CLOSE, X_TEXT } xkind;
typedef struct {
	xkind kind;
	const char *name, *attrs, *text;
	int nlen, alen, tlen;
	bool empty, cdata;
} xtok;

/* The next tag or run of text. Declarations, comments, processing
 * instructions and a DOCTYPE (with its internal subset) are passed over. */
static bool xml_next(const char **pp, xtok *t)
{
	const char *p = *pp, *q;

	memset(t, 0, sizeof *t);
	for (;;) {
		if (!*p) { t->kind = X_END; *pp = p; return false; }
		if (*p != '<') {
			q = strchr(p, '<');
			if (!q) q = p + strlen(p);
			t->kind = X_TEXT; t->text = p; t->tlen = (int)(q - p);
			*pp = q;
			return true;
		}
		if (!strncmp(p, "<!--", 4)) {
			q = strstr(p + 4, "-->");
			p = q ? q + 3 : p + strlen(p);
			continue;
		}
		if (!strncmp(p, "<![CDATA[", 9)) {
			q = strstr(p + 9, "]]>");
			t->kind = X_TEXT; t->cdata = true; t->text = p + 9;
			t->tlen = q ? (int)(q - p - 9) : (int)strlen(p + 9);
			*pp = q ? q + 3 : p + strlen(p);
			return true;
		}
		if (p[1] == '?') {
			q = strstr(p + 2, "?>");
			p = q ? q + 2 : p + strlen(p);
			continue;
		}
		if (p[1] == '!') {
			int depth = 0;

			for (q = p + 2; *q && (*q != '>' || depth); q++) {
				if (*q == '[') depth++;
				else if (*q == ']' && depth) depth--;
			}
			p = *q ? q + 1 : q;
			continue;
		}
		break;
	}
	p++;
	if (*p == '/') { t->kind = X_CLOSE; p++; }
	else t->kind = X_OPEN;
	t->name = p;
	while (*p && *p != '>' && *p != '/' && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
	t->nlen = (int)(p - t->name);
	t->attrs = p;
	/* to the '>', minding quotes, which may hold one */
	for (; *p && *p != '>'; p++)
		if (*p == '"' || *p == '\'') {
			q = strchr(p + 1, *p);
			if (!q) { p += strlen(p); break; }
			p = q;
		}
	t->alen = (int)(p - t->attrs);
	if (t->alen && t->attrs[t->alen - 1] == '/') { t->empty = true; t->alen--; }
	*pp = *p ? p + 1 : p;
	return true;
}

/* Is the tag `name`, prefix or not: dc:title is title */
static bool is(const xtok *t, const char *name)
{
	const char *n = t->name;
	int k = t->nlen;
	const char *c = memchr(n, ':', (size_t)k);

	if (c) { k -= (int)(c + 1 - n); n = c + 1; }
	return k == (int)strlen(name) && !memcmp(n, name, (size_t)k);
}

/* One code point as UTF-8 */
static int utf8(unsigned long c, char *o)
{
	if (c < 0x80) { o[0] = (char)c; return 1; }
	if (c < 0x800) { o[0] = (char)(0xC0 | c >> 6); o[1] = (char)(0x80 | (c & 63)); return 2; }
	if (c < 0x10000) {
		o[0] = (char)(0xE0 | c >> 12); o[1] = (char)(0x80 | ((c >> 6) & 63)); o[2] = (char)(0x80 | (c & 63));
		return 3;
	}
	if (c > 0x10FFFF) { o[0] = '?'; return 1; }
	o[0] = (char)(0xF0 | c >> 18); o[1] = (char)(0x80 | ((c >> 12) & 63));
	o[2] = (char)(0x80 | ((c >> 6) & 63)); o[3] = (char)(0x80 | (c & 63));
	return 4;
}

/* An entity or character reference at `p` (its '&'): what it stands for in
 * `o`, and how long it was. 0 when it is none this knows, and the '&' stays. */
static int entity(const char *p, const char *end, char *o, int *olen)
{
	static const struct { const char *name; unsigned long c; } named[] = {
		{ "amp", '&' }, { "lt", '<' }, { "gt", '>' }, { "quot", '"' }, { "apos", '\'' },
		{ "nbsp", 0xA0 }, { "mdash", 0x2014 }, { "ndash", 0x2013 }, { "hellip", 0x2026 },
		{ "lsquo", 0x2018 }, { "rsquo", 0x2019 }, { "ldquo", 0x201C }, { "rdquo", 0x201D },
		{ "shy", 0xAD }, { "copy", 0xA9 }, { "eacute", 0xE9 },
	};
	const char *semi = memchr(p, ';', (size_t)(end - p) < 12 ? (size_t)(end - p) : 12);
	size_t i;

	if (!semi) return 0;
	if (p[1] == '#') {
		char *stop;
		unsigned long c = (p[2] == 'x' || p[2] == 'X') ? strtoul(p + 3, &stop, 16) : strtoul(p + 2, &stop, 10);

		if (stop != semi || !c) return 0;
		*olen = utf8(c, o);
		return (int)(semi + 1 - p);
	}
	for (i = 0; i < sizeof named / sizeof named[0]; i++)
		if ((size_t)(semi - p - 1) == strlen(named[i].name) && !memcmp(p + 1, named[i].name, (size_t)(semi - p - 1))) {
			*olen = utf8(named[i].c, o);
			return (int)(semi + 1 - p);
		}
	return 0;
}

/* `s`, `n` bytes of it, with its references undone, into out */
static void undo_refs(const char *s, int n, char *out, size_t cap)
{
	const char *end = s + n;
	size_t k = 0;

	while (s < end && k + 5 < cap) {
		char o[4];
		int ol, used = *s == '&' ? entity(s, end, o, &ol) : 0;

		if (used) { memcpy(out + k, o, (size_t)ol); k += (size_t)ol; s += used; }
		else out[k++] = *s++;
	}
	out[k] = '\0';
}

/* An attribute's value, its references undone. False when it has none. */
static bool attr(const xtok *t, const char *name, char *out, size_t cap)
{
	const char *p = t->attrs, *end = t->attrs + t->alen;
	size_t n = strlen(name);

	out[0] = '\0';
	while (p < end) {
		const char *a, *v, *q;

		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
		a = p;
		while (p < end && *p != '=' && *p != ' ' && *p != '\t' && *p != '\n' && *p != '\r') p++;
		v = p;
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
		if (p >= end || *p != '=') continue;
		p++;
		while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++;
		if (p >= end || (*p != '"' && *p != '\'')) return false;
		q = memchr(p + 1, *p, (size_t)(end - p - 1));
		if (!q) return false;
		if ((size_t)(v - a) == n && !memcmp(a, name, n)) {
			undo_refs(p + 1, (int)(q - p - 1), out, cap);
			return true;
		}
		p = q + 1;
	}
	return false;
}

/* The text up to the tag's close, references undone and its ends trimmed:
 * for a title or a meta, which hold nothing but text */
static void text_of(const char **pp, char *out, size_t cap)
{
	char raw[1024];
	size_t k = 0, a, b;
	xtok t;

	while (xml_next(pp, &t) && t.kind == X_TEXT) {
		size_t n = (size_t)t.tlen < sizeof raw - 1 - k ? (size_t)t.tlen : sizeof raw - 1 - k;

		memcpy(raw + k, t.text, n);
		k += n;
	}
	raw[k] = '\0';
	undo_refs(raw, (int)k, out, cap);
	for (a = 0; out[a] == ' ' || out[a] == '\n' || out[a] == '\t' || out[a] == '\r'; a++) { }
	b = strlen(out);
	while (b > a && (out[b - 1] == ' ' || out[b - 1] == '\n' || out[b - 1] == '\t' || out[b - 1] == '\r')) b--;
	memmove(out, out + a, b - a);
	out[b - a] = '\0';
}

/* ---- paths and times ---------------------------------------------------- */

/* `href` from the folder `base` is in, as a name in the zip: %XX undone, the
 * fragment left off (in `frag`, when asked for), . and .. walked. */
static void resolve(const char *base, const char *href, char *out, size_t cap, char *frag, size_t fcap)
{
	char joined[600], *seg[64], *s, *save;
	const char *hash = strchr(href, '#'), *slash = strrchr(base, '/');
	size_t k = 0, i, n = 0, blen = slash ? (size_t)(slash - base + 1) : 0;

	if (frag) snprintf(frag, fcap, "%s", hash ? hash + 1 : "");
	if (href[0] == '/') { blen = 0; href++; }
	if (blen >= sizeof joined) blen = 0;
	memcpy(joined, base, blen);
	k = blen;
	for (; *href && *href != '#' && k + 1 < sizeof joined; href++) {
		unsigned v;

		if (*href == '%' && sscanf(href + 1, "%2x", &v) == 1 && v) { joined[k++] = (char)v; href += 2; }
		else joined[k++] = *href;
	}
	joined[k] = '\0';
	for (s = strtok_r(joined, "/", &save); s && n < 64; s = strtok_r(NULL, "/", &save)) {
		if (!strcmp(s, ".")) continue;
		if (!strcmp(s, "..")) { if (n) n--; continue; }
		seg[n++] = s;
	}
	out[0] = '\0';
	for (k = 0, i = 0; i < n; i++) {
		int w = snprintf(out + k, cap - k, "%s%s", i ? "/" : "", seg[i]);

		if (w < 0 || (size_t)w >= cap - k) break;
		k += (size_t)w;
	}
}

/* A SMIL clock value in seconds: H:MM:SS.f, MM:SS.f, or a number with h, min,
 * s or ms after it (none is seconds). -1 when it is none of those. */
static double clock_of(const char *s)
{
	double part[3], v;
	int n = 0;
	char *end;

	while (*s == ' ') s++;
	if (strchr(s, ':')) {
		while (n < 3) {
			part[n++] = strtod(s, &end);
			if (end == s) return -1;
			s = end;
			if (*s != ':') break;
			s++;
		}
		return n == 3 ? part[0] * 3600 + part[1] * 60 + part[2] : n == 2 ? part[0] * 60 + part[1] : -1;
	}
	v = strtod(s, &end);
	if (end == s) return -1;
	if (!strncmp(end, "ms", 2)) return v / 1000;
	if (!strncmp(end, "min", 3)) return v * 60;
	if (*end == 'h') return v * 3600;
	return v;
}

/* ---- the book ------------------------------------------------------------ */

typedef struct { char id[64], href[256], overlay[64]; bool cover; } item;
typedef struct { char id[64]; double seconds; } duration;

bool epub_book_read(epub *e, epub_book *out)
{
	char *cont = NULL, *pkg = NULL, opf[256] = "", cover_id[64] = "", v[256];
	item *items = NULL;
	duration *durs = NULL;
	int nitems = 0, ndurs = 0, i;
	bool in_meta = false, got_title = false, got_author = false;
	const char *p;
	xtok t;

	memset(out, 0, sizeof *out);
	if (!(cont = epub_read(e, "META-INF/container.xml", NULL))) return false;
	for (p = cont; xml_next(&p, &t);)
		if (t.kind == X_OPEN && is(&t, "rootfile") && attr(&t, "full-path", v, sizeof v)) {
			resolve("", v, opf, sizeof opf, NULL, 0);
			break;
		}
	free(cont);
	if (!opf[0] || !(pkg = epub_read(e, opf, NULL))) return false;

	for (p = pkg; xml_next(&p, &t);) {
		if (t.kind == X_CLOSE && is(&t, "metadata")) in_meta = false;
		if (t.kind != X_OPEN) continue;
		if (is(&t, "metadata")) { in_meta = !t.empty; continue; }
		if (in_meta && is(&t, "title") && !got_title && !t.empty) {
			text_of(&p, out->title, sizeof out->title);
			got_title = true;
		} else if (in_meta && is(&t, "creator") && !got_author && !t.empty) {
			text_of(&p, out->author, sizeof out->author);
			got_author = true;
		} else if (is(&t, "meta")) {
			if (attr(&t, "name", v, sizeof v) && !strcmp(v, "cover") && attr(&t, "content", v, sizeof v))
				snprintf(cover_id, sizeof cover_id, "%s", v);
			else if (attr(&t, "property", v, sizeof v) && !strcmp(v, "media:duration") && !t.empty) {
				char ref[64], val[64];
				bool refined = attr(&t, "refines", ref, sizeof ref);

				text_of(&p, val, sizeof val);
				if (!refined) out->seconds = clock_of(val) > 0 ? clock_of(val) : 0;
				else if (ref[0] == '#') {
					duration *d = realloc(durs, (size_t)(ndurs + 1) * sizeof *durs);

					if (!d) goto fail;
					durs = d;
					snprintf(durs[ndurs].id, sizeof durs[ndurs].id, "%s", ref + 1);
					durs[ndurs++].seconds = clock_of(val) > 0 ? clock_of(val) : 0;
				}
			}
		} else if (is(&t, "item")) {
			item *it = realloc(items, (size_t)(nitems + 1) * sizeof *items);

			if (!it) goto fail;
			items = it;
			it = &items[nitems++];
			memset(it, 0, sizeof *it);
			attr(&t, "id", it->id, sizeof it->id);
			if (attr(&t, "href", v, sizeof v)) resolve(opf, v, it->href, sizeof it->href, NULL, 0);
			attr(&t, "media-overlay", it->overlay, sizeof it->overlay);
			if (it->href[0] && attr(&t, "media-type", v, sizeof v) && !strncmp(v, "audio/", 6)) {
				char (*a)[256] = realloc(out->audio, (size_t)(out->naudio + 1) * sizeof *a);

				if (!a) goto fail;
				out->audio = a;
				snprintf(out->audio[out->naudio++], sizeof *a, "%s", it->href);
			}
			/* properties is a list of words; cover-image is one of them */
			if (attr(&t, "properties", v, sizeof v)) {
				char *w, *save;

				for (w = strtok_r(v, " \t\n", &save); w; w = strtok_r(NULL, " \t\n", &save))
					if (!strcmp(w, "cover-image")) it->cover = true;
			}
		} else if (is(&t, "itemref") && attr(&t, "idref", v, sizeof v)) {
			for (i = 0; i < nitems; i++)
				if (!strcmp(items[i].id, v)) break;
			if (i < nitems) {
				epub_chapter *c = realloc(out->chapters, (size_t)(out->nchapters + 1) * sizeof *c);
				int k;

				if (!c) goto fail;
				out->chapters = c;
				c = &out->chapters[out->nchapters++];
				memset(c, 0, sizeof *c);
				snprintf(c->text, sizeof c->text, "%s", items[i].href);
				for (k = 0; items[i].overlay[0] && k < nitems; k++)
					if (!strcmp(items[k].id, items[i].overlay))
						snprintf(c->overlay, sizeof c->overlay, "%s", items[k].href);
				for (k = 0; k < ndurs; k++)
					if (!strcmp(durs[k].id, items[i].overlay)) c->seconds = durs[k].seconds;
			}
		}
	}
	for (i = 0; i < nitems; i++)
		if (items[i].cover || (cover_id[0] && !strcmp(items[i].id, cover_id))) {
			snprintf(out->cover, sizeof out->cover, "%s", items[i].href);
			if (items[i].cover) break;
		}
	free(items);
	free(durs);
	free(pkg);
	return true;
fail:
	free(items);
	free(durs);
	free(pkg);
	epub_book_free(out);
	return false;
}

void epub_book_free(epub_book *b)
{
	free(b->chapters);
	free(b->audio);
	memset(b, 0, sizeof *b);
}

int epub_overlay(epub *e, const epub_chapter *c, epub_pair **out)
{
	char *smil, v[300];
	const char *p;
	epub_pair cur, *pairs = NULL;
	bool in_par = false, has_audio = false;
	int n = 0;
	xtok t;

	*out = NULL;
	if (!c->overlay[0] || !(smil = epub_read(e, c->overlay, NULL))) return -1;
	for (p = smil; xml_next(&p, &t);) {
		if (t.kind == X_OPEN && is(&t, "par")) {
			memset(&cur, 0, sizeof cur);
			in_par = !t.empty;
			has_audio = false;
		} else if (t.kind == X_OPEN && in_par && is(&t, "text") && attr(&t, "src", v, sizeof v)) {
			resolve(c->overlay, v, cur.text, sizeof cur.text, cur.id, sizeof cur.id);
		} else if (t.kind == X_OPEN && in_par && is(&t, "audio") && attr(&t, "src", v, sizeof v)) {
			resolve(c->overlay, v, cur.audio, sizeof cur.audio, NULL, 0);
			cur.from = attr(&t, "clipBegin", v, sizeof v) && clock_of(v) >= 0 ? clock_of(v) : 0;
			cur.to = attr(&t, "clipEnd", v, sizeof v) && clock_of(v) >= 0 ? clock_of(v) : -1;
			has_audio = true;
		} else if (t.kind == X_CLOSE && is(&t, "par") && in_par) {
			in_par = false;
			if (has_audio) {
				epub_pair *g = realloc(pairs, (size_t)(n + 1) * sizeof *pairs);

				if (!g) { free(pairs); free(smil); return -1; }
				pairs = g;
				pairs[n++] = cur;
			}
		}
	}
	free(smil);
	*out = pairs;
	return n;
}

/* ---- a chapter's words ----------------------------------------------------- */

typedef struct {
	char *s;
	size_t n, cap;
	bool space;      /* a space is owed before the next character */
	bool fresh;      /* nothing yet on this line: no space is owed */
} growing;

static bool grow(growing *g, size_t more)
{
	if (g->n + more + 1 > g->cap) {
		size_t cap = (g->n + more + 1) * 2;
		char *s = realloc(g->s, cap);

		if (!s) return false;
		g->s = s;
		g->cap = cap;
	}
	return true;
}

/* Elements that are paragraphs, or hold them: each one's start and end is the
 * end of whatever paragraph came before */
static bool is_block(const xtok *t)
{
	static const char *const blocks[] = {
		"p", "div", "h1", "h2", "h3", "h4", "h5", "h6", "li", "blockquote", "pre", "dt", "dd",
		"figcaption", "figure", "section", "article", "aside", "header", "footer", "nav", "body",
		"ul", "ol", "dl", "table", "tr", "td", "th", "hr", "caption",
	};
	size_t i;

	for (i = 0; i < sizeof blocks / sizeof blocks[0]; i++)
		if (is(t, blocks[i])) return true;
	return false;
}

/* What a book sets in italics by its own tags (#110); a style sheet's
 * italics are not read */
static bool is_italic(const xtok *t)
{
	return is(t, "em") || is(t, "i") || is(t, "cite");
}

static bool is_heading(const xtok *t)
{
	return is(t, "h1") || is(t, "h2") || is(t, "h3") || is(t, "h4") || is(t, "h5") || is(t, "h6");
}

/* A heading in parts, such as a chapter's number and then its name: one
 * heading paragraph, its parts joined (#110) */
static bool is_group(const xtok *t)
{
	return is(t, "hgroup");
}

typedef struct {
	growing g;
	epub_para *paras;
	int nparas, para_from;
	bool heading;
	int group;         /* the <hgroup> open around what comes next */
	bool join;         /* a heading group's next part owes its joining first */
	epub_mark *marks;
	bool *waiting;     /* a mark whose first character has not come yet */
	int *wait;         /* which ones those are, and maybe some that no longer wait */
	int nwait, wait_room;
	int italic;        /* the <em>, <i> and <cite> open around what comes next */
	bool in_italic;    /* an italic stretch started and not yet ended */
	int italic_from;
	epub_span *italics;
	int nitalics;
} words;

/* A chapter's pairs by id, so an element finds its own without reading them
 * all: a chapter marked word by word has thousands */
typedef struct { const char *id; int pair; } by_id;

static int by_id_cmp(const void *a, const void *b)
{
	const by_id *x = a, *y = b;
	int c = strcmp(x->id, y->id);

	return c ? c : x->pair - y->pair;
}

/* The first of the pairs with this id, in pair order, and how many */
static int by_id_find(const by_id *ids, int n, const char *id, int *count)
{
	int lo = 0, hi = n, k;

	while (lo < hi) {
		int mid = lo + (hi - lo) / 2;

		if (strcmp(ids[mid].id, id) < 0) lo = mid + 1;
		else                             hi = mid;
	}
	for (k = lo; k < n && !strcmp(ids[k].id, id); k++) {}
	*count = k - lo;
	return lo;
}

static bool wait_for(words *w, int pair)
{
	if (w->waiting[pair]) return true;
	if (w->nwait == w->wait_room) {
		int room = w->wait_room ? w->wait_room * 2 : 16;
		int *more = realloc(w->wait, (size_t)room * sizeof *more);

		if (!more) return false;
		w->wait = more;
		w->wait_room = room;
	}
	w->wait[w->nwait++] = pair;
	w->waiting[pair] = true;
	return true;
}

/* The italic stretch going on, ended here: at the close of its last tag, or
 * at the end of a line, so that none runs across one; it starts again on the
 * next line's first character if its tag is still open */
static bool italic_end(words *w)
{
	epub_span *more;

	if (!w->in_italic) return true;
	w->in_italic = false;
	if ((int)w->g.n <= w->italic_from) return true;
	if (!(more = realloc(w->italics, (size_t)(w->nitalics + 1) * sizeof *more))) return false;
	w->italics = more;
	w->italics[w->nitalics++] = (epub_span){ w->italic_from, (int)w->g.n };
	return true;
}

/* One character, or the bytes of one: the owed space first, or the owed
 * joining of a heading group's parts, ": " or after a part's own stop a
 * space, then any marks waiting for their start begin here, and an italic
 * stretch if one is due, after the space, which is not set in italics */
static bool put_char(words *w, const char *b, size_t n)
{
	int i;

	if (!grow(&w->g, n + 2)) return false;
	if (w->join && !w->g.fresh) {
		char last = w->g.s[w->g.n - 1];

		if (!strchr(".:;!?", last)) w->g.s[w->g.n++] = ':';
		w->g.s[w->g.n++] = ' ';
	} else if (w->g.space && !w->g.fresh) {
		w->g.s[w->g.n++] = ' ';
	}
	w->join = false;
	w->g.space = false;
	w->g.fresh = false;
	if (w->italic > 0 && !w->in_italic) {
		w->in_italic = true;
		w->italic_from = (int)w->g.n;
	}
	for (i = 0; i < w->nwait; i++) {
		int m = w->wait[i];

		if (w->waiting[m]) { w->marks[m].from = (int)w->g.n; w->waiting[m] = false; }
	}
	w->nwait = 0;
	memcpy(w->g.s + w->g.n, b, n);
	w->g.n += n;
	return true;
}

static bool end_para(words *w)
{
	if (!italic_end(w)) return false;
	if (w->g.n > (size_t)w->para_from) {
		epub_para *p = realloc(w->paras, (size_t)(w->nparas + 1) * sizeof *p);

		if (!p || !grow(&w->g, 1)) return false;
		w->paras = p;
		w->paras[w->nparas++] = (epub_para){ w->para_from, (int)w->g.n, w->heading };
		w->g.s[w->g.n++] = '\n';
	}
	w->para_from = (int)w->g.n;
	w->g.space = false;
	w->g.fresh = true;
	w->join = false;
	return true;
}

static bool put_text(words *w, const char *s, int n, bool raw)
{
	const char *end = s + n;

	while (s < end) {
		char o[4];
		int ol, used;

		if (*s == ' ' || *s == '\t' || *s == '\n' || *s == '\r') { w->g.space = true; s++; continue; }
		used = !raw && *s == '&' ? entity(s, end, o, &ol) : 0;
		if (used) {
			if (!put_char(w, o, (size_t)ol)) return false;
			s += used;
		} else {
			/* a whole UTF-8 sequence at once, so a mark never starts inside one */
			size_t k = 1;

			while (s + k < end && ((unsigned char)s[k] & 0xC0) == 0x80) k++;
			if (!put_char(w, s, k)) return false;
			s += k;
		}
	}
	return true;
}

bool epub_text_read(epub *e, const epub_chapter *c, const epub_pair *pairs, int npairs, epub_text *out)
{
	/* the open elements, each with the first of the marks its id starts */
	struct { const char *name; int nlen; int mark; bool italic; } stack[256];
	char *html, id[64];
	const char *p;
	words w;
	by_id *ids = NULL;
	int depth = 0, skip = 0, headings = 0, nids = 0, i;
	xtok t;

	memset(out, 0, sizeof *out);
	memset(&w, 0, sizeof w);
	if (!(html = epub_read(e, c->text, NULL))) return false;
	w.marks = malloc((size_t)(npairs ? npairs : 1) * sizeof *w.marks);
	w.waiting = calloc((size_t)(npairs ? npairs : 1), sizeof *w.waiting);
	ids = malloc((size_t)(npairs ? npairs : 1) * sizeof *ids);
	if (!w.marks || !w.waiting || !ids || !grow(&w.g, 256)) goto fail;
	for (i = 0; i < npairs; i++) {
		w.marks[i] = (epub_mark){ -1, -1 };
		if (!strcmp(pairs[i].text, c->text)) ids[nids++] = (by_id){ pairs[i].id, i };
	}
	qsort(ids, (size_t)nids, sizeof *ids, by_id_cmp);
	w.g.fresh = true;

	for (p = html; xml_next(&p, &t);) {
		if (t.kind == X_TEXT) {
			if (!skip && !put_text(&w, t.text, t.tlen, t.cdata)) goto fail;
			continue;
		}
		if (is(&t, "head") || is(&t, "script") || is(&t, "style")) {
			if (t.kind == X_OPEN && !t.empty) skip++;
			else if (t.kind == X_CLOSE && skip) skip--;
			continue;
		}
		if (skip) continue;
		if (t.kind == X_OPEN && is(&t, "br")) {
			if (!italic_end(&w) || !grow(&w.g, 1)) goto fail;
			if (!w.g.fresh) w.g.s[w.g.n++] = '\n';
			w.g.space = false;
			w.g.fresh = true;
			continue;
		}
		if (t.kind == X_OPEN) {
			int first = -1;

			if (is_group(&t) && !t.empty) {
				if (!w.group && !end_para(&w)) goto fail;
				w.group++;
				w.heading = true;
			} else if (is_block(&t)) {
				if (is_heading(&t) && !t.empty) headings++;
				if (w.group) w.join = true;      /* the parts of a group are one heading */
				else {
					if (!end_para(&w)) goto fail;
					w.heading = headings > 0;
				}
			}
			if (t.empty) continue;
			/* every pair naming this element's id, in this chapter */
			if (attr(&t, "id", id, sizeof id)) {
				int n, at = by_id_find(ids, nids, id, &n);

				if (n) first = ids[at].pair;
				for (i = at; i < at + n; i++)
					if (!wait_for(&w, ids[i].pair)) goto fail;
			}
			if (depth < (int)(sizeof stack / sizeof stack[0])) {
				stack[depth].name = t.name;
				stack[depth].nlen = t.nlen;
				stack[depth].mark = first;
				stack[depth].italic = is_italic(&t);
				w.italic += stack[depth].italic;
				depth++;
			}
			continue;
		}
		/* a close: the marks its open started end here, before the paragraph
		 * it may end */
		for (i = depth - 1; i >= 0; i--)
			if (stack[i].nlen == t.nlen && !memcmp(stack[i].name, t.name, (size_t)t.nlen)) break;
		if (i >= 0) {
			int k;

			for (; depth > i; depth--) {
				int m = stack[depth - 1].mark;

				int n, at;

				/* an italic tag closing, and one left open inside it with it */
				if (stack[depth - 1].italic && --w.italic == 0 && !italic_end(&w)) goto fail;
				if (m < 0) continue;
				at = by_id_find(ids, nids, pairs[m].id, &n);
				for (k = at; k < at + n; k++) {
					int pair = ids[k].pair;

					if (w.waiting[pair]) { w.marks[pair].from = (int)w.g.n; w.waiting[pair] = false; }
					w.marks[pair].to = (int)w.g.n;
				}
			}
		}
		if (is_group(&t) && w.group) {
			if (--w.group == 0) {
				if (!end_para(&w)) goto fail;
				w.heading = headings > 0;
			}
		} else if (is_block(&t)) {
			if (is_heading(&t) && headings) headings--;
			if (w.group) w.join = true;
			else {
				if (!end_para(&w)) goto fail;
				w.heading = headings > 0;
			}
		}
	}
	if (!end_para(&w)) goto fail;
	w.g.s[w.g.n] = '\0';
	free(html);
	free(w.waiting);
	free(w.wait);
	free(ids);
	out->text = w.g.s;
	out->paras = w.paras;
	out->nparas = w.nparas;
	out->marks = w.marks;
	out->italics = w.italics;
	out->nitalics = w.nitalics;
	return true;
fail:
	free(html);
	free(w.g.s);
	free(w.paras);
	free(w.marks);
	free(w.italics);
	free(w.waiting);
	free(w.wait);
	free(ids);
	return false;
}

void epub_text_free(epub_text *t)
{
	free(t->text);
	free(t->paras);
	free(t->marks);
	free(t->italics);
	memset(t, 0, sizeof *t);
}
