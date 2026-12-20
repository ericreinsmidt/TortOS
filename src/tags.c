/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See tags.h. */
#define _FILE_OFFSET_BITS 64
#include "tags.h"

#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/types.h>

/* The most a wanted frame or item is read for; anything longer is cut, and a
 * book's name is never this long */
#define TEXT_MAX 1024

/* ---- text into UTF-8 ------------------------------------------------- */

/* One code point onto `out`, whole or not at all, so a cut name is still
 * valid UTF-8 */
static void put_cp(char *out, size_t n, size_t *k, uint32_t c)
{
	unsigned char b[4];
	size_t len, i;

	if (c < 0x80) { b[0] = (unsigned char)c; len = 1; }
	else if (c < 0x800) { b[0] = (unsigned char)(0xC0 | c >> 6); b[1] = (unsigned char)(0x80 | (c & 63)); len = 2; }
	else if (c < 0x10000) {
		b[0] = (unsigned char)(0xE0 | c >> 12); b[1] = (unsigned char)(0x80 | ((c >> 6) & 63));
		b[2] = (unsigned char)(0x80 | (c & 63)); len = 3;
	} else {
		b[0] = (unsigned char)(0xF0 | c >> 18); b[1] = (unsigned char)(0x80 | ((c >> 12) & 63));
		b[2] = (unsigned char)(0x80 | ((c >> 6) & 63)); b[3] = (unsigned char)(0x80 | (c & 63)); len = 4;
	}
	if (*k + len >= n) return;
	for (i = 0; i < len; i++) out[(*k)++] = (char)b[i];
}

/* UTF-8 as it came, cut at a character's edge when it does not fit */
static void put_utf8(char *out, size_t n, const unsigned char *s, size_t len)
{
	size_t k = 0, i = 0;

	while (i < len && s[i]) {
		size_t c = 1;

		if (s[i] >= 0xF0) c = 4; else if (s[i] >= 0xE0) c = 3; else if (s[i] >= 0xC0) c = 2;
		if (i + c > len || k + c >= n) break;
		memcpy(out + k, s + i, c);
		k += c;
		i += c;
	}
	out[k] = '\0';
}

/* An ID3 text frame's body: its encoding byte, then the text. The first value
 * of several (2.4 separates them with a NUL). */
static void id3_text(const unsigned char *b, size_t len, char *out, size_t n)
{
	size_t k = 0, i = 0;
	int enc;

	out[0] = '\0';
	if (!len) return;
	enc = b[0];
	b++;
	len--;
	if (enc == 3) { put_utf8(out, n, b, len); return; }
	if (enc == 0) {
		for (; i < len && b[i]; i++) put_cp(out, n, &k, b[i]);
	} else if (enc == 1 || enc == 2) {
		int be = enc == 2;

		if (len >= 2 && ((b[0] == 0xFF && b[1] == 0xFE) || (b[0] == 0xFE && b[1] == 0xFF))) {
			be = b[0] == 0xFE;
			i = 2;
		}
		for (; i + 1 < len; i += 2) {
			uint32_t c = be ? (uint32_t)(b[i] << 8 | b[i + 1]) : (uint32_t)(b[i + 1] << 8 | b[i]);

			if (!c) break;
			/* A pair for what lies beyond the first 65,536 */
			if (c >= 0xD800 && c < 0xDC00 && i + 3 < len) {
				uint32_t lo = be ? (uint32_t)(b[i + 2] << 8 | b[i + 3])
				                 : (uint32_t)(b[i + 3] << 8 | b[i + 2]);

				if (lo >= 0xDC00 && lo < 0xE000) {
					c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
					i += 2;
				}
			}
			put_cp(out, n, &k, c);
		}
	}
	out[k] = '\0';
}

/* ---- MP3: ID3v2 at the front ------------------------------------------ */

static uint32_t be32(const unsigned char *b)
{
	return (uint32_t)b[0] << 24 | (uint32_t)b[1] << 16 | (uint32_t)b[2] << 8 | b[3];
}

static uint32_t syncsafe(const unsigned char *b)
{
	return (uint32_t)(b[0] & 127) << 21 | (uint32_t)(b[1] & 127) << 14 |
	       (uint32_t)(b[2] & 127) << 7 | (b[3] & 127);
}

/* Which of the four fields a frame is, by its name in that version */
static char *id3_field(int v, const unsigned char *id, file_tags *t)
{
	static const char *const two[] = { "TT2", "TP1", "TAL", "TP2" };
	static const char *const more[] = { "TIT2", "TPE1", "TALB", "TPE2" };
	char *fields[] = { t->title, t->artist, t->album, t->album_artist };
	int i;

	for (i = 0; i < 4; i++)
		if (v == 2 ? !memcmp(id, two[i], 3) : !memcmp(id, more[i], 4)) return fields[i];
	return NULL;
}

