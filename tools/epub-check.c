/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Does the EPUB reader find a read-along book's chapters, timings and words?
 *
 *     make check-epub
 *
 * Each case builds a small EPUB under /tmp, zipping it here with zlib, in one
 * shape a real book takes: parts stored and compressed, a package file in a
 * folder of its own, links with ../ and %20 in them, overlays timed every way
 * SMIL allows, and pieces marked on a span, a p or an h1, which the sample
 * book from the EPUB 3 samples does all three of in its first chapter. Then
 * the files that must be turned away without a crash: not a zip, cut short,
 * sizes past the end, bad compressed data, a CRC that does not match.
 *
 * No SDL, no device, no fixtures in the repository: the bytes are built here.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <zlib.h>

#include "../src/epub.h"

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

/* ---- building zips ---------------------------------------------------- */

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

static void put16(buf *x, unsigned v)
{
	unsigned char b[2] = { (unsigned char)v, (unsigned char)(v >> 8) };
	put(x, b, 2);
}

static void put32(buf *x, unsigned long v)
{
	unsigned char b[4] = { (unsigned char)v, (unsigned char)(v >> 8),
	                       (unsigned char)(v >> 16), (unsigned char)(v >> 24) };
	put(x, b, 4);
}

static void set32(buf *x, size_t at, unsigned long v)
{
	x->b[at] = (unsigned char)v; x->b[at + 1] = (unsigned char)(v >> 8);
	x->b[at + 2] = (unsigned char)(v >> 16); x->b[at + 3] = (unsigned char)(v >> 24);
}

typedef struct {
	const char *name;
	const void *data;
	size_t len;          /* 0: strlen(data) */
	bool deflate;
} part;

/* Where each part's central directory entry and data went, for the cases
 * that damage one afterwards */
static size_t central_at[16], data_at[16], eocd_at;

static void zip(buf *z, const part *parts, int n, const char *comment)
{
	size_t local[16], cd;
	unsigned long crc[16], clen[16], len[16];
	int i;

	memset(z, 0, sizeof *z);
	for (i = 0; i < n; i++) {
		const unsigned char *d = parts[i].data;
		unsigned char *packed = NULL;
		uLongf plen;

		len[i] = parts[i].len ? parts[i].len : strlen(parts[i].data);
		crc[i] = crc32(0, d, (uInt)len[i]);
		if (parts[i].deflate) {
			z_stream s;

			memset(&s, 0, sizeof s);
			deflateInit2(&s, 9, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY);
			plen = deflateBound(&s, len[i]);
			packed = malloc(plen);
			s.next_in = (unsigned char *)d; s.avail_in = (uInt)len[i];
			s.next_out = packed; s.avail_out = (uInt)plen;
			deflate(&s, Z_FINISH);
			plen = s.total_out;
			deflateEnd(&s);
		} else {
			plen = len[i];
		}
		clen[i] = plen;
		local[i] = z->n;
		put32(z, 0x04034b50); put16(z, 20); put16(z, 0);
		put16(z, parts[i].deflate ? 8 : 0); put16(z, 0); put16(z, 0);
		put32(z, crc[i]); put32(z, clen[i]); put32(z, len[i]);
		put16(z, (unsigned)strlen(parts[i].name)); put16(z, 0);
		put(z, parts[i].name, strlen(parts[i].name));
		data_at[i] = z->n;
		put(z, packed ? packed : d, plen);
		free(packed);
	}
	cd = z->n;
	for (i = 0; i < n; i++) {
		central_at[i] = z->n;
		put32(z, 0x02014b50); put16(z, 20); put16(z, 20); put16(z, 0);
		put16(z, parts[i].deflate ? 8 : 0); put16(z, 0); put16(z, 0);
		put32(z, crc[i]); put32(z, clen[i]); put32(z, len[i]);
		put16(z, (unsigned)strlen(parts[i].name)); put16(z, 0); put16(z, 0);
		put16(z, 0); put16(z, 0); put32(z, 0); put32(z, local[i]);
		put(z, parts[i].name, strlen(parts[i].name));
	}
	eocd_at = z->n;
	put32(z, 0x06054b50); put16(z, 0); put16(z, 0);
	put16(z, (unsigned)n); put16(z, (unsigned)n);
	put32(z, z->n - 12 - cd); put32(z, cd);
	put16(z, comment ? (unsigned)strlen(comment) : 0);
	if (comment) put(z, comment, strlen(comment));
}

static const char *path_of(const char *name)
{
	static char p[2][400];
	static int k;

	k ^= 1;
	snprintf(p[k], sizeof p[k], "%s/%s", root, name);
	return p[k];
}

static void write_file(const char *name, const void *b, size_t n)
{
	FILE *f = fopen(path_of(name), "wb");

	if (!f) { perror(name); exit(1); }
	fwrite(b, 1, n, f);
	fclose(f);
}

