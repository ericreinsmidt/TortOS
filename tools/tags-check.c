/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Does the tag reader find a book's names in the files books come as?
 *
 *     make check-tags
 *
 * Each case builds a small file under /tmp in one shape a real book takes -
 * an MP3 with an ID3v2.2, 2.3 or 2.4 tag in each of its text encodings, an M4B
 * with its tags before the audio or after it - and reads it back. Then the
 * files that must come back empty and must not crash it: no tag, a tag longer
 * than its file, a file whose front is zeros (three of a real book's were, on
 * the Brick's card, 2026-11-16).
 *
 * No SDL, no device, no fixtures in the repository: the bytes are built here.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "../src/tags.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			printf("  FAIL: ");                                               \
			printf(__VA_ARGS__);                                              \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond);    \
			failures++;                                                       \
		}                                                                     \
	} while (0)

static char root[256];

/* ---- building files --------------------------------------------------- */

typedef struct { unsigned char *b; size_t n, cap; } buf;

static void put(buf *x, const void *p, size_t n)
{
	if (x->n + n > x->cap) {
		x->cap = (x->n + n) * 2 + 64;
		x->b = realloc(x->b, x->cap);
	}
	memcpy(x->b + x->n, p, n);
	x->n += n;
}

static void put_be32(buf *x, unsigned long v)
{
	unsigned char b[4] = { (unsigned char)(v >> 24), (unsigned char)(v >> 16),
	                       (unsigned char)(v >> 8), (unsigned char)v };
	put(x, b, 4);
}

static void put_syncsafe(buf *x, unsigned long v)
{
	unsigned char b[4] = { (unsigned char)((v >> 21) & 127), (unsigned char)((v >> 14) & 127),
	                       (unsigned char)((v >> 7) & 127), (unsigned char)(v & 127) };
	put(x, b, 4);
}

static void zeros(buf *x, size_t n)
{
	while (n--) put(x, "", 1);
}

/* One ID3 text frame: the frame's header for version `v`, then the encoding
 * byte and the text as given (already in that encoding) */
static void id3_frame(buf *x, int v, const char *id, int enc, const void *text, size_t len)
{
	unsigned long size = (unsigned long)len + 1;
	unsigned char e = (unsigned char)enc;

	if (v == 2) {
		unsigned char h[6] = { (unsigned char)id[0], (unsigned char)id[1], (unsigned char)id[2],
		                       (unsigned char)(size >> 16), (unsigned char)(size >> 8), (unsigned char)size };
		put(x, h, 6);
	} else {
		put(x, id, 4);
		if (v == 4) put_syncsafe(x, size); else put_be32(x, size);
		put(x, "\0\0", 2);
	}
	put(x, &e, 1);
	put(x, text, len);
}

/* The tag's own header in front of frames already built, then some audio */
static void id3_file(const char *name, int v, const buf *frames, size_t audio, unsigned flags)
{
	char path[512];
	buf x = { 0 };
	unsigned char h[6] = { 'I', 'D', '3', (unsigned char)v, 0, (unsigned char)flags };
	FILE *f;

	put(&x, h, 6);
	put_syncsafe(&x, (unsigned long)frames->n);
	put(&x, frames->b, frames->n);
	while (audio--) put(&x, "\xff", 1);
	snprintf(path, sizeof path, "%s/%s", root, name);
	f = fopen(path, "wb");
	fwrite(x.b, 1, x.n, f);
	fclose(f);
	free(x.b);
}

static void text(buf *x, int v, const char *id, const char *s)
{
	id3_frame(x, v, id, 0, s, strlen(s));
}

/* An MP4 atom around what is already in `body` */
static void atom(buf *x, const char *type, const buf *body)
{
	put_be32(x, (unsigned long)body->n + 8);
	put(x, type, 4);
	put(x, body->b, body->n);
}

static void ilst_item(buf *ilst, const char *type, const char *s)
{
	buf data = { 0 }, item = { 0 };

	put_be32(&data, 1);            /* UTF-8 */
	put_be32(&data, 0);            /* locale */
	put(&data, s, strlen(s));
	atom(&item, "data", &data);
	atom(ilst, type, &item);
	free(data.b);
	free(item.b);
}

/* A track's or a disc's number as an MP4 keeps it: binary, after two bytes of
 * nothing, with how many there are behind it */
static void ilst_number(buf *ilst, const char *type, int number, int of)
{
	buf data = { 0 }, item = { 0 };
	unsigned char b[8] = { 0, 0, (unsigned char)(number >> 8), (unsigned char)number,
	                       (unsigned char)(of >> 8), (unsigned char)of, 0, 0 };

	put_be32(&data, 0);            /* binary */
	put_be32(&data, 0);            /* locale */
	put(&data, b, type[0] == 't' ? 8 : 6);
	atom(&item, "data", &data);
	atom(ilst, type, &item);
	free(data.b);
	free(item.b);
}

/* What the next mp4_file is given for its track and its disc, 0 for none */
static int mp4_track, mp4_disc;

/* An M4B: ftyp, then moov (with udta/meta/ilst) before or after the audio.
 * `big` writes the audio's atom with a 64-bit size, as long books need. */
static void mp4_file(const char *name, bool tags_first, bool big, const char *title,
                     const char *artist, const char *album, const char *aartist)
{
	char path[512];
	buf ftyp = { 0 }, ilst = { 0 }, meta = { 0 }, udta = { 0 }, trak = { 0 }, moov_body = { 0 },
	    moov = { 0 }, x = { 0 }, hdlr = { 0 }, mdat = { 0 }, tkhd = { 0 };
	FILE *f;

	put(&ftyp, "M4B \0\0\0\0M4B mp42isom", 20);
	if (title) ilst_item(&ilst, "\251nam", title);
	if (artist) ilst_item(&ilst, "\251ART", artist);
	if (album) ilst_item(&ilst, "\251alb", album);
	if (aartist) ilst_item(&ilst, "aART", aartist);
	if (mp4_track) ilst_number(&ilst, "trkn", mp4_track, 12);
	if (mp4_disc) ilst_number(&ilst, "disk", mp4_disc, 2);
	put_be32(&meta, 0);                                  /* meta is a full box */
	zeros(&hdlr, 24);
	atom(&meta, "hdlr", &hdlr);
	atom(&meta, "ilst", &ilst);
	atom(&udta, "meta", &meta);
	zeros(&tkhd, 84);                                    /* a track, to be passed over */
	atom(&trak, "tkhd", &tkhd);
	atom(&moov_body, "trak", &trak);
	atom(&moov_body, "udta", &udta);
	atom(&moov, "moov", &moov_body);

	atom(&x, "ftyp", &ftyp);
	if (tags_first) put(&x, moov.b, moov.n);
	if (big) {
		put_be32(&x, 1);
		put(&x, "mdat", 4);
		put_be32(&x, 0);
		put_be32(&x, 16 + 70000);
		zeros(&mdat, 70000);
		put(&x, mdat.b, mdat.n);
	} else {
		zeros(&mdat, 70000);
		atom(&x, "mdat", &mdat);
	}
	if (!tags_first) put(&x, moov.b, moov.n);

	snprintf(path, sizeof path, "%s/%s", root, name);
	f = fopen(path, "wb");
	fwrite(x.b, 1, x.n, f);
	fclose(f);
	free(ftyp.b); free(ilst.b); free(meta.b); free(udta.b); free(trak.b); free(moov_body.b);
	free(moov.b); free(x.b); free(hdlr.b); free(mdat.b); free(tkhd.b);
}

static void put_le32(buf *x, unsigned long v)
{
	unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8),
	                       (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
	put(x, b, 4);
}

/* Vorbis comments as FLAC, Ogg Vorbis and Opus all keep them: the writer's
 * name, how many, then each as its length and "NAME=value". `big` puts a
 * comment of that many bytes first, as a cover picture is. */
static void comments(buf *x, const char *const *list, int n, size_t big)
{
	int i;

	put_le32(x, 6);
	put(x, "a test", 6);
	put_le32(x, (unsigned long)n + (big ? 1 : 0));
	if (big) {
		put_le32(x, (unsigned long)big);
		put(x, "METADATA_BLOCK_PICTURE=", 23);
		{
			size_t left = big - 23;

			while (left--) put(x, "A", 1);
		}
	}
	for (i = 0; i < n; i++) {
		put_le32(x, (unsigned long)strlen(list[i]));
		put(x, list[i], strlen(list[i]));
	}
}

static void write_file(const char *name, const buf *x)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", root, name);
	f = fopen(path, "wb");
	fwrite(x->b, 1, x->n, f);
	fclose(f);
}