/* The track's or the disc's number, when a frame is one of those */
static int *id3_number(int v, const unsigned char *id, file_tags *t)
{
	if (v == 2 ? !memcmp(id, "TRK", 3) : !memcmp(id, "TRCK", 4)) return &t->track;
	if (v == 2 ? !memcmp(id, "TPA", 3) : !memcmp(id, "TPOS", 4)) return &t->disc;
	return NULL;
}

/* The number a tag's text starts with: 3 from "3", "03" and "3/12", 0 from
 * text that starts with none or with one too long to be a track's */
static int leading_number(const char *s)
{
	int n = 0;

	while (*s == ' ') s++;
	for (; *s >= '0' && *s <= '9'; s++)
		if ((n = n * 10 + (*s - '0')) > 9999) return 0;
	return n;
}

/* One ID3v2 tag starting at `at`, filling the fields still empty; where the
 * next one could start in `next`. False when there is no tag there. */
static bool id3_at(FILE *f, off_t at, off_t size, file_tags *t, off_t *next)
{
	unsigned char h[10], fh[10], body[TEXT_MAX];
	off_t pos, end;
	int v;

	if (fseeko(f, at, SEEK_SET) || fread(h, 1, 10, f) != 10 || memcmp(h, "ID3", 3)) return false;
	v = h[3];
	if (v < 2 || v > 4 || (h[6] | h[7] | h[8] | h[9]) & 0x80) return false;
	end = at + 10 + (off_t)syncsafe(h + 6);
	if (end > size) end = size;
	*next = end;
	pos = at + 10;
	/* An extended header, which 2.3 sizes without its own size field and 2.4
	 * with it. Unsynchronisation, which no book has been seen with, is not
	 * undone: a name with an 0xFF in it would come back with a byte too many. */
	if (v >= 3 && (h[5] & 0x40)) {
		unsigned char e[4];

		if (fread(e, 1, 4, f) != 4) return true;
		pos += v == 4 ? (off_t)syncsafe(e) : 4 + (off_t)be32(e);
		if (fseeko(f, pos, SEEK_SET)) return true;
	}
	for (;;) {
		int hl = v == 2 ? 6 : 10;
		off_t fs;
		char *dst;
		int *num;

		if (pos + hl > end || fread(fh, 1, (size_t)hl, f) != (size_t)hl || !fh[0]) break;
		if (v == 2) fs = (off_t)fh[3] << 16 | (off_t)fh[4] << 8 | fh[5];
		/* 2.4 sizes frames syncsafe, but some writers don't: a size whose
		 * top bits are set can only have been meant the 2.3 way */
		else if (v == 4 && !((fh[4] | fh[5] | fh[6] | fh[7]) & 0x80)) fs = (off_t)syncsafe(fh + 4);
		else fs = (off_t)be32(fh + 4);
		pos += hl;
		/* An empty frame, as some taggers leave a URL they never filled: on
		 * past it, where stopping lost every name after it */
		if (fs == 0) continue;
		if (fs < 0 || pos + fs > end) break;
		if ((dst = id3_field(v, fh, t)) && !dst[0]) {
			size_t want = fs > TEXT_MAX ? TEXT_MAX : (size_t)fs;

			if (fread(body, 1, want, f) != want) break;
			id3_text(body, want, dst, sizeof t->title);
		} else if ((num = id3_number(v, fh, t)) && !*num) {
			size_t want = fs > TEXT_MAX ? TEXT_MAX : (size_t)fs;
			char digits[32];

			if (fread(body, 1, want, f) != want) break;
			id3_text(body, want, digits, sizeof digits);
			*num = leading_number(digits);
		}
		pos += fs;
		if (fseeko(f, pos, SEEK_SET)) break;
	}
	return true;
}

/* The tag at the front, and a second straight after it, as some rips carry:
 * an album's artist found only in the second (2026-11-16, 12 files of one
 * album in Eric's old library) */
static bool id3(FILE *f, off_t size, file_tags *t)
{
	off_t next = 0, again;

	if (!id3_at(f, 0, size, t, &next)) return false;
	if (next + 10 <= size) id3_at(f, next, size, t, &again);
	return true;
}

/* ---- ID3v1, at the end of an MP3 ------------------------------------- */

/* One of ID3v1's fixed fields, Latin-1 and padded with spaces or NULs, into
 * `out` if it is still empty */