static void write_zip(const char *name, const part *parts, int n, const char *comment)
{
	buf z;

	zip(&z, parts, n, comment);
	write_file(name, z.b, z.n);
	free(z.b);
}

/* Bytes that do not compress, like audio */
static unsigned char *noise(size_t n, unsigned seed)
{
	unsigned char *b = malloc(n);
	size_t i;

	for (i = 0; i < n; i++) {
		seed = seed * 1103515245u + 12345u;
		b[i] = (unsigned char)(seed >> 16);
	}
	return b;
}

static bool same_file(const char *path, const void *b, size_t n)
{
	FILE *f = fopen(path, "rb");
	unsigned char *got;
	size_t k;
	bool same;

	if (!f) return false;
	got = malloc(n + 1);
	k = fread(got, 1, n + 1, f);
	fclose(f);
	same = k == n && !memcmp(got, b, n);
	free(got);
	return same;
}

/* ---- the zip ---------------------------------------------------------- */

static void zips(void)
{
	unsigned char *audio = noise(300000, 7), *at_b;
	const char *page = "<p>Call me Ishmael. Call me Ishmael. Call me Ishmael.</p>";
	part parts[] = {
		{ "mimetype", "application/epub+zip", 0, false },
		{ "OEBPS/page.xhtml", page, 0, true },
		{ "OEBPS/audio/one.mp3", audio, 300000, false },
		{ "OEBPS/audio/two.mp3", audio, 300000, true },
	};
	long long at, size;
	bool stored;
	size_t len;
	char *s;
	epub *e;

	printf("the zip\n");
	write_zip("parts.epub", parts, 4, "a comment after the directory");
	e = epub_open(path_of("parts.epub"));
	CHECK(e != NULL, "a zip with a comment at its end opens");
	if (!e) return;

	s = epub_read(e, "mimetype", &len);
	CHECK(s && len == 20 && !strcmp(s, "application/epub+zip"), "a stored part reads back, NUL after it");
	free(s);
	s = epub_read(e, "OEBPS/page.xhtml", &len);
	CHECK(s && len == strlen(page) && !strcmp(s, page), "a compressed part reads back inflated");
	free(s);
	CHECK(!epub_read(e, "OEBPS/Page.xhtml", &len), "names are matched exactly, case and all");
	CHECK(!epub_read(e, "OEBPS/missing.xhtml", &len), "a missing part is NULL");

	CHECK(epub_where(e, "OEBPS/audio/one.mp3", &at, &size, &stored) && stored && size == 300000 &&
	      at == (long long)data_at[2], "a stored file's bytes are found where they sit");
	{
		FILE *f = fopen(path_of("parts.epub"), "rb");

		at_b = malloc(300000);
		CHECK(f && !fseek(f, (long)at, SEEK_SET) && fread(at_b, 1, 300000, f) == 300000 &&
		      !memcmp(at_b, audio, 300000), "and they are the file's bytes");
		if (f) fclose(f);
		free(at_b);
	}
	CHECK(epub_where(e, "OEBPS/audio/two.mp3", &at, &size, &stored) && !stored,
	      "a compressed file says so");

	CHECK(epub_extract(e, "OEBPS/audio/one.mp3", path_of("one.mp3")) &&
	      same_file(path_of("one.mp3"), audio, 300000), "a stored file copies out whole");
	CHECK(epub_extract(e, "OEBPS/audio/two.mp3", path_of("two.mp3")) &&
	      same_file(path_of("two.mp3"), audio, 300000), "a compressed file copies out inflated");
	CHECK(!epub_extract(e, "OEBPS/audio/three.mp3", path_of("three.mp3")) &&
	      access(path_of("three.mp3"), F_OK) != 0, "a missing file copies out nothing");
	epub_close(e);
	free(audio);
}

/* ---- a whole book ----------------------------------------------------- */

static const char *container =
	"<?xml version=\"1.0\"?>\n"
	"<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">\n"
	"  <rootfiles>\n"
	"    <rootfile full-path=\"OEBPS/content.opf\" media-type=\"application/oebps-package+xml\"/>\n"
	"  </rootfiles>\n"
	"</container>\n";