/* One FLAC block: what it is, the top bit on the last, and its length */
static void flac_block(buf *x, int type, bool last, const buf *body)
{
	unsigned char h[4] = { (unsigned char)(type | (last ? 128 : 0)), (unsigned char)(body->n >> 16),
	                       (unsigned char)(body->n >> 8), (unsigned char)body->n };

	put(x, h, 4);
	put(x, body->b, body->n);
}

/* A FLAC: its stream's block, a picture's when `picture`, the comments, audio */
static void flac_file(const char *name, const char *const *list, int n, size_t picture)
{
	buf x = { 0 }, info = { 0 }, pic = { 0 }, vc = { 0 };

	put(&x, "fLaC", 4);
	zeros(&info, 34);
	flac_block(&x, 0, false, &info);
	if (picture) {
		zeros(&pic, picture);
		flac_block(&x, 6, false, &pic);
	}
	comments(&vc, list, n, 0);
	flac_block(&x, 4, true, &vc);
	zeros(&x, 3000);
	write_file(name, &x);
	free(x.b); free(info.b); free(pic.b); free(vc.b);
}

/* One packet onto an Ogg stream, cut into pages of at most `per` segments,
 * the way a long one runs on from page to page */
static void ogg_packet(buf *x, const buf *packet, int per)
{
	size_t at = 0;
	bool done = false;

	while (!done) {
		unsigned char h[27] = { 'O', 'g', 'g', 'S' }, table[255];
		int nseg = 0;
		size_t from = at;

		while (nseg < per && !done) {
			size_t take = packet->n - at < 255 ? packet->n - at : 255;

			table[nseg++] = (unsigned char)take;
			at += take;
			if (take < 255) done = true;
		}
		h[26] = (unsigned char)nseg;
		put(x, h, 27);
		put(x, table, (size_t)nseg);
		put(x, packet->b + from, at - from);
	}
}