static void v1_text(const unsigned char *b, size_t len, char *out, size_t n)
{
	size_t k = 0, i, end = 0;

	if (out[0]) return;
	for (i = 0; i < len && b[i]; i++)
		if (b[i] != ' ') end = i + 1;
	for (i = 0; i < end; i++) put_cp(out, n, &k, b[i]);
	out[k] = '\0';
}

/* The last 128 bytes, when they are an ID3v1 tag: title, artist and album, 30
 * bytes each, and ID3v1.1's track number, a NUL where the comment's 29th byte
 * would be and the number after it. Only fields still empty are filled, so a
 * longer ID3v2 name at the front wins. Some rips carry nothing else
 * (2026-12-20, a whole album on the Pixel 2's test card). */
static bool id3v1(FILE *f, off_t size, file_tags *t)
{
	unsigned char b[128];

	if (size < 128 || fseeko(f, size - 128, SEEK_SET) || fread(b, 1, 128, f) != 128 ||
	    memcmp(b, "TAG", 3))
		return false;
	v1_text(b + 3, 30, t->title, sizeof t->title);
	v1_text(b + 33, 30, t->artist, sizeof t->artist);
	v1_text(b + 63, 30, t->album, sizeof t->album);
	if (!t->track && b[125] == 0 && b[126]) t->track = b[126];
	return true;
}

/* ---- M4A, M4B: moov/udta/meta/ilst ----------------------------------- */

/* The atom at `at`, inside [.., end): its type, where its body starts and
 * where it ends. False when there is none, or it runs past `end`. */
static bool atom_at(FILE *f, off_t at, off_t end, char type[5], off_t *body, off_t *stop)
{
	unsigned char b[16];
	uint64_t s;

	if (at + 8 > end || fseeko(f, at, SEEK_SET) || fread(b, 1, 8, f) != 8) return false;
	memcpy(type, b + 4, 4);
	type[4] = '\0';
	s = be32(b);
	*body = at + 8;
	if (s == 1) {
		if (fread(b + 8, 1, 8, f) != 8) return false;
		s = (uint64_t)be32(b + 8) << 32 | be32(b + 12);
		*body = at + 16;
	} else if (s == 0) {
		s = (uint64_t)(end - at);          /* to the end of what holds it */
	}
	if (s < (uint64_t)(*body - at) || s > (uint64_t)(end - at)) return false;
	*stop = at + (off_t)s;
	return true;
}

/* The first child of [from, end) named `want` */
static bool child(FILE *f, off_t from, off_t end, const char *want, off_t *body, off_t *stop)
{
	char type[5];
	int guard = 0;

	while (from < end && guard++ < 4096) {
		if (!atom_at(f, from, end, type, body, stop)) return false;
		if (!strcmp(type, want)) return true;
		from = *stop;
	}
	return false;
}

static bool mp4(FILE *f, off_t size, file_tags *t)
{
	static const char *const items[] = { "\251nam", "\251ART", "\251alb", "aART" };
	char *fields[] = { t->title, t->artist, t->album, t->album_artist };
	char type[5];
	off_t body, stop, ub, ue, mb, me, ib, ie, at;
	unsigned char peek[4];
	int i, guard = 0;

	if (!atom_at(f, 0, size, type, &body, &stop) || strcmp(type, "ftyp")) return false;
	if (!child(f, 0, size, "moov", &body, &stop)) return false;
	if (!child(f, body, stop, "udta", &ub, &ue)) return false;
	if (!child(f, ub, ue, "meta", &mb, &me)) return false;
	/* meta is a full box in an MP4, its children after four bytes of version
	 * and flags; QuickTime's is not, and starts with them */
	if (fseeko(f, mb, SEEK_SET) || fread(peek, 1, 4, f) != 4) return false;
	if (!be32(peek)) mb += 4;
	if (!child(f, mb, me, "ilst", &ib, &ie)) return false;
	for (at = ib; at < ie && guard++ < 4096; at = stop) {
		off_t db, de;
		char dt[5];

		if (!atom_at(f, at, ie, type, &body, &stop)) break;
		for (i = 0; i < 4; i++) {
			unsigned char text[TEXT_MAX];
			size_t want;

			if (strcmp(type, items[i]) || fields[i][0]) continue;
			/* data: four bytes of type, four of locale, then the text */
			if (!atom_at(f, body, stop, dt, &db, &de) || strcmp(dt, "data") || de - db < 8) break;
			want = de - db - 8 > TEXT_MAX ? TEXT_MAX : (size_t)(de - db - 8);
			if (fseeko(f, db + 8, SEEK_SET) || fread(text, 1, want, f) != want) break;
			put_utf8(fields[i], sizeof t->title, text, want);
		}
		/* The track and the disc are numbers, not text: after the data's
		 * eight bytes, two of nothing, the number in two, then how many */
		if (!strcmp(type, "trkn") || !strcmp(type, "disk")) {
			int *num = type[0] == 't' ? &t->track : &t->disc;
			unsigned char b[4];

			if (!*num && atom_at(f, body, stop, dt, &db, &de) && !strcmp(dt, "data") &&
			    de - db >= 12 && !fseeko(f, db + 8, SEEK_SET) && fread(b, 1, 4, f) == 4)
				*num = b[2] << 8 | b[3];
		}
	}
	return true;
}