static const char *package =
	"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
	"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\" unique-identifier=\"id\">\n"
	"  <metadata xmlns:dc=\"http://purl.org/dc/elements/1.1/\">\n"
	"    <dc:title>Moby&#45;Dick</dc:title>\n"
	"    <dc:title>Or, The Whale</dc:title>\n"
	"    <dc:creator id=\"a\">Herman Melville</dc:creator>\n"
	"    <!-- <dc:creator>Not This One</dc:creator> -->\n"
	"    <meta property=\"media:duration\" refines=\"#ov1\">0:14:20.500</meta>\n"
	"    <meta property=\"media:duration\" refines=\"#ov2\">0:09:03</meta>\n"
	"    <meta property=\"media:duration\">0:23:23.500</meta>\n"
	"  </metadata>\n"
	"  <manifest>\n"
	"    <item id=\"c2\" href=\"text/ch%202.xhtml\" media-type=\"application/xhtml+xml\" media-overlay=\"ov2\"/>\n"
	"    <item id=\"c1\" href=\"text/ch1.xhtml\" media-type=\"application/xhtml+xml\" media-overlay=\"ov1\"/>\n"
	"    <item id=\"c3\" href=\"text/../text/ch3.xhtml\" media-type=\"application/xhtml+xml\"/>\n"
	"    <item id=\"ov1\" href=\"smil/ch1.smil\" media-type=\"application/smil+xml\"/>\n"
	"    <item id=\"ov2\" href=\"smil/ch2.smil\" media-type=\"application/smil+xml\"/>\n"
	"    <item id=\"pic\" href=\"images/cover.jpg\" media-type=\"image/jpeg\" properties=\"cover-image\"/>\n"
	"    <item id=\"a2\" href=\"audio/ch%202.m4a\" media-type=\"audio/mp4\"/>\n"
	"    <item id=\"a1\" href=\"audio/ch%201.mp3\" media-type=\"audio/mpeg\"/>\n"
	"  </manifest>\n"
	"  <spine>\n"
	"    <itemref idref=\"c1\"/>\n"
	"    <itemref idref=\"c2\"/>\n"
	"    <itemref idref=\"c3\"/>\n"
	"  </spine>\n"
	"</package>\n";

/* Every way SMIL writes a time, nested seqs, a par with no audio */
static const char *overlay1 =
	"<smil xmlns=\"http://www.w3.org/ns/SMIL\" xmlns:epub=\"http://www.idpf.org/2007/ops\" version=\"3.0\">\n"
	" <body>\n"
	"  <seq id=\"s\" epub:textref=\"../text/ch1.xhtml\">\n"
	"   <par id=\"p1\"><text src=\"../text/ch1.xhtml#h\"/>"
	"<audio src=\"../audio/ch%201.mp3\" clipBegin=\"0:00:24.500\" clipEnd=\"00:29.268\"/></par>\n"
	"   <par id=\"p2\"><text src=\"../text/ch1.xhtml#w1\"/>"
	"<audio src=\"../audio/ch%201.mp3\" clipBegin=\"29.268s\" clipEnd=\"29441ms\"/></par>\n"
	"   <seq id=\"inner\">\n"
	"    <par id=\"p3\"><text src=\"../text/ch1.xhtml#w2\"/>"
	"<audio src=\"../audio/ch%201.mp3\" clipBegin=\"29.441\" clipEnd=\"0.5min\"/></par>\n"
	"    <par id=\"p4\"><text src=\"../text/ch1.xhtml#nothing\"/></par>\n"
	"   </seq>\n"
	"   <par id=\"p5\"><text src=\"../text/ch1.xhtml#s2\"/>"
	"<audio src=\"../audio/ch%201.mp3\" clipBegin=\"0.01h\"/></par>\n"
	"   <par id=\"p6\"><audio src=\"../audio/ch%201.mp3\" clipEnd=\"40s\"/>"
	"<text src=\"../text/ch1.xhtml#p2\"/></par>\n"
	"   <par id=\"p7\"><text src=\"../text/ch1.xhtml#gone\"/>"
	"<audio src=\"../audio/ch%201.mp3\" clipBegin=\"40s\" clipEnd=\"41s\"/></par>\n"
	"  </seq>\n"
	" </body>\n"
	"</smil>\n";

static const char *overlay2 =
	"<smil xmlns=\"http://www.w3.org/ns/SMIL\" version=\"3.0\"><body>"
	"<par><text src=\"../text/ch%202.xhtml#x\"/><audio src=\"../audio/ch%201.mp3\" clipBegin=\"1:00\" clipEnd=\"1:02.5\"/></par>"
	"</body></smil>";

/* A heading marked on the h1, words and a sentence on spans, a paragraph on
 * its p, and everything the text has to come through */
static const char *chapter1 =
	"<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
	"<!DOCTYPE html>\n"
	"<html xmlns=\"http://www.w3.org/1999/xhtml\" xmlns:epub=\"http://www.idpf.org/2007/ops\">\n"
	"<head><title>Not text</title><style>p { margin: 0 }</style></head>\n"
	"<body>\n"
	"  <section>\n"
	"  <h1 id=\"h\">Chapter 1.\n     Loomings.</h1>\n"
	"  <p><span id=\"w1\">Call</span> <span id=\"w2\">me</span> <span id=\"w3\">Ishmael.</span>\n"
	"     <span id=\"s2\">Some years ago&#8212;never <em>mind</em> how long&mdash;I thought\n"
	"     I&nbsp;would sail &amp; see.</span></p>\n"
	"  <script>var x = \"<p>not text</p>\";</script>\n"
	"  <!-- <p>not text either</p> -->\n"
	"  <p id=\"p2\">There now is your <![CDATA[insular]]> city,<br/>belted round &#x2014; by wharves.</p>\n"
	"  <blockquote><p>A quote.</p></blockquote>\n"
	"  <div>Loose words in a div.</div>\n"
	"  <p>   </p>\n"
	"  </section>\n"
	"</body>\n"
	"</html>\n";