/* An Ogg Vorbis or an Opus file: its first packet, its comments, some audio */
static void ogg_file(const char *name, bool opus, const char *const *list, int n, size_t big,
                     int per)
{
	buf x = { 0 }, first = { 0 }, vc = { 0 }, audio = { 0 };

	if (opus) put(&first, "OpusHead\1\2\0\0\200\273\0\0\0\0\0", 19);
	else { put(&first, "\1vorbis", 7); zeros(&first, 23); }
	ogg_packet(&x, &first, 255);
	put(&vc, opus ? "OpusTags" : "\3vorbis", opus ? 8 : 7);
	comments(&vc, list, n, big);
	ogg_packet(&x, &vc, per);
	zeros(&audio, 700);
	ogg_packet(&x, &audio, 255);
	write_file(name, &x);
	free(x.b); free(first.b); free(vc.b); free(audio.b);
}

static void raw_file(const char *name, const void *b, size_t n)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof path, "%s/%s", root, name);
	f = fopen(path, "wb");
	fwrite(b, 1, n, f);
	fclose(f);
}

static bool read_back(const char *name, file_tags *t)
{
	char path[512];

	snprintf(path, sizeof path, "%s/%s", root, name);
	return tags_read(path, t);
}

#define SAME(field, want, what) \
	CHECK(!strcmp(t.field, want), "%s: " #field " was \"%s\", wanted \"%s\"", what, t.field, want)

/* ---- the cases -------------------------------------------------------- */

static void mp3s(void)
{
	file_tags t;

	printf("MP3, ID3v2.3, Latin-1 (the Hobbit's)\n");
	{
		buf fr = { 0 };

		text(&fr, 3, "TIT2", "The Hobbit 01-01");
		text(&fr, 3, "TPE1", "JRR Tolkein");
		text(&fr, 3, "TALB", "The Hobbit");
		text(&fr, 3, "COMM", "engRead by Bob Inglis");
		id3_file("hobbit.mp3", 3, &fr, 2000, 0);
		CHECK(read_back("hobbit.mp3", &t), "a tagged MP3 has tags");
		SAME(title, "The Hobbit 01-01", "v2.3");
		SAME(artist, "JRR Tolkein", "v2.3");
		SAME(album, "The Hobbit", "v2.3");
		SAME(album_artist, "", "v2.3, none given");
		free(fr.b);
	}

	printf("MP3, ID3v2.4, UTF-8 and syncsafe frame sizes\n");
	{
		buf fr = { 0 };

		id3_frame(&fr, 4, "TALB", 3, "Ensemble Hang\xc3\xa1r", 16);
		id3_frame(&fr, 4, "TPE2", 3, "A Hawk and A Hacksaw", 20);
		id3_file("v24.mp3", 4, &fr, 500, 0);
		CHECK(read_back("v24.mp3", &t), "a v2.4 tag reads");
		SAME(album, "Ensemble Hang\xc3\xa1r", "v2.4 UTF-8");
		SAME(album_artist, "A Hawk and A Hacksaw", "v2.4 album artist");
		free(fr.b);
	}

	printf("MP3, UTF-16 with and without a byte order mark\n");
	{
		buf fr = { 0 };
		/* "Banks, Iain M" little-endian with its mark; "Hydrogen" big-endian */
		const char le[] = "\xff\xfe" "B\0a\0n\0k\0s\0,\0 \0I\0a\0i\0n\0 \0M\0";
		const char be[] = "\0H\0y\0d\0r\0o\0g\0e\0n";

		id3_frame(&fr, 3, "TPE1", 1, le, sizeof le - 1);
		id3_frame(&fr, 4, "TALB", 2, be, sizeof be - 1);
		id3_file("utf16.mp3", 3, &fr, 500, 0);
		CHECK(read_back("utf16.mp3", &t), "a UTF-16 tag reads");
		SAME(artist, "Banks, Iain M", "UTF-16 with a mark");
		SAME(album, "Hydrogen", "UTF-16BE without one");
		free(fr.b);
	}

	printf("MP3, ID3v2.2, three-letter frames (old iTunes)\n");
	{
		buf fr = { 0 };

		text(&fr, 2, "TT2", "Disc 1");
		text(&fr, 2, "TP1", "Ursula K Le Guin");
		text(&fr, 2, "TAL", "A Wizard of Earthsea");
		id3_file("v22.mp3", 2, &fr, 500, 0);
		CHECK(read_back("v22.mp3", &t), "a v2.2 tag reads");
		SAME(title, "Disc 1", "v2.2");
		SAME(artist, "Ursula K Le Guin", "v2.2");
		SAME(album, "A Wizard of Earthsea", "v2.2");
		free(fr.b);
	}

	printf("MP3, a cover picture in front of the names\n");
	{
		buf fr = { 0 }, pic = { 0 };

		put(&pic, "image/jpeg\0\3\0", 13);
		zeros(&pic, 200000);
		put(&fr, "APIC", 4);
		put_be32(&fr, (unsigned long)pic.n);
		put(&fr, "\0\0", 2);
		put(&fr, pic.b, pic.n);
		text(&fr, 3, "TALB", "The Hydrogen Sonata (Culture book 10)");
		id3_file("cover.mp3", 3, &fr, 500, 0);
		CHECK(read_back("cover.mp3", &t), "a tag with a picture reads");
		SAME(album, "The Hydrogen Sonata (Culture book 10)", "after a 200 KB picture");
		free(fr.b);
		free(pic.b);
	}

	printf("MP3, an extended header\n");
	{
		buf fr = { 0 }, ext = { 0 };

		put_be32(&ext, 6);                /* v2.3: the size after this field */
		zeros(&ext, 6);
		text(&ext, 3, "TPE1", "Matt Dinniman");
		id3_file("ext.mp3", 3, &ext, 500, 0x40);
		CHECK(read_back("ext.mp3", &t), "a tag with an extended header reads");
		SAME(artist, "Matt Dinniman", "past the extended header");
		free(fr.b);
		free(ext.b);
	}

	printf("MP3, an empty frame before the names\n");
	{
		buf fr = { 0 };

		put(&fr, "WCOM\0\0\0\0\0\0", 10);
		text(&fr, 3, "TALB", "Wildflowers");
		id3_file("empty-frame.mp3", 3, &fr, 500, 0);
		CHECK(read_back("empty-frame.mp3", &t), "a tag with an empty frame reads");
		SAME(album, "Wildflowers", "past an empty frame");
		free(fr.b);
	}

	printf("MP3, a second tag straight after the first\n");
	{
		buf one = { 0 }, two = { 0 }, x = { 0 };
		unsigned char h[6] = { 'I', 'D', '3', 3, 0, 0 };
		char path[512];
		FILE *f;

		text(&one, 3, "TALB", "Transmissions From The Satellite Heart");
		text(&two, 3, "TPE1", "The Flaming Lips");
		text(&two, 3, "TALB", "Not This One");
		put(&x, h, 6); put_syncsafe(&x, (unsigned long)one.n); put(&x, one.b, one.n);
		put(&x, h, 6); put_syncsafe(&x, (unsigned long)two.n); put(&x, two.b, two.n);
		zeros(&x, 500);
		snprintf(path, sizeof path, "%s/two-tags.mp3", root);
		f = fopen(path, "wb"); fwrite(x.b, 1, x.n, f); fclose(f);
		CHECK(read_back("two-tags.mp3", &t), "a file with two tags reads");
		SAME(artist, "The Flaming Lips", "from the second tag");
		SAME(album, "Transmissions From The Satellite Heart", "the first tag's, not the second's");
		free(one.b); free(two.b); free(x.b);
	}

	printf("MP3, a name longer than the field\n");
	{
		buf fr = { 0 };
		char longer[300];

		memset(longer, 'a', sizeof longer - 1);
		longer[sizeof longer - 1] = '\0';
		text(&fr, 3, "TALB", longer);
		text(&fr, 3, "TPE1", "After");
		id3_file("long.mp3", 3, &fr, 500, 0);
		CHECK(read_back("long.mp3", &t), "a tag with a long name reads");
		CHECK(strlen(t.album) == sizeof t.album - 1, "a long name is cut to the field: %zu",
		      strlen(t.album));
		SAME(artist, "After", "the frame after a long one");
		free(fr.b);
	}
}

static void mp4s(void)
{
	file_tags t;

	printf("M4B, tags before the audio (Dungeon Crawler Carl's)\n");
	mp4_file("first.m4b", true, false,
	         "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", "Matt Dinniman",
	         "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", NULL);
	CHECK(read_back("first.m4b", &t), "an M4B has tags");
	SAME(title, "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", "moov first");
	SAME(artist, "Matt Dinniman", "moov first");
	SAME(album, "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", "moov first");

	printf("M4B, tags after the audio\n");
	mp4_file("last.m4b", false, false, NULL, "Iain M. Banks", "The Hydrogen Sonata", "Iain M. Banks");
	CHECK(read_back("last.m4b", &t), "an M4B with moov last has tags");
	SAME(artist, "Iain M. Banks", "moov last");
	SAME(album, "The Hydrogen Sonata", "moov last");
	SAME(album_artist, "Iain M. Banks", "moov last");

	printf("M4B, the audio's atom with a 64-bit size\n");
	mp4_file("big.m4b", false, true, NULL, NULL, "Beowulf", NULL);
	CHECK(read_back("big.m4b", &t), "an M4B past a 64-bit atom has tags");
	SAME(album, "Beowulf", "past a 64-bit mdat");

	printf("M4A with no ilst\n");
	mp4_file("bare.m4a", true, false, NULL, NULL, NULL, NULL);
	read_back("bare.m4a", &t);
	CHECK(!t.title[0] && !t.artist[0] && !t.album[0] && !t.album_artist[0],
	      "no names where the file has none");
}

/* Where a song sits in its album (#114) */
static void numbers(void)
{
	file_tags t;

	printf("MP3, a track and a disc, plain and as \"3/12\"\n");
	{
		buf fr = { 0 };

		text(&fr, 3, "TALB", "The Bends");
		text(&fr, 3, "TRCK", "3/12");
		text(&fr, 3, "TPOS", "2");
		id3_file("numbered.mp3", 3, &fr, 500, 0);
		CHECK(read_back("numbered.mp3", &t), "a numbered MP3 has tags");
		CHECK(t.track == 3, "\"3/12\" is track 3, was %d", t.track);
		CHECK(t.disc == 2, "\"2\" is disc 2, was %d", t.disc);
		SAME(album, "The Bends", "beside its numbers");
		free(fr.b);
	}

	printf("MP3, ID3v2.4 in UTF-8 and ID3v2.2's three letters, with a zero in front\n");
	{
		buf fr = { 0 }, old = { 0 };
		const char wide[] = "\xff\xfe" "1\0" "1\0";          /* "11" in UTF-16 */

		id3_frame(&fr, 4, "TRCK", 3, "07", 2);
		id3_frame(&fr, 4, "TPOS", 1, wide, sizeof wide - 1);
		id3_file("v24n.mp3", 4, &fr, 500, 0);
		CHECK(read_back("v24n.mp3", &t), "a v2.4 tag reads");
		CHECK(t.track == 7, "\"07\" is track 7, was %d", t.track);
		CHECK(t.disc == 11, "a UTF-16 \"11\" is disc 11, was %d", t.disc);

		text(&old, 2, "TRK", "12/12");
		text(&old, 2, "TPA", "1/2");
		id3_file("v22n.mp3", 2, &old, 500, 0);
		CHECK(read_back("v22n.mp3", &t), "a v2.2 tag reads");
		CHECK(t.track == 12 && t.disc == 1, "v2.2: track %d, disc %d, wanted 12 and 1",
		      t.track, t.disc);
		free(fr.b);
		free(old.b);
	}

	printf("MP3, no number, and text that isn't one\n");
	{
		buf fr = { 0 }, odd = { 0 };

		text(&fr, 3, "TIT2", "Planet Telex");
		id3_file("unnumbered.mp3", 3, &fr, 500, 0);
		CHECK(read_back("unnumbered.mp3", &t), "an unnumbered MP3 has tags");
		CHECK(t.track == 0 && t.disc == 0, "no number is 0: track %d, disc %d", t.track, t.disc);

		text(&odd, 3, "TRCK", "A1");
		text(&odd, 3, "TPOS", "99999999999999999999");
		id3_file("odd.mp3", 3, &odd, 500, 0);
		CHECK(read_back("odd.mp3", &t), "an oddly numbered MP3 has tags");
		CHECK(t.track == 0, "\"A1\" is no number, was %d", t.track);
		CHECK(t.disc == 0, "a number too long to be one is none, was %d", t.disc);
		free(fr.b);
		free(odd.b);
	}

	printf("M4A, a track and a disc, and neither\n");
	mp4_track = 9;
	mp4_disc = 2;
	mp4_file("numbered.m4a", true, false, "Sulk", NULL, "The Bends", NULL);
	CHECK(read_back("numbered.m4a", &t), "a numbered M4A has tags");
	CHECK(t.track == 9 && t.disc == 2, "M4A: track %d, disc %d, wanted 9 and 2", t.track, t.disc);
	SAME(title, "Sulk", "beside its numbers");
	mp4_track = 300;
	mp4_disc = 0;
	mp4_file("long.m4a", false, false, NULL, NULL, "A Long Album", NULL);
	CHECK(read_back("long.m4a", &t), "an M4A with moov last has tags");
	CHECK(t.track == 300 && t.disc == 0, "M4A: track %d, disc %d, wanted 300 and 0",
	      t.track, t.disc);
	mp4_track = 0;
	mp4_file("plain.m4a", true, false, "Sulk", NULL, NULL, NULL);
	CHECK(read_back("plain.m4a", &t), "an unnumbered M4A has tags");
	CHECK(t.track == 0 && t.disc == 0, "no number is 0: track %d, disc %d", t.track, t.disc);
}

/* FLAC, Ogg Vorbis and Opus, whose tags are Vorbis comments (#114) */
static void vorbis(void)
{
	static const char *const bends[] = {
		"TITLE=Planet T\xc3\xa9lex", "ARTIST=Radiohead", "ALBUM=The Bends",
		"ALBUMARTIST=Radiohead and friends", "TRACKNUMBER=3/12", "DISCNUMBER=2",
	};
	static const char *const lower[] = {
		"title=Sulk", "Album Artist=Radiohead", "tracknumber=09", "discnumber=1/2",
		"TITLE=A second title", "COMMENT=nothing with an equals = in it matters",
		"no equals sign at all",
	};
	static const char *const named[] = { "ALBUM=Kid A" };
	file_tags t;

	printf("FLAC, its comments after its stream's block\n");
	flac_file("bends.flac", bends, 6, 0);
	CHECK(read_back("bends.flac", &t), "a tagged FLAC has tags");
	SAME(title, "Planet T\xc3\xa9lex", "FLAC");
	SAME(artist, "Radiohead", "FLAC");
	SAME(album, "The Bends", "FLAC");
	SAME(album_artist, "Radiohead and friends", "FLAC");
	CHECK(t.track == 3 && t.disc == 2, "FLAC: track %d, disc %d, wanted 3 and 2", t.track, t.disc);

	printf("FLAC, a cover picture in front, names in small letters\n");
	flac_file("lower.flac", lower, 7, 200000);
	CHECK(read_back("lower.flac", &t), "a FLAC with a picture has tags");
	SAME(title, "Sulk", "the first of two titles");
	SAME(album_artist, "Radiohead", "\"Album Artist\" with a space");
	CHECK(t.track == 9 && t.disc == 1, "FLAC: track %d, disc %d, wanted 9 and 1", t.track, t.disc);

	printf("FLAC with no comments\n");
	flac_file("bare.flac", NULL, 0, 0);
	CHECK(read_back("bare.flac", &t), "a FLAC is a file the reader knows");
	CHECK(!t.title[0] && !t.album[0] && !t.track && !t.disc, "and it has nothing to say");

	printf("Ogg Vorbis and Opus, the comments in one page\n");
	ogg_file("bends.ogg", false, bends, 6, 0, 255);
	CHECK(read_back("bends.ogg", &t), "a tagged Ogg Vorbis file has tags");
	SAME(title, "Planet T\xc3\xa9lex", "Ogg Vorbis");
	SAME(album_artist, "Radiohead and friends", "Ogg Vorbis");
	CHECK(t.track == 3 && t.disc == 2, "Ogg Vorbis: track %d, disc %d, wanted 3 and 2", t.track, t.disc);
	ogg_file("bends.opus", true, bends, 6, 0, 255);
	CHECK(read_back("bends.opus", &t), "a tagged Opus file has tags");
	SAME(album, "The Bends", "Opus");
	CHECK(t.track == 3 && t.disc == 2, "Opus: track %d, disc %d, wanted 3 and 2", t.track, t.disc);

	printf("Ogg Vorbis and Opus, a cover picture before the names, over many pages\n");
	ogg_file("pic.ogg", false, bends, 6, 300000, 17);
	CHECK(read_back("pic.ogg", &t), "an Ogg Vorbis file with a picture has tags");
	SAME(title, "Planet T\xc3\xa9lex", "past a picture");
	CHECK(t.track == 3 && t.disc == 2, "past a picture: track %d, disc %d", t.track, t.disc);
	ogg_file("pic.opus", true, lower, 7, 255 * 40, 1);
	CHECK(read_back("pic.opus", &t), "an Opus file a segment to a page has tags");
	SAME(title, "Sulk", "a segment to a page");
	CHECK(t.track == 9 && t.disc == 1, "a segment to a page: track %d, disc %d", t.track, t.disc);

	printf("Ogg and FLAC files cut short or lying about their lengths\n");
	{
		buf x = { 0 }, vc = { 0 }, first = { 0 };
		char path[512];
		FILE *f;
		long cut;

		/* Every length an Ogg file with a picture can be cut to, in steps */
		snprintf(path, sizeof path, "%s/pic.ogg", root);
		f = fopen(path, "rb");
		put(&x, "", 0);
		{
			unsigned char b[4096];
			size_t got;

			while ((got = fread(b, 1, sizeof b, f)) > 0) put(&x, b, got);
		}
		fclose(f);
		for (cut = 0; cut < (long)x.n; cut += 997) {
			raw_file("cut.ogg", x.b, (size_t)cut);
			read_back("cut.ogg", &t);
			CHECK(strlen(t.title) < sizeof t.title && t.track >= 0, "a cut Ogg file is read safely");
		}
		free(x.b);

		/* A comment that says it is four gigabytes, and a count of as many */
		memset(&x, 0, sizeof x);
		put(&first, "\1vorbis", 7);
		zeros(&first, 23);
		ogg_packet(&x, &first, 255);
		put(&vc, "\3vorbis", 7);
		put_le32(&vc, 0);
		put_le32(&vc, 0xffffffffUL);
		put_le32(&vc, 0xffffffffUL);
		put(&vc, "ALBUM=x", 7);
		ogg_packet(&x, &vc, 255);
		write_file("lies.ogg", &x);
		read_back("lies.ogg", &t);
		CHECK(!t.album[0], "a comment longer than its packet gives nothing");
		free(x.b); free(vc.b); free(first.b);

		memset(&x, 0, sizeof x);
		memset(&vc, 0, sizeof vc);
		put(&x, "fLaC", 4);
		put(&x, "\204\377\377\377", 4);              /* comments, far past the end */
		put(&x, "ALBUM=x", 7);
		write_file("runs.flac", &x);
		read_back("runs.flac", &t);
		CHECK(!t.album[0], "a FLAC block that runs past its file gives nothing");
		free(x.b);

		memset(&x, 0, sizeof x);
		put(&x, "fLaC", 4);
		comments(&vc, named, 1, 0);
		vc.n -= 3;                                         /* the last comment cut off */
		flac_block(&x, 4, true, &vc);
		write_file("short.flac", &x);
		read_back("short.flac", &t);
		CHECK(!t.album[0], "a comment longer than its block gives nothing");
		free(x.b); free(vc.b);
	}

	printf("an Ogg file of something else\n");
	{
		buf x = { 0 }, first = { 0 };

		put(&first, "\177FLAC\1\0", 7);
		zeros(&first, 40);
		ogg_packet(&x, &first, 255);
		write_file("flac.oga", &x);
		CHECK(!read_back("flac.oga", &t), "FLAC inside Ogg is not read: false");
		free(x.b); free(first.b);
	}
}

/* An ID3v1 tag, 128 bytes: title, artist and album NUL-padded, a year, and
 * with `track` an ID3v1.1 comment (a NUL, then the number) */
static void v1_tag(buf *x, const char *title, const char *artist, const char *album, int track)
{
	unsigned char b[128];

	memset(b, 0, sizeof b);
	memcpy(b, "TAG", 3);
	memcpy(b + 3, title, strlen(title) > 30 ? 30 : strlen(title));
	memcpy(b + 33, artist, strlen(artist) > 30 ? 30 : strlen(artist));
	memcpy(b + 63, album, strlen(album) > 30 ? 30 : strlen(album));
	memcpy(b + 93, "1995", 4);
	if (track) b[126] = (unsigned char)track;
	else memset(b + 97, 'x', 30);           /* ID3v1.0: a full comment, no number */
	b[127] = 255;
	put(x, b, sizeof b);
}

static void id3v1s(void)
{
	file_tags t;

	printf("MP3, ID3v1.1 alone at the end, Latin-1 and space padding\n");
	{
		buf x = { 0 };
		char title[] = "Caf\xe9 Song      ";

		zeros(&x, 3000);
		memset(x.b, 0xff, 3000);
		v1_tag(&x, title, "Ministry", "Filth Pig", 9);
		write_file("v1.mp3", &x);
		CHECK(read_back("v1.mp3", &t), "an MP3 with only ID3v1 has tags");
		SAME(title, "Caf\xc3\xa9 Song", "v1.1, Latin-1 to UTF-8, padding gone");
		SAME(artist, "Ministry", "v1.1");
		SAME(album, "Filth Pig", "v1.1");
		CHECK(t.track == 9, "v1.1's track number: %d", t.track);
		free(x.b);
	}

	printf("MP3, ID3v1.0, a whole comment and no number\n");
	{
		buf x = { 0 };

		zeros(&x, 500);
		v1_tag(&x, "A Title Thirty Characters Long", "Artist", "Album", 0);
		write_file("v10.mp3", &x);
		CHECK(read_back("v10.mp3", &t), "ID3v1.0 has tags");
		SAME(title, "A Title Thirty Characters Long", "v1.0, all 30");
		CHECK(t.track == 0, "no number in v1.0: %d", t.track);
		free(x.b);
	}

	printf("MP3, ID3v2 at the front and ID3v1 at the end\n");
	{
		buf fr = { 0 }, x = { 0 };
		char path[512];
		FILE *f;

		text(&fr, 3, "TIT2", "A Name Longer Than Thirty Characters Can Hold");
		id3_file("both.mp3", 3, &fr, 2000, 0);
		v1_tag(&x, "A Name Longer Than Thirty Cha", "Old Artist", "Old Album", 4);
		snprintf(path, sizeof path, "%s/both.mp3", root);
		f = fopen(path, "ab");
		fwrite(x.b, 1, x.n, f);
		fclose(f);
		CHECK(read_back("both.mp3", &t), "both tags read");
		SAME(title, "A Name Longer Than Thirty Characters Can Hold", "ID3v2's name wins");
		SAME(artist, "Old Artist", "ID3v1 fills what ID3v2 left empty");
		SAME(album, "Old Album", "and the album");
		CHECK(t.track == 4, "and the number: %d", t.track);
		free(fr.b);
		free(x.b);
	}

	printf("FLAC with an ID3v1 tag tacked on\n");
	{
		const char *list[] = { "TITLE=Prisoner", "ALBUM=Transistor" };
		buf x = { 0 };
		char path[512];
		FILE *f;

		flac_file("tacked.flac", list, 2, 0);
		v1_tag(&x, "Wrong", "Wrong", "Wrong", 1);
		snprintf(path, sizeof path, "%s/tacked.flac", root);
		f = fopen(path, "ab");
		fwrite(x.b, 1, x.n, f);
		fclose(f);
		CHECK(read_back("tacked.flac", &t), "the FLAC's own tags");
		SAME(title, "Prisoner", "the FLAC's comments, not the tacked-on tag");
		SAME(album, "Transistor", "the FLAC's album");
		free(x.b);
	}

	printf("MP3, a file shorter than a tag\n");
	{
		unsigned char b[100];

		memset(b, 0, sizeof b);
		memcpy(b + 97, "TAG", 3);
		raw_file("short.mp3", b, sizeof b);
		CHECK(!read_back("short.mp3", &t), "shorter than 128 bytes: false");
	}
}

static void damaged(void)
{
	file_tags t;
	unsigned char b[4096];

	printf("files with nothing to read\n");
	memset(b, 0xff, sizeof b);
	raw_file("plain.mp3", b, sizeof b);
	CHECK(!read_back("plain.mp3", &t) && !t.album[0], "no tag: false, nothing read");

	memset(b, 0, sizeof b);
	raw_file("zeros.mp3", b, sizeof b);
	CHECK(!read_back("zeros.mp3", &t) && !t.album[0], "a zeroed front: false");

	raw_file("empty.mp3", b, 0);
	CHECK(!read_back("empty.mp3", &t), "an empty file: false");

	CHECK(!read_back("missing.mp3", &t), "a file that isn't there: false");

	/* A tag that says it is far longer than the file, with a frame cut off */
	{
		unsigned char h[] = { 'I', 'D', '3', 3, 0, 0, 0x7f, 0x7f, 0x7f, 0x7f,
		                      'T', 'A', 'L', 'B', 0x7f, 0xff, 0xff, 0xff, 0, 0, 0, 'x' };

		raw_file("cut.mp3", h, sizeof h);
		read_back("cut.mp3", &t);
		CHECK(strlen(t.album) < sizeof t.album, "a tag longer than its file is read safely");
	}
	/* An MP4 whose atom sizes run past the end, and one that loops */
	{
		unsigned char m[] = { 0, 0, 0, 16, 'f', 't', 'y', 'p', 'M', '4', 'B', ' ', 0, 0, 0, 0,
		                      0x7f, 0xff, 0xff, 0xff, 'm', 'o', 'o', 'v' };
		unsigned char z[] = { 0, 0, 0, 16, 'f', 't', 'y', 'p', 'M', '4', 'B', ' ', 0, 0, 0, 0,
		                      0, 0, 0, 0, 'f', 'r', 'e', 'e' };

		raw_file("runs.m4b", m, sizeof m);
		CHECK(!read_back("runs.m4b", &t), "an MP4 whose moov runs past its end: false");
		raw_file("loops.m4b", z, sizeof z);
		CHECK(!read_back("loops.m4b", &t), "an MP4 with a zero-sized atom: false, and it stops");
	}
}

int main(void)
{
	char cmd[300];

	snprintf(root, sizeof root, "/tmp/tags-check.XXXXXX");
	if (!mkdtemp(root)) { perror("mkdtemp"); return 1; }

	printf("tags: a book's names from its first file\n");
	mp3s();
	mp4s();
	numbers();
	vorbis();
	id3v1s();
	damaged();

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