/* ---- FLAC, Ogg Vorbis, Opus: Vorbis comments -------------------------- */

/* Where the comments are read from: a stretch of the file, as a FLAC keeps
 * them, or one packet of an Ogg stream, which is cut into segments of up to
 * 255 bytes and spread over pages, each with its own header to step over.
 * A comment can be a whole cover picture, so nothing is held but the names. */
typedef struct {
	FILE *f;
	bool ogg;
	off_t left;                    /* FLAC: what is left of the block */
	unsigned char seg[255];        /* Ogg: this page's segments */
	int nseg, iseg, pages;
	int in_seg;                    /* what is left of the segment being read */
	bool ended;                    /* the packet's last segment has been read */
} vc_src;

/* The next page's header, its segments ready to be read */
static bool ogg_page(vc_src *s)
{
	unsigned char h[27];

	if (s->pages++ > 8192) return false;
	if (fread(h, 1, 27, s->f) != 27 || memcmp(h, "OggS", 4) || h[4] != 0) return false;
	s->nseg = h[26];
	s->iseg = 0;
	return fread(s->seg, 1, (size_t)s->nseg, s->f) == (size_t)s->nseg;
}

/* `n` bytes into `out`, or past them when it is NULL. False when the block or
 * the packet ends first. */
static bool vc_get(vc_src *s, unsigned char *out, size_t n)
{
	if (!s->ogg) {
		if ((off_t)n > s->left) return false;
		s->left -= (off_t)n;
		return out ? fread(out, 1, n, s->f) == n : !fseeko(s->f, (off_t)n, SEEK_CUR);
	}
	while (n) {
		size_t take;

		if (!s->in_seg) {
			if (s->ended) return false;
			if (s->iseg == s->nseg && !ogg_page(s)) return false;
			if (s->iseg == s->nseg) continue;                  /* a page with nothing in it */
			s->in_seg = s->seg[s->iseg++];
			/* A segment short of 255 is its packet's last */
			if (s->in_seg < 255) s->ended = true;
			if (!s->in_seg) continue;
		}
		take = n < (size_t)s->in_seg ? n : (size_t)s->in_seg;
		if (out ? fread(out, 1, take, s->f) != take : fseeko(s->f, (off_t)take, SEEK_CUR) != 0)
			return false;
		if (out) out += take;
		s->in_seg -= (int)take;
		n -= take;
	}
	return true;
}

/* To the start of the Ogg stream's next packet */
static bool ogg_next_packet(vc_src *s)
{
	while (!s->ended || s->in_seg) {
		if (s->in_seg) {
			if (fseeko(s->f, s->in_seg, SEEK_CUR)) return false;
			s->in_seg = 0;
			continue;
		}
		if (s->iseg == s->nseg && !ogg_page(s)) return false;
		if (s->iseg == s->nseg) continue;
		s->in_seg = s->seg[s->iseg++];
		if (s->in_seg < 255) s->ended = true;
	}
	s->ended = false;
	return true;
}

static uint32_t le32(const unsigned char *b)
{
	return (uint32_t)b[3] << 24 | (uint32_t)b[2] << 16 | (uint32_t)b[1] << 8 | b[0];
}

/* Whether a comment's name, the `len` bytes before its "=", is `want`. Names
 * are in any case. */
static bool vc_named(const unsigned char *name, size_t len, const char *want)
{
	size_t i;

	if (strlen(want) != len) return false;
	for (i = 0; i < len; i++) {
		unsigned char c = name[i];

		if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 32);
		if (c != (unsigned char)want[i]) return false;
	}
	return true;
}

/* The comments themselves, the same in all three: the writer's name, how
 * many there are, then each as its length and "NAME=value" in UTF-8. The
 * first of each name is kept, as with the other formats. */