static const char *chapter1_text =
	"Chapter 1. Loomings.\n"
	"Call me Ishmael. Some years ago\xE2\x80\x94never mind how long\xE2\x80\x94I thought I\xC2\xA0would sail & see.\n"
	"There now is your insular city,\nbelted round \xE2\x80\x94 by wharves.\n"
	"A quote.\n"
	"Loose words in a div.\n";

static void book_parts(part *parts, unsigned char *audio)
{
	part p[] = {
		{ "mimetype", "application/epub+zip", 0, false },
		{ "META-INF/container.xml", container, 0, true },
		{ "OEBPS/content.opf", package, 0, true },
		{ "OEBPS/smil/ch1.smil", overlay1, 0, true },
		{ "OEBPS/smil/ch2.smil", overlay2, 0, false },
		{ "OEBPS/text/ch1.xhtml", chapter1, 0, true },
		{ "OEBPS/text/ch 2.xhtml", "<html><body><p><span id=\"x\">Two.</span></p></body></html>", 0, true },
		{ "OEBPS/text/ch3.xhtml", "<html><body><p>Three.</p></body></html>", 0, true },
		{ "OEBPS/audio/ch 1.mp3", audio, 1000, false },
		{ "OEBPS/images/cover.jpg", "jpeg", 0, false },
	};
	memcpy(parts, p, sizeof p);
}

static void books(void)
{
	unsigned char *audio = noise(1000, 3);
	part parts[10];
	epub_book b;
	epub_pair *pairs = NULL;
	epub_text t;
	int n, i;
	epub *e;

	printf("a book\n");
	book_parts(parts, audio);
	write_zip("book.epub", parts, 10, NULL);
	e = epub_open(path_of("book.epub"));
	CHECK(e != NULL, "the book opens");
	if (!e) { free(audio); return; }

	CHECK(epub_book_read(e, &b), "its package file is found from container.xml");
	CHECK(!strcmp(b.title, "Moby-Dick"), "the first title, its reference undone: \"%s\"", b.title);
	CHECK(!strcmp(b.author, "Herman Melville"), "the first creator, not one in a comment: \"%s\"", b.author);
	CHECK(!strcmp(b.cover, "OEBPS/images/cover.jpg"), "the cover-image, from the package's folder: \"%s\"", b.cover);
	CHECK(b.seconds > 1403.4 && b.seconds < 1403.6, "the book's duration: %.3f", b.seconds);
	CHECK(b.nchapters == 3, "three chapters: %d", b.nchapters);
	if (b.nchapters == 3) {
		CHECK(!strcmp(b.chapters[0].text, "OEBPS/text/ch1.xhtml"), "in the spine's order, not the manifest's: \"%s\"",
		      b.chapters[0].text);
		CHECK(!strcmp(b.chapters[1].text, "OEBPS/text/ch 2.xhtml"), "%%20 is a space: \"%s\"", b.chapters[1].text);
		CHECK(!strcmp(b.chapters[2].text, "OEBPS/text/ch3.xhtml"), "text/../text/ is text/: \"%s\"", b.chapters[2].text);
		CHECK(!strcmp(b.chapters[0].overlay, "OEBPS/smil/ch1.smil"), "a chapter's overlay: \"%s\"", b.chapters[0].overlay);
		CHECK(!b.chapters[2].overlay[0], "a chapter with none: \"%s\"", b.chapters[2].overlay);
		CHECK(b.chapters[0].seconds > 860.4 && b.chapters[0].seconds < 860.6, "its duration, refined to it: %.3f",
		      b.chapters[0].seconds);
		CHECK(b.chapters[1].seconds > 542.9 && b.chapters[1].seconds < 543.1, "H:MM:SS with no fraction: %.3f",
		      b.chapters[1].seconds);
		CHECK(b.chapters[2].seconds == 0, "none given is 0: %.3f", b.chapters[2].seconds);
	}
	CHECK(epub_size(e, "OEBPS/text/ch1.xhtml") == (long long)strlen(chapter1) &&
	      epub_size(e, "OEBPS/text/ch3.xhtml") == (long long)strlen("<html><body><p>Three.</p></body></html>") &&
	      epub_size(e, "OEBPS/text/none.xhtml") == -1,
	      "a part's size once inflated, deflated or stored, and -1 for none");
	CHECK(b.naudio == 2, "two audio files, not the cover or the SMIL: %d", b.naudio);
	if (b.naudio == 2)
		CHECK(!strcmp(b.audio[0], "OEBPS/audio/ch 2.m4a") && !strcmp(b.audio[1], "OEBPS/audio/ch 1.mp3"),
		      "in the manifest's order, from the package's folder: \"%s\", \"%s\"", b.audio[0], b.audio[1]);

	printf("its overlays\n");
	n = b.nchapters ? epub_overlay(e, &b.chapters[0], &pairs) : -1;
	CHECK(n == 6, "six pairs, the one without audio left out, the inner seq flattened: %d", n);
	if (n == 6) {
		static const struct { const char *id; double from, to; } want[] = {
			{ "h", 24.5, 29.268 }, { "w1", 29.268, 29.441 }, { "w2", 29.441, 30 },
			{ "s2", 36, -1 }, { "p2", 0, 40 }, { "gone", 40, 41 },
		};
		for (i = 0; i < 6; i++) {
			CHECK(!strcmp(pairs[i].id, want[i].id), "pair %d is #%s: #%s", i, want[i].id, pairs[i].id);
			CHECK(pairs[i].from > want[i].from - 0.0005 && pairs[i].from < want[i].from + 0.0005 &&
			      pairs[i].to > want[i].to - 0.0005 && pairs[i].to < want[i].to + 0.0005,
			      "pair %d runs %.3f to %.3f: %.3f to %.3f", i, want[i].from, want[i].to,
			      pairs[i].from, pairs[i].to);
			CHECK(!strcmp(pairs[i].text, "OEBPS/text/ch1.xhtml"), "pair %d's text, from the SMIL's folder: \"%s\"",
			      i, pairs[i].text);
			CHECK(!strcmp(pairs[i].audio, "OEBPS/audio/ch 1.mp3"), "pair %d's audio, from the SMIL's folder: \"%s\"",
			      i, pairs[i].audio);
		}
	}
	{
		epub_pair *two = NULL;
		int k = b.nchapters ? epub_overlay(e, &b.chapters[1], &two) : -1;

		CHECK(k == 1 && two[0].from == 60 && two[0].to > 62.49 && two[0].to < 62.51,
		      "M:SS.f, in a stored SMIL: %d", k);
		free(two);
		k = b.nchapters == 3 ? epub_overlay(e, &b.chapters[2], &two) : 0;
		CHECK(k == -1, "a chapter with no overlay: -1, %d", k);
		if (k > 0) free(two);
	}

	printf("its words\n");
	if (n == 6 && epub_text_read(e, &b.chapters[0], pairs, n, &t)) {
		CHECK(!strcmp(t.text, chapter1_text), "the chapter's words:\n%s\n        want:\n%s", t.text, chapter1_text);
		CHECK(t.nparas == 5, "five paragraphs, the empty one dropped: %d", t.nparas);
		if (t.nparas == 5) {
			CHECK(t.paras[0].heading && !t.paras[1].heading, "the h1 is a heading, a p is not");
			CHECK(t.paras[0].from == 0 && t.text[t.paras[0].to] == '\n', "a paragraph's bytes stop at its '\\n'");
		}
		{
			static const char *const piece[] = {
				"Chapter 1. Loomings.", "Call", "me",
				"Some years ago\xE2\x80\x94never mind how long\xE2\x80\x94I thought I\xC2\xA0would sail & see.",
				"There now is your insular city,\nbelted round \xE2\x80\x94 by wharves.", NULL,
			};
			for (i = 0; i < 6; i++) {
				int f = t.marks[i].from, k = t.marks[i].to;

				if (!piece[i]) {
					CHECK(f == -1 && k == -1, "an id the text doesn't have is -1: %d to %d", f, k);
					continue;
				}
				CHECK(f >= 0 && k - f == (int)strlen(piece[i]) && !strncmp(t.text + f, piece[i], k - f),
				      "#%s is \"%s\": %d to %d", pairs[i].id, piece[i], f, k);
			}
		}
		CHECK(t.nitalics == 1 && t.italics[0].to - t.italics[0].from == 4 &&
		      !strncmp(t.text + t.italics[0].from, "mind", 4), "its one <em>, in italics: %d", t.nitalics);
		epub_text_free(&t);
	} else {
		CHECK(0, "the chapter's words are read");
	}
	free(pairs);
	epub_book_free(&b);
	epub_close(e);

	/* An EPUB 2's cover: a meta naming the manifest item */
	{
		static const char *pkg2 =
			"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"2.0\"><metadata>"
			"<dc:title xmlns:dc=\"x\">T</dc:title><meta name=\"cover\" content=\"img\"/></metadata>"
			"<manifest><item id=\"t\" href=\"t.xhtml\" media-type=\"application/xhtml+xml\"/>"
			"<item id=\"img\" href=\"pics/c.png\" media-type=\"image/png\"/></manifest>"
			"<spine><itemref idref=\"t\"/></spine></package>";
		static const char *cont2 =
			"<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>";
		part p[] = {
			{ "META-INF/container.xml", cont2, 0, false },
			{ "content.opf", pkg2, 0, true },
			{ "t.xhtml", "<p>t</p>", 0, false },
		};

		write_zip("two.epub", p, 3, NULL);
		e = epub_open(path_of("two.epub"));
		CHECK(e && epub_book_read(e, &b) && !strcmp(b.cover, "pics/c.png") && b.nchapters == 1 &&
		      !b.author[0], "an EPUB 2's cover, with the package at the top: \"%s\"", e ? b.cover : "");
		CHECK(!e || (b.naudio == 0 && !b.audio), "a book with no audio has none: %d", e ? b.naudio : 0);
		if (e) { epub_book_free(&b); epub_close(e); }
	}
	free(audio);
}