static bool vorbis_comments(vc_src *s, file_tags *t)
{
	static const char *const names[] = { "TITLE", "ARTIST", "ALBUM", "ALBUMARTIST", "ALBUM ARTIST" };
	char *fields[] = { t->title, t->artist, t->album, t->album_artist, t->album_artist };
	unsigned char b[4], text[TEXT_MAX];
	uint32_t count, i;

	if (!vc_get(s, b, 4) || !vc_get(s, NULL, le32(b)) || !vc_get(s, b, 4)) return false;
	count = le32(b);
	for (i = 0; i < count && i < 4096; i++) {
		size_t len, want, eq, k;

		if (!vc_get(s, b, 4)) break;
		len = le32(b);
		want = len > TEXT_MAX ? TEXT_MAX : len;
		if (!vc_get(s, text, want) || !vc_get(s, NULL, len - want)) break;
		for (eq = 0; eq < want && text[eq] != '='; eq++) { }
		if (eq == want) continue;
		for (k = 0; k < 5; k++)
			if (vc_named(text, eq, names[k]) && !fields[k][0])
				put_utf8(fields[k], sizeof t->title, text + eq + 1, want - eq - 1);
		if (vc_named(text, eq, "TRACKNUMBER") || vc_named(text, eq, "DISCNUMBER")) {
			int *num = text[0] == 'T' || text[0] == 't' ? &t->track : &t->disc;
			char digits[32];

			put_utf8(digits, sizeof digits, text + eq + 1, want - eq - 1);
			if (!*num) *num = leading_number(digits);
		}
	}
	return true;
}

/* A FLAC: "fLaC", then blocks, each a byte of what it is (the top bit on the
 * last), three of its length, and that much. The comments are block 4. */
static bool flac(FILE *f, off_t size, file_tags *t)
{
	unsigned char h[4];
	off_t at = 4;
	int guard = 0;

	if (fseeko(f, 0, SEEK_SET) || fread(h, 1, 4, f) != 4 || memcmp(h, "fLaC", 4)) return false;
	while (guard++ < 1024 && at + 4 <= size) {
		off_t len;

		if (fseeko(f, at, SEEK_SET) || fread(h, 1, 4, f) != 4) break;
		len = (off_t)h[1] << 16 | (off_t)h[2] << 8 | h[3];
		if (at + 4 + len > size) break;
		if ((h[0] & 127) == 4) {
			vc_src s = { .f = f, .left = len };

			vorbis_comments(&s, t);
			break;
		}
		if (h[0] & 128) break;
		at += 4 + len;
	}
	return true;
}

/* An Ogg stream of Vorbis or Opus: the first packet says which, and the
 * second is the comments, after "\3vorbis" or "OpusTags" */
static bool ogg(FILE *f, file_tags *t)
{
	vc_src s = { .f = f, .ogg = true };
	unsigned char b[8];
	bool opus;

	if (fseeko(f, 0, SEEK_SET) || !ogg_page(&s) || !vc_get(&s, b, 8)) return false;
	opus = !memcmp(b, "OpusHead", 8);
	if (!opus && memcmp(b, "\1vorbis", 7)) return false;
	if (!ogg_next_packet(&s) || !vc_get(&s, b, opus ? 8 : 7)) return true;
	if (memcmp(b, opus ? "OpusTags" : "\3vorbis", opus ? 8 : 7)) return true;
	vorbis_comments(&s, t);
	return true;
}

bool tags_read(const char *path, file_tags *out)
{
	struct stat st;
	FILE *f;
	bool ok;

	memset(out, 0, sizeof *out);
	if (!(f = fopen(path, "rb"))) return false;
	if (fstat(fileno(f), &st) != 0) { fclose(f); return false; }
	/* Small reads: a tag is a few hundred bytes, and the default buffer would
	 * read kilobytes of audio after it for every one */
	setvbuf(f, NULL, _IOFBF, 1024);
	ok = id3(f, st.st_size, out);
	/* An ID3v1 tag at the end fills in behind an ID3v2 one at the front */
	if (ok) id3v1(f, st.st_size, out);
	if (!ok) {
		memset(out, 0, sizeof *out);
		ok = mp4(f, st.st_size, out);
	}
	if (!ok) {
		memset(out, 0, sizeof *out);
		ok = flac(f, st.st_size, out) || ogg(f, out);
	}
	/* And alone, last, so a FLAC with one tacked on keeps its own names */
	if (!ok) {
		memset(out, 0, sizeof *out);
		ok = id3v1(f, st.st_size, out);
		if (!ok) memset(out, 0, sizeof *out);
	}
	fclose(f);
	return ok;
}