/* ---- italics (#110) ---------------------------------------------------- */

static void italics(void)
{
	static const char *cont =
		"<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>";
	static const char *pkg =
		"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\"><metadata>"
		"<dc:title xmlns:dc=\"x\">I</dc:title></metadata>"
		"<manifest><item id=\"t\" href=\"t.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
		"<spine><itemref idref=\"t\"/></spine></package>";
	static const char *chapter =
		"<html><body>"
		"<p>A <em>word</em> in it.</p>"
		"<p>Mid<i>wor</i>d and <em> spaced </em>out.</p>"
		"<p><i>Across<br/>a break</i></p>"
		"<p><em>Outer <i>inner</i> outer</em> plain.</p>"
		"<div><i><p>One</p><p>Two</p></i></div>"
		"<p><cite>A Book</cite>, cited.</p>"
		"<p><b>Bold</b> and <strong>strong</strong> are not.</p>"
		"<p><i/>An empty tag is not.</p>"
		"<h2><em>Heading</em> words</h2>"
		"<p><i>Left open at the end of a paragraph</p><p>is closed by it.</p>"
		"</body></html>";
	static const char *text =
		"A word in it.\n"
		"Midword and spaced out.\n"
		"Across\na break\n"
		"Outer inner outer plain.\n"
		"One\nTwo\n"
		"A Book, cited.\n"
		"Bold and strong are not.\n"
		"An empty tag is not.\n"
		"Heading words\n"
		"Left open at the end of a paragraph\n"
		"is closed by it.\n";
	static const char *const want[] = {
		"word", "wor", "spaced", "Across", "a break", "Outer inner outer", "One", "Two",
		"A Book", "Heading", "Left open at the end of a paragraph",
	};
	const int nwant = (int)(sizeof want / sizeof want[0]);
	part p[] = {
		{ "META-INF/container.xml", cont, 0, false },
		{ "content.opf", pkg, 0, true },
		{ "t.xhtml", chapter, 0, true },
	};
	epub_book b;
	epub_text t;
	epub *e;
	int i;

	printf("italics\n");
	write_zip("italic.epub", p, 3, NULL);
	e = epub_open(path_of("italic.epub"));
	CHECK(e && epub_book_read(e, &b) && b.nchapters == 1, "the book opens");
	if (!e) return;
	if (b.nchapters == 1 && epub_text_read(e, &b.chapters[0], NULL, 0, &t)) {
		CHECK(!strcmp(t.text, text), "the words as ever:\n%s\n        want:\n%s", t.text, text);
		CHECK(t.nitalics == nwant, "%d italic stretches: %d", nwant, t.nitalics);
		if (t.nitalics != nwant)
			for (i = 0; i < t.nitalics; i++)
				printf("        %d: \"%.*s\"\n", i, t.italics[i].to - t.italics[i].from, t.text + t.italics[i].from);
		for (i = 0; i < t.nitalics && i < nwant; i++) {
			int f = t.italics[i].from, k = t.italics[i].to;

			CHECK(f >= 0 && k - f == (int)strlen(want[i]) && !strncmp(t.text + f, want[i], (size_t)(k - f)),
			      "stretch %d is \"%s\": \"%.*s\"", i, want[i], k - f, f >= 0 ? t.text + f : "");
		}
		for (i = 1; i < t.nitalics; i++)
			CHECK(t.italics[i].from >= t.italics[i - 1].to, "in order, none overlapping: %d", i);
		for (i = 0; i < t.nitalics; i++)
			CHECK(!memchr(t.text + t.italics[i].from, '\n', (size_t)(t.italics[i].to - t.italics[i].from)),
			      "stretch %d crosses no line end", i);
		epub_text_free(&t);
		CHECK(!t.italics && !t.nitalics, "freed with the rest");
	} else {
		CHECK(0, "the chapter's words are read");
	}
	if (b.nchapters) epub_book_free(&b);
	epub_close(e);
}

/* ---- heading groups (#110) ------------------------------------------- */

static void groups(void)
{
	static const char *cont =
		"<container><rootfiles><rootfile full-path=\"content.opf\"/></rootfiles></container>";
	static const char *pkg =
		"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\"><metadata>"
		"<dc:title xmlns:dc=\"x\">G</dc:title></metadata>"
		"<manifest><item id=\"t\" href=\"t.xhtml\" media-type=\"application/xhtml+xml\"/></manifest>"
		"<spine><itemref idref=\"t\"/></spine></package>";
	static const char *chapter =
		"<html><body><section>"
		"<hgroup>\n\t<h2>V</h2>\n\t<p>Dulce <em>Domum</em></p>\n</hgroup>"
		"<p>The sheep ran.</p>"
		"<hgroup><h3>Chapter I.</h3><p>Loomings</p></hgroup>"
		"<hgroup><h2>Book One</h2><p>Part<br/>Two</p></hgroup>"
		"<hgroup><h2>Alone</h2></hgroup>"
		"<header><p>Carol</p></header>"
		"<h2>Plain</h2><p>Words.</p>"
		"</section></body></html>";
	static const char *text =
		"V: Dulce Domum\n"
		"The sheep ran.\n"
		"Chapter I. Loomings\n"
		"Book One: Part\nTwo\n"
		"Alone\n"
		"Carol\n"
		"Plain\n"
		"Words.\n";
	static const bool heading[] = { true, false, true, true, true, false, true, false };
	const int nwant = (int)(sizeof heading / sizeof heading[0]);
	part p[] = {
		{ "META-INF/container.xml", cont, 0, false },
		{ "content.opf", pkg, 0, true },
		{ "t.xhtml", chapter, 0, true },
	};
	epub_book b;
	epub_text t;
	epub *e;
	int i;

	printf("heading groups\n");
	write_zip("group.epub", p, 3, NULL);
	e = epub_open(path_of("group.epub"));
	CHECK(e && epub_book_read(e, &b) && b.nchapters == 1, "the book opens");
	if (!e) return;
	if (b.nchapters == 1 && epub_text_read(e, &b.chapters[0], NULL, 0, &t)) {
		CHECK(!strcmp(t.text, text), "a group's parts joined:\n%s\n        want:\n%s", t.text, text);
		CHECK(t.nparas == nwant, "%d paragraphs: %d", nwant, t.nparas);
		for (i = 0; i < t.nparas && i < nwant; i++)
			CHECK(t.paras[i].heading == heading[i], "paragraph %d \"%.*s\" is %sa heading", i,
			      t.paras[i].to - t.paras[i].from, t.text + t.paras[i].from, heading[i] ? "" : "not ");
		CHECK(t.nitalics == 1 && t.italics[0].to - t.italics[0].from == 5 &&
		      !strncmp(t.text + t.italics[0].from, "Domum", 5), "italics inside a group kept");
		epub_text_free(&t);
	} else {
		CHECK(0, "the chapter's words are read");
	}
	if (b.nchapters) epub_book_free(&b);
	epub_close(e);
}

/* ---- damaged books ---------------------------------------------------- */

static void damaged(void)
{
	part parts[10];
	unsigned char *audio = noise(1000, 3);
	epub_book b;
	size_t len;
	buf z;
	epub *e;

	printf("damaged books\n");
	write_file("text.epub", "just some text, not a zip at all", 33);
	CHECK(!epub_open(path_of("text.epub")), "not a zip: NULL");
	write_file("empty.epub", "", 0);
	CHECK(!epub_open(path_of("empty.epub")), "an empty file: NULL");
	CHECK(!epub_open(path_of("missing.epub")), "no file: NULL");

	book_parts(parts, audio);
	zip(&z, parts, 10, NULL);

	write_file("half.epub", z.b, z.n / 2);
	CHECK(!epub_open(path_of("half.epub")), "cut in half, no end record: NULL");

	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		set32(&c, eocd_at + 12, (unsigned long)(z.n * 4));
		write_file("bigdir.epub", c.b, c.n);
		CHECK(!epub_open(path_of("bigdir.epub")), "a directory longer than the file: NULL");
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		set32(&c, eocd_at + 16, 0xFFFFFFFFul);
		write_file("zip64.epub", c.b, c.n);
		CHECK(!epub_open(path_of("zip64.epub")), "a zip64 marker: NULL");
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		set32(&c, central_at[5] + 20, 0x7FFFFFF0ul);   /* the chapter's packed size */
		write_file("runs.epub", c.b, c.n);
		e = epub_open(path_of("runs.epub"));
		CHECK(e && !epub_read(e, "OEBPS/text/ch1.xhtml", &len), "a part running past the end: NULL");
		CHECK(e && epub_read(e, "mimetype", &len) != NULL, "and the rest of the book still reads");
		if (e) epub_close(e);
		free(c.b);
	}
	{
		buf c = { 0 };
		long long at, size;
		bool stored;

		put(&c, z.b, z.n);
		/* just past the end: under EPUB_PART_MAX, so only the file's end stops it */
		set32(&c, central_at[8] + 20, (unsigned long)(z.n - data_at[8] + 100));
		set32(&c, central_at[8] + 24, (unsigned long)(z.n - data_at[8] + 100));
		write_file("past.epub", c.b, c.n);
		e = epub_open(path_of("past.epub"));
		CHECK(e && !epub_where(e, "OEBPS/audio/ch 1.mp3", &at, &size, &stored), "a file just past the end has no place");
		CHECK(e && !epub_read(e, "OEBPS/audio/ch 1.mp3", &len), "and doesn't read");
		if (e) epub_close(e);
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		c.b[data_at[4] + 20] ^= 1;                     /* one bit of the stored SMIL */
		write_file("crctext.epub", c.b, c.n);
		e = epub_open(path_of("crctext.epub"));
		CHECK(e && !epub_read(e, "OEBPS/smil/ch2.smil", &len), "a stored part whose CRC does not match: NULL");
		if (e) epub_close(e);
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		set32(&c, central_at[5] + 24, 5u << 20);       /* the chapter, said to be 5 MB */
		write_file("huge.epub", c.b, c.n);
		e = epub_open(path_of("huge.epub"));
		CHECK(e && !epub_read(e, "OEBPS/text/ch1.xhtml", &len), "a part said to be over EPUB_PART_MAX: NULL");
		if (e) epub_close(e);
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		c.b[data_at[5] + 3] ^= 0x55;                   /* the chapter's compressed bytes */
		c.b[data_at[5] + 4] ^= 0xAA;
		write_file("bad.epub", c.b, c.n);
		e = epub_open(path_of("bad.epub"));
		CHECK(e && !epub_read(e, "OEBPS/text/ch1.xhtml", &len), "bad compressed data: NULL");
		if (e) epub_close(e);
		free(c.b);
	}
	{
		buf c = { 0 };

		put(&c, z.b, z.n);
		c.b[data_at[8] + 10] ^= 1;                     /* one bit of the stored audio */
		write_file("crc.epub", c.b, c.n);
		e = epub_open(path_of("crc.epub"));
		CHECK(e && !epub_extract(e, "OEBPS/audio/ch 1.mp3", path_of("crc.mp3")) &&
		      access(path_of("crc.mp3"), F_OK) != 0, "a CRC that does not match copies out nothing");
		if (e) epub_close(e);
		free(c.b);
	}
	free(z.b);

	/* No container.xml; one naming a package that isn't there */
	{
		part p[] = { { "mimetype", "application/epub+zip", 0, false } };
		part q[] = { { "META-INF/container.xml", container, 0, false } };

		write_zip("nocont.epub", p, 1, NULL);
		e = epub_open(path_of("nocont.epub"));
		CHECK(e && !epub_book_read(e, &b), "no container.xml: false");
		if (e) { epub_book_free(&b); epub_close(e); }
		write_zip("nopkg.epub", q, 1, NULL);
		e = epub_open(path_of("nopkg.epub"));
		CHECK(e && !epub_book_read(e, &b), "no package file: false");
		if (e) { epub_book_free(&b); epub_close(e); }
	}
	free(audio);
}

int main(int argc, char **argv)
{
	char cmd[300];

	snprintf(root, sizeof root, "/tmp/epub-check.XXXXXX");
	if (!mkdtemp(root)) { perror("mkdtemp"); return 1; }

	printf("epub: a read-along book's chapters, timings and words\n");
	zips();
	books();
	italics();
	groups();
	damaged();

	/* A real book too, when one is named: make check-epub EPUB=path */
	if (argc > 1) {
		epub *e = epub_open(argv[1]);
		epub_book b;

		printf("%s\n", argv[1]);
		CHECK(e && epub_book_read(e, &b), "it opens and its package reads");
		if (e && b.nchapters) {
			int i, total = 0, found = 0;

			for (i = 0; i < b.nchapters; i++) {
				epub_pair *pairs;
				epub_text t;
				int n = epub_overlay(e, &b.chapters[i], &pairs), k;

				if (n <= 0) continue;
				if (epub_text_read(e, &b.chapters[i], pairs, n, &t)) {
					for (k = 0; k < n; k++) found += t.marks[k].from >= 0;
					epub_text_free(&t);
				}
				total += n;
				free(pairs);
			}
			printf("  \"%s\" by %s: %d chapters, %d pairs, %d found in the text\n",
			       b.title, b.author, b.nchapters, total, found);
			CHECK(total > 0 && found == total, "every pair's piece is in its text");
			epub_book_free(&b);
		}
		if (e) epub_close(e);
	}

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
