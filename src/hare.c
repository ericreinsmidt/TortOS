/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See hare.h for what this is and what the PIN is worth. */
#include <ctype.h>
#include <dirent.h>
#include <stdarg.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>

#include <sys/stat.h>
#include <sys/statvfs.h>
#include <time.h>

#include "hare.h"
#include "muselib.h"
#include "tags.h"
#include "xfer.h"

#define PIN_LEN        4
#define TOKEN_LEN     32           /* hex characters */
#define MAX_SESSIONS   4           /* a phone and a laptop, with room spare */
#define MAX_TRIES      5
#define LOCKOUT_MS 30000u

/* One page of listing. The whole folder has to fit in one reply, because
 * there is no paging in the client. 256 KB was too small (Reddit,
 * 2026-11-13): a game with a cover takes about 180 bytes, so a full SNES set
 * of 3,500 games with covers is about 640 KB, and the Music folder's artist
 * with four album covers about 290. 2 MB holds about 11,000 such games or
 * 7,000 such artists. Linux only commits the pages written, so a small
 * folder's listing costs a few KB of it, not 2 MB. */
#define JSON_MAX (2 * 1024 * 1024)

/* Its own clock, for the same reason httpd.c has one: the lockout is about
 * wall time and has nothing to do with frames. */
static unsigned now_ms(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_MONOTONIC, &ts);
	return (unsigned)(ts.tv_sec * 1000u + (unsigned)(ts.tv_nsec / 1000000));
}

static char     g_web[XFER_PATH_MAX];
static const char *g_page = "index.html";   /* what "/" serves: hare_set_page */
static char     g_pin[PIN_LEN + 1];
static char     g_token[MAX_SESSIONS][TOKEN_LEN + 1];
static int      g_ntoken;
static int      g_tries;
static unsigned g_locked_until;
static int      g_uploads;
static bool     g_shelf_changed;  /* something the shelf would show has moved */
static char     g_last[128];
static bool   (*g_pack_logs)(char *path, size_t pn, char *name, size_t nn);
static void   (*g_before_delete)(const char *abs);
static void   (*g_after_rename)(const char *from, const char *to, bool tidied);
static char  *(*g_art_wanted)(size_t *len, char *why, size_t wn);
static hare_art_fn g_art_match, g_art_crc, g_art_nointro;
static void   (*g_after_write)(const char *abs);
static char  *(*g_albums_wanted)(size_t *len, char *why, size_t wn);
static char  *(*g_albums_pick)(int id, const char *json, size_t n,
                               size_t *len, char *why, size_t wn);
/* What a request has put on the screen, so on_end knows it has more to say. */
enum { TAG_SENDING = 1, TAG_RECEIVING = 2, TAG_UPDATE = 3 };

static bool room_for(const char *path, long want);   /* below */

/* Updating over Down To The Wire: hare_set_update. */
static char   g_up_dir[XFER_PATH_MAX];
static char   g_up_version[24], g_up_device[24];
static void (*g_up_received)(const update_release *offer);
static char   g_up_state[16] = "idle", g_up_why[128];

/* A MusicBrainz search reply, as the page passes it on: 25 releases is tens
 * of kilobytes. */
#define PICK_TMP "/tmp/tortos-albumpick"
#define PICK_MAX (2L * 1024 * 1024)

/* A collection's names, as the page sends them for /api/art/match. NES's box
 * art is 13,439 names, about 600 KB; this is room for a much bigger one. */
#define ART_NAMES_TMP "/tmp/tortos-artnames"
#define ART_NAMES_MAX (8L * 1024 * 1024)
static unsigned long g_in, g_out;

/* ---- randomness ------------------------------------------------------ */

/* /dev/urandom or nothing.
 *
 * Not rand(): the PIN is the only thing standing between a stranger on the
 * same network and this device's filesystem, and a PIN seeded from the clock
 * is one a person can work out from when the screen was opened. If urandom
 * cannot be read, the feature refuses to start rather than falling back to
 * something weaker - a lock that is sometimes not a lock is worse than an
 * obvious failure to open the door. */
static bool rand_bytes(void *out, size_t n)
{
	FILE *f = fopen("/dev/urandom", "rb");
	size_t got;

	if (!f) return false;
	got = fread(out, 1, n, f);
	fclose(f);
	return got == n;
}

static bool make_pin(void)
{
	unsigned char b[PIN_LEN];
	int i;

	if (!rand_bytes(b, sizeof b)) return false;
	/* Modulo 10 on a uniform byte is very slightly biased toward the low
	 * digits - 256 is not a multiple of 10. At four digits against a lockout
	 * of five tries that is not a distinction anybody can use, and the
	 * rejection loop it would take to remove costs more clarity than it buys.
	 * Written down so the next reader does not have to work out whether it
	 * was noticed. */
	for (i = 0; i < PIN_LEN; i++) g_pin[i] = (char)('0' + b[i] % 10);
	g_pin[PIN_LEN] = '\0';
	return true;
}

static bool make_token(char *out)
{
	static const char hex[] = "0123456789abcdef";
	unsigned char b[TOKEN_LEN / 2];
	int i;

	if (!rand_bytes(b, sizeof b)) return false;
	for (i = 0; i < (int)sizeof b; i++) {
		out[i * 2]     = hex[b[i] >> 4];
		out[i * 2 + 1] = hex[b[i] & 15];
	}
	out[TOKEN_LEN] = '\0';
	return true;
}

/* Length-independent compare, so the time this takes says nothing about how
 * much of the secret was right. Four digits and a lockout make that close to
 * theater, but it is four lines and the token it also guards is not four
 * digits. */
static bool secret_eq(const char *a, const char *b, size_t n)
{
	unsigned char diff = 0;
	size_t i;

	for (i = 0; i < n; i++) diff |= (unsigned char)(a[i] ^ b[i]);
	return diff == 0;
}

/* ---- sessions --------------------------------------------------------- */

static bool session_valid(const httpd_req *r)
{
	const char *c = httpd_header(r, "Cookie");
	const char *p;
	int i;

	if (!c) return false;
	p = strstr(c, "hare=");
	if (!p) return false;
	p += 5;
	if (strlen(p) < TOKEN_LEN) return false;
	for (i = 0; i < g_ntoken; i++)
		if (secret_eq(p, g_token[i], TOKEN_LEN)) return true;
	return false;
}

/* ---- small writers ---------------------------------------------------- */

typedef struct { char *p; size_t used, cap; bool over; } jbuf;

/* Literals go through this, so the LENGTH IS THE COMPILER'S PROBLEM.
 *
 * Every one of these was hand-counted first, and one of them was wrong:
 * `{"path":"","entries":[` is 22 characters and was written as 21, which cut
 * off the opening bracket and emitted `"entries":{`. The browser's parser said
 * "Expected double-quoted property name at position 71", which is a true and
 * completely unhelpful description of a missing bracket sixty characters
 * earlier. Nothing in C requires a human to count a string literal. */
/* The "" in front makes anything but a literal a compile error: given an
 * expression, sizeof measures a pointer, which is how an artist's covers went
 * out as seven bytes of garbage on 2026-10-05. */
#define JLIT(j, s) jput((j), "" s, sizeof (s) - 1)

static void jput(jbuf *j, const char *s, size_t n)
{
	if (j->over || j->used + n >= j->cap) { j->over = true; return; }
	memcpy(j->p + j->used, s, n);
	j->used += n;
}

static void jstr(jbuf *j, const char *s)
{
	JLIT(j, "\"");
	for (; *s; s++) {
		unsigned char c = (unsigned char)*s;

		/* Only what JSON requires. Everything else, including the UTF-8 that
		 * a filename on this card is, goes through untouched - re-encoding it
		 * would be inventing an opinion about text that nothing here has. */
		if (c == '"' || c == '\\') { JLIT(j, "\\"); jput(j, (char *)&c, 1); }
		else if (c == '\n') JLIT(j, "\\n");
		else if (c == '\r') JLIT(j, "\\r");
		else if (c == '\t') JLIT(j, "\\t");
		else if (c < 0x20) {
			char esc[7];
			snprintf(esc, sizeof esc, "\\u%04x", c);
			jput(j, esc, 6);
		} else jput(j, (char *)&c, 1);
	}
	JLIT(j, "\"");
}

static void jfmt(jbuf *j, const char *fmt, ...)
{
	char tmp[256];
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(tmp, sizeof tmp, fmt, ap);
	va_end(ap);
	if (n > 0) jput(j, tmp, (size_t)n < sizeof tmp ? (size_t)n : sizeof tmp - 1);
}

static const char *mime_for(const char *path)
{
	const char *dot = strrchr(path, '.');

	if (!dot) return "application/octet-stream";
	if (!strcasecmp(dot, ".html")) return "text/html; charset=utf-8";
	if (!strcasecmp(dot, ".css"))  return "text/css; charset=utf-8";
	if (!strcasecmp(dot, ".js"))   return "text/javascript; charset=utf-8";
	if (!strcasecmp(dot, ".json")) return "application/json";
	if (!strcasecmp(dot, ".png"))  return "image/png";
	/* The mark is an SVG, and X-Content-Type-Options: nosniff means a browser
	 * will NOT guess when this table does not know an extension - it refuses
	 * to render it at all. Which is the right behavior and exactly why the
	 * header is set; it also means a missing row here is a broken image
	 * rather than a slightly wrong one. */
	if (!strcasecmp(dot, ".svg"))  return "image/svg+xml";
	if (!strcasecmp(dot, ".jpg") || !strcasecmp(dot, ".jpeg")) return "image/jpeg";
	if (!strcasecmp(dot, ".ttf"))  return "font/ttf";
	/* A ROM is a download, not something a browser should try to render. */
	return "application/octet-stream";
}

/* ---- the routes ------------------------------------------------------- */

static void note(const char *fmt, ...)
{
	va_list ap;

	va_start(ap, fmt);
	vsnprintf(g_last, sizeof g_last, fmt, ap);
	va_end(ap);
}

/* Did that write land somewhere the shelf reads?
 *
 * Only the ROM, Music, Audiobooks and Books roots count; Muse and Lore are
 * shelves too. A save state, a BIOS image or a renamed folder under Saves
 * changes nothing the launcher displays, and making those trigger a rescan
 * would mean pulling a hundred games off the card to react to a file nobody
 * is looking at. Prefix match on the resolved absolute path, so it is asking
 * about where the bytes actually went rather than what the URL said.
 */
static void note_write(const char *abs)
{
	int i;

	for (i = 0; i < xfer_root_count(); i++) {
		const xfer_root *rt = xfer_root_at(i);
		size_t n;

		if (strcmp(rt->name, "roms") != 0 && strcmp(rt->name, "music") != 0 &&
		    strcmp(rt->name, "books") != 0 && strcmp(rt->name, "reading") != 0)
			continue;
		n = strlen(rt->path);
		if (!strncmp(abs, rt->path, n) && (abs[n] == '/' || abs[n] == '\0'))
			g_shelf_changed = true;
	}
}

bool hare_shelf_changed(void) { return g_shelf_changed; }

void hare_set_logs(bool (*pack)(char *path, size_t pn, char *name, size_t nn))
{
	g_pack_logs = pack;
}

void hare_set_before_delete(void (*fn)(const char *abs)) { g_before_delete = fn; }
void hare_set_after_rename(void (*fn)(const char *from, const char *to, bool tidied))
{
	g_after_rename = fn;
}

/* ---- Tidy names --------------------------------------------------------
 *
 * A music or audiobook folder's names made right on the card, its tracks'
 * and its own. GET lists what would change and POST changes it. A name that
 * would land on one already there, or on another track's new one, is skipped
 * and never overwritten. Files first, the folder last, and the launcher told
 * of each rename to move what it keeps under the old name.
 *
 * In Music the names come from the tracks' tags, which keep what a file name
 * throws away ("02 - I've Lost My Baby.mp3", not "02-fleetwood_mac-ive_lost
 * _my_baby-mhq.mp3"), and the folder is its album's. An album on more than
 * one disc has the disc in each name, "2-01 - Title.mp3", and tracks in a
 * disc's own folder ("Disc 1", "CD2") come up into the album's: Muse reads an
 * album's tracks and no folder inside it, so in a folder of their own they
 * were an album called "Disc 1". What isn't music goes too: playlists,
 * release and download notes, and photos of a disc or its rip log
 * (tidy_junk), so an album's folder is its tracks, its cover as cover.jpg,
 * and any booklet or scans; and so does a book's, its cover the one Lore
 * finds by its name. A track with no title in its tags goes by the shelf's
 * own rules for names (muselib's ml_tidy_file and ml_tidy_folder); a book,
 * whose tags name the book rather than its files, is named as Lore names it,
 * its files after it in the order they play (tidy_book).
 *
 * A folder is tidied whole or not at all: one with more than TIDY_MAX tracks
 * is refused, since half a book renamed plays out of order. For the same
 * reason the tracks keep their names when new ones would change the order a
 * folder plays in by name (tidy_reorders), as a book always does. */
#define TIDY_MAX   2000
#define TIDY_ITEMS (TIDY_MAX + 82)      /* every track, 64 removals, 16 empty folders, the cover, the folder */
#define TIDY_TOO_MANY (-2)
typedef struct {
	/* inside the folder: "Disc 2/" in front for a track in a disc's own */
	char from[XFER_NAME_MAX + 16], to[XFER_NAME_MAX + 16];
	bool folder, skip, remove;      /* `remove`: not music, and goes; `to` empty */
} tidy_item;

/* The music or audiobooks root a folder is inside, and not the root itself */
static const xfer_root *tidy_root(const char *abs)
{
	int i;

	for (i = 0; i < xfer_root_count(); i++) {
		const xfer_root *rt = xfer_root_at(i);
		size_t n = strlen(rt->path);

		if (strcmp(rt->name, "music") && strcmp(rt->name, "books")) continue;
		if (!strncmp(abs, rt->path, n) && abs[n] == '/' && abs[n + 1]) return rt;
	}
	return NULL;
}

/* Something inside Books, Lore's books to read, and not the root itself */
static bool in_books(const char *abs)
{
	int i;

	for (i = 0; i < xfer_root_count(); i++) {
		const xfer_root *rt = xfer_root_at(i);
		size_t n = strlen(rt->path);

		if (strcmp(rt->name, "reading")) continue;
		if (!strncmp(abs, rt->path, n) && abs[n] == '/' && abs[n + 1]) return true;
	}
	return false;
}

static int tidy_by_from(const void *a, const void *b)
{
	return strcmp(((const tidy_item *)a)->from, ((const tidy_item *)b)->from);
}

/* A disc's own folder inside an album, "Disc 2", "Disk 2", "CD2", "CD 2": its
 * number, 0 for any other folder */
static int disc_folder(const char *name)
{
	static const char *const words[] = { "Disc", "Disk", "CD" };
	size_t k;

	for (k = 0; k < sizeof words / sizeof words[0]; k++) {
		size_t w = strlen(words[k]);
		const char *p = name + w;
		char *end;
		long d;

		if (strncasecmp(name, words[k], w)) continue;
		while (*p == ' ') p++;
		d = strtol(p, &end, 10);
		if (end != p && !*end && d > 0 && d < 100) return (int)d;
	}
	return 0;
}

/* The number a file's name starts with, as a track: "07-..." is 7, and three
 * digits are a disc and a track, "203-..." disc 2's third. 0 for none. */
static int name_number(const char *name, int *disc)
{
	int k = 0, v = 0;

	while (isdigit((unsigned char)name[k])) v = v * 10 + (name[k++] - '0');
	if (!k || k > 3 || !name[k]) return 0;
	if (k == 3 && name[0] != '0') { if (disc) *disc = name[0] - '0'; return v % 100; }
	return v;
}

static bool ext_in(const char *name, const char *const *list, size_t n)
{
	const char *dot = strrchr(name, '.');
	size_t k;

	if (!dot) return false;
	for (k = 0; k < n; k++)
		if (!strcasecmp(dot + 1, list[k])) return true;
	return false;
}

static bool is_picture(const char *name)
{
	static const char *const pics[] = { "jpg", "jpeg", "png", "gif", "bmp", "webp" };

	return ext_in(name, pics, sizeof pics / sizeof pics[0]);
}

/* A file in an album's folder that isn't music and nobody keeps: a playlist,
 * a release's or a download's notes and checksums and the web pages that come
 * with them, or a photo of the disc or of its rip log ("proof", "tracklist",
 * "log" as a word of its name). A booklet, a scan or a cover is kept, and so
 * is anything else. */
static bool tidy_junk(const char *name)
{
	static const char *const exts[] = { "nfo", "m3u", "m3u8", "pls", "sfv", "srr", "srs", "nzb",
	                                    "par2", "md5", "sha1", "accurip", "url", "log", "htm", "html" };
	const char *p;

	if (ext_in(name, exts, sizeof exts / sizeof exts[0])) return true;
	if (!is_picture(name)) return false;
	if (strcasestr(name, "proof") || strcasestr(name, "tracklist")) return true;
	for (p = name; (p = strcasestr(p, "log")); p += 3)
		if (p > name && strchr("-_. ", p[-1]) && p[3] && strchr("-_. ", p[3])) return true;
	return false;
}

/* Letters and digits alone, in small letters, for telling a picture named
 * after its album or folder: "janes addiction-the great escape artist.jpg" */
static void squash(const char *s, char *out, size_t n)
{
	size_t k = 0;

	for (; *s && k + 1 < n; s++)
		if (isalnum((unsigned char)*s)) out[k++] = (char)tolower((unsigned char)*s);
	out[k] = '\0';
}

/* A track found for the plan: where it is in the folder, and what its tags
 * say about it */
typedef struct {
	char rel[XFER_NAME_MAX + 16];
	int  in_disc, disc, track;
	char title[128], album[128];
	bool tagged;
	int  tag_disc, tag_track;       /* the tags' own, for the order Muse plays in */
} tidy_track;

/* The order a folder's tracks play in by name, Muse's and Lore's: by their
 * names, capitals aside (muselib's cmp_name) */
static const char *const *g_order_names;

static int by_order_name(const void *a, const void *b)
{
	const char *x = g_order_names[*(const int *)a], *y = g_order_names[*(const int *)b];
	int c = strcasecmp(x, y);

	return c ? c : strcmp(x, y);
}

/* Whether a folder plays by its names: a book always does, and an album
 * unless every track's tags number it with no two the same, as muselib's
 * ml_tag_order has it, a track with no disc on the first */
static bool plays_by_name(const tidy_track *tr, int nt, bool music)
{
	int i, k;

	if (!music) return true;
	for (i = 0; i < nt; i++) {
		if (!tr[i].tagged || tr[i].tag_track <= 0) return true;
		for (k = 0; k < i; k++)
			if (tr[k].tag_track == tr[i].tag_track &&
			    (tr[k].tag_disc ? tr[k].tag_disc : 1) == (tr[i].tag_disc ? tr[i].tag_disc : 1))
				return true;
	}
	return false;
}

/* Whether the renames in `it` (the tracks' own, sorted by `from`) would put
 * the tracks in the folder itself in another order by name: "D01-22" first
 * before, after "D01 01" once dots are spaces. A track in a disc's own folder
 * isn't in the folder's order yet, and a skipped rename keeps its name. */
static bool tidy_reorders(const tidy_item *it, int n, const tidy_track *tr, int nt)
{
	static const char *was[TIDY_MAX], *now[TIDY_MAX];
	static int a[TIDY_MAX], b[TIDY_MAX];
	int i, m = 0;

	for (i = 0; i < nt; i++) {
		tidy_item key;
		const tidy_item *hit;

		if (strchr(tr[i].rel, '/')) continue;
		memcpy(key.from, tr[i].rel, sizeof key.from);       /* the same size */
		hit = bsearch(&key, it, (size_t)n, sizeof *it, tidy_by_from);
		was[m] = tr[i].rel;
		now[m] = hit && !hit->skip ? hit->to : tr[i].rel;
		a[m] = b[m] = m;
		m++;
	}
	g_order_names = was;
	qsort(a, (size_t)m, sizeof *a, by_order_name);
	g_order_names = now;
	qsort(b, (size_t)m, sizeof *b, by_order_name);
	for (i = 0; i < m; i++)
		if (a[i] != b[i]) return true;
	return false;
}

/* Who a folder of tracks is by, as Muse files an album under its artist
 * (src/muse/tags.h): the album artist when the tracks that carry one all
 * agree; failing that, the artist when every track has one and they agree.
 * False with no clear answer, or no tracks. */
static bool tidy_folder_artist(const char *dir, char *out, size_t n)
{
	char path[XFER_PATH_MAX + 32], album_artist[128] = "", artist[128] = "";
	bool album_artists_agree = true, artists_agree = true;
	struct dirent *e;
	file_tags t;
	DIR *d;
	int tracks = 0;

	if (!(d = opendir(dir))) return false;
	while ((e = readdir(d)) && tracks < TIDY_MAX) {
		if (e->d_name[0] == '.' || !ml_is_audio(e->d_name) ||
		    snprintf(path, sizeof path, "%s/%s", dir, e->d_name) >= (int)sizeof path)
			continue;
		tracks++;
		if (!tags_read(path, &t)) memset(&t, 0, sizeof t);
		if (t.album_artist[0]) {
			if (!album_artist[0]) snprintf(album_artist, sizeof album_artist, "%s", t.album_artist);
			else if (strcmp(album_artist, t.album_artist)) album_artists_agree = false;
		}
		if (!t.artist[0]) artists_agree = false;
		else if (!artist[0]) snprintf(artist, sizeof artist, "%s", t.artist);
		else if (strcmp(artist, t.artist)) artists_agree = false;
	}
	closedir(d);
	if (album_artist[0] && album_artists_agree) return ml_safe_name(album_artist, out, n);
	if (tracks && artist[0] && artists_agree) return ml_safe_name(artist, out, n);
	return false;
}

/* An artist's folder, Music/<artist> with albums in it, named for the artist
 * every album in it is by. `to` left empty when they don't all say the same,
 * one says nothing, or the name would not change: the shelf's rules for an
 * album would make "Ramones-Rocket To Russia" of one named for a download. */
static void tidy_artist_folder(const char *abs, const char *base, char *to, size_t n)
{
	char path[XFER_PATH_MAX + 32], who[XFER_NAME_MAX + 1], name[XFER_NAME_MAX + 1] = "";
	struct dirent *e;
	struct stat st;
	DIR *d;
	int albums = 0;

	to[0] = '\0';
	if (!(d = opendir(abs))) return;
	while ((e = readdir(d)) && albums < 64) {
		if (e->d_name[0] == '.' || snprintf(path, sizeof path, "%s/%s", abs, e->d_name) >= (int)sizeof path ||
		    stat(path, &st) != 0 || !S_ISDIR(st.st_mode))
			continue;
		if (!tidy_folder_artist(path, who, sizeof who)) { name[0] = '\0'; albums = -1; break; }
		if (!albums++) snprintf(name, sizeof name, "%s", who);
		else if (strcmp(name, who)) { name[0] = '\0'; albums = -1; break; }
	}
	closedir(d);
	if (albums > 0 && name[0] && strcmp(name, base) && xfer_name_ok(name)) snprintf(to, n, "%s", name);
}

/* A book's names as Lore names the book. Its folder: "Author - Title", or
 * "Title" in an author's folder, with a series and the book's number kept
 * from the old name between them ("Stephen King - The Dark Tower, Bk 1 - The
 * Gunslinger"), `to` left empty when the name would not change. Its title,
 * for its files' names, in `title`. From the first file's tags, as Lore reads
 * them, and from the folder's name with its dots and underscores gone where
 * they have none. */
static void tidy_book(const char *abs, const char *base, const char *author_folder,
                      const tidy_track *tr, int nt, char *title, size_t tn, char *to, size_t n)
{
	char path[XFER_PATH_MAX + 32], clean[XFER_NAME_MAX + 1], series[128], name[XFER_NAME_MAX * 2];
	const char *first = NULL;
	ml_book_names bn;
	file_tags t;
	bool tagged;
	int i;

	to[0] = title[0] = '\0';
	for (i = 0; i < nt; i++)
		if (!strchr(tr[i].rel, '/') && (!first || strcasecmp(tr[i].rel, first) < 0)) first = tr[i].rel;
	if (!first) return;
	tagged = snprintf(path, sizeof path, "%s/%s", abs, first) < (int)sizeof path &&
	         tags_read(path, &t) && (t.album[0] || t.artist[0] || t.album_artist[0]);
	if (!ml_tidy_folder(base, NULL, clean, sizeof clean)) snprintf(clean, sizeof clean, "%s", base);
	ml_book_name(clean, author_folder[0] ? author_folder : NULL, tagged ? &t : NULL, nt, &bn);
	if (!ml_book_series(base, series, sizeof series) && !ml_book_series(clean, series, sizeof series))
		series[0] = '\0';
	snprintf(name, sizeof name, "%s%s%s%s%s", author_folder[0] || !bn.author[0] ? "" : bn.author,
	         author_folder[0] || !bn.author[0] ? "" : " - ", series, series[0] ? " - " : "", bn.title);
	if (!ml_safe_name(name, to, n) || !strcmp(to, base) || !xfer_name_ok(to)) to[0] = '\0';
	if (!ml_safe_name(bn.title, title, tn)) title[0] = '\0';
}

/* What Tidy names would do to the folder at `abs`, or -1 when it can't be
 * read and TIDY_TOO_MANY past TIDY_MAX tracks; `tracks`, how many it found
 * to name, and `folders`, how many folders are in it, so the page can say
 * there is no music, or that it is in the albums inside, rather than that the
 * names are tidy; `kept`, that the tracks keep their names for their order */
static int tidy_plan(const char *abs, const xfer_root *rt, tidy_item *it, int max, int *tracks,
                     int *folders, bool *kept)
{
	static tidy_track tr[TIDY_MAX];
	static const char *loose[TIDY_MAX];
	static int order[TIDY_MAX], place[TIDY_MAX];
	char book[XFER_NAME_MAX + 1] = "", book_folder[XFER_NAME_MAX + 16] = "";
	int width = 2;
	static char other[64][XFER_NAME_MAX + 16], empty[16][XFER_NAME_MAX + 1];
	const char *base = strrchr(abs, '/') + 1;
	size_t plen = (size_t)(base - 1 - abs);
	bool music = !strcmp(rt->name, "music");
	char path[XFER_PATH_MAX + 32], artist[XFER_NAME_MAX + 1] = "", sub[16][XFER_NAME_MAX + 1];
	struct stat st, sf;
	struct dirent *e;
	size_t shared;
	DIR *d;
	int n = 0, nt = 0, nsub = 0, nloose = 0, ndirs = 0, nother = 0, nempty = 0, i, k, discs[100] = { 0 }, ndiscs = 0;
	char album[XFER_NAME_MAX + 1] = "";

	*tracks = 0;
	*folders = 0;
	*kept = false;
	if (max > TIDY_ITEMS) max = TIDY_ITEMS;
	if (!(d = opendir(abs))) return -1;
	/* The tracks, and in Music a disc's own folders inside the album and the
	 * files that aren't music */
	while ((e = readdir(d))) {
		if (e->d_name[0] == '.') continue;
		if (ml_is_audio(e->d_name)) {
			if (nt == TIDY_MAX) { closedir(d); return TIDY_TOO_MANY; }
			memset(&tr[nt], 0, sizeof tr[nt]);
			snprintf(tr[nt].rel, sizeof tr[nt].rel, "%s", e->d_name);
			nt++;
		} else if (snprintf(path, sizeof path, "%s/%s", abs, e->d_name) < (int)sizeof path &&
		           stat(path, &st) == 0 && S_ISDIR(st.st_mode)) {
			DIR *inner;
			struct dirent *ie;
			bool bare = true;

			ndirs++;
			if (music && nsub < 16 && disc_folder(e->d_name))
				snprintf(sub[nsub++], sizeof sub[0], "%s", e->d_name);
			/* A folder with nothing at all in it, a hidden file included */
			if (nempty < 16 && (inner = opendir(path))) {
				while (bare && (ie = readdir(inner)))
					if (strcmp(ie->d_name, ".") && strcmp(ie->d_name, "..")) bare = false;
				closedir(inner);
				if (bare) snprintf(empty[nempty++], sizeof empty[0], "%s", e->d_name);
			}
		} else if (nother < 64) {
			snprintf(other[nother++], sizeof other[0], "%s", e->d_name);
		}
	}
	closedir(d);
	/* No music in it and no folder that could hold some, like a download
	 * that never finished: nothing to tidy, the folder's name included */
	*folders = ndirs;
	if (!nt && !ndirs) return 0;
	for (k = 0; k < nsub; k++) {
		if (snprintf(path, sizeof path, "%s/%s", abs, sub[k]) >= (int)sizeof path ||
		    !(d = opendir(path)))
			continue;
		while ((e = readdir(d))) {
			if (e->d_name[0] == '.') continue;
			if (!ml_is_audio(e->d_name)) {
				/* what isn't music in a disc's folder, so it can empty */
				if (nother < 64 && tidy_junk(e->d_name) &&
				    snprintf(other[nother], sizeof other[0], "%s/%s", sub[k], e->d_name) <
				    (int)sizeof other[0])
					nother++;
				continue;
			}
			if (nt == TIDY_MAX) { closedir(d); return TIDY_TOO_MANY; }
			memset(&tr[nt], 0, sizeof tr[nt]);
			if (snprintf(tr[nt].rel, sizeof tr[nt].rel, "%s/%s", sub[k], e->d_name) >=
			    (int)sizeof tr[nt].rel)
				continue;
			tr[nt].in_disc = disc_folder(sub[k]);
			nt++;
		}
		closedir(d);
	}
	*tracks = nt;
	/* Their tags, in Music; the number and disc in a name where tags have none */
	for (i = 0; i < nt; i++) {
		const char *file = strrchr(tr[i].rel, '/') ? strrchr(tr[i].rel, '/') + 1 : tr[i].rel;
		int disc = 0, num = name_number(file, &disc);

		if (music && snprintf(path, sizeof path, "%s/%s", abs, tr[i].rel) < (int)sizeof path) {
			file_tags t;

			if (tags_read(path, &t) && t.title[0]) {
				tr[i].tagged = true;
				snprintf(tr[i].title, sizeof tr[i].title, "%s", t.title);
				snprintf(tr[i].album, sizeof tr[i].album, "%s", t.album);
				tr[i].track = tr[i].tag_track = t.track;
				tr[i].disc = tr[i].tag_disc = t.disc;
			}
		}
		if (!tr[i].track) tr[i].track = num;
		if (!tr[i].disc) tr[i].disc = tr[i].in_disc ? tr[i].in_disc : disc;
		if (tr[i].tagged && tr[i].disc > 0 && tr[i].disc < 100 && !discs[tr[i].disc]++) ndiscs++;
	}
	/* The folder it sits in, Music/<artist>/<album> or Audiobooks/<author>/
	 * <book>, and a book's names */
	if (plen > strlen(rt->path)) {
		const char *pb = abs + plen;

		while (pb > abs && pb[-1] != '/') pb--;
		snprintf(artist, sizeof artist, "%.*s", (int)(abs + plen - pb), pb);
	}
	if (!music && nt) {
		tidy_book(abs, base, artist, tr, nt, book, sizeof book, book_folder, sizeof book_folder);
		/* A book's files numbered in the order it plays now, by their names */
		for (i = 0; i < nt; i++) {
			order[i] = i;
			loose[i] = tr[i].rel;
		}
		g_order_names = loose;
		qsort(order, (size_t)nt, sizeof *order, by_order_name);
		for (i = 0; i < nt; i++) place[order[i]] = i + 1;
		for (k = nt, width = 1; k >= 10; k /= 10) width++;
		if (width < 2) width = 2;
	}
	/* Each track's new name: from its tags, the disc in front when the album
	 * is on more than one, in the album's own folder; a book's file as the
	 * book and its place in it, "The Shining - 001.mp3", or the book alone
	 * when it is one file; or by the shelf's rules, where it is */
	for (i = 0; i < nt; i++)
		if (!tr[i].tagged && !strchr(tr[i].rel, '/')) loose[nloose++] = tr[i].rel;
	shared = ml_shared_prefix(loose, nloose);
	for (i = 0; i < nt && n < max - 1; i++) {
		const char *file = strrchr(tr[i].rel, '/') ? strrchr(tr[i].rel, '/') + 1 : tr[i].rel;
		const char *dot = strrchr(file, '.');
		char name[XFER_NAME_MAX + 1], ext[16];
		int dl = (int)(file - tr[i].rel);

		if (!music && book[0] && dot) {
			snprintf(ext, sizeof ext, "%s", dot);
			for (k = 0; ext[k]; k++) ext[k] = (char)tolower((unsigned char)ext[k]);
			if (nt == 1)
				snprintf(it[n].to, sizeof it[n].to, "%s%s", book, ext);
			else
				snprintf(it[n].to, sizeof it[n].to, "%s - %0*d%s", book, width, place[i], ext);
		} else if (tr[i].tagged) {
			snprintf(ext, sizeof ext, "%s", dot ? dot : "");
			for (k = 0; ext[k]; k++) ext[k] = (char)tolower((unsigned char)ext[k]);
			if (!ml_tag_file_name(tr[i].track, tr[i].title, ext, name, sizeof name)) continue;
			if (ndiscs > 1 && tr[i].disc > 0 && tr[i].track > 0)
				snprintf(it[n].to, sizeof it[n].to, "%d-%s", tr[i].disc, name);
			else
				snprintf(it[n].to, sizeof it[n].to, "%s", name);
		} else {
			if (!ml_tidy_file_in(file, dl ? 0 : shared, name, sizeof name)) continue;
			snprintf(it[n].to, sizeof it[n].to, "%.*s%s", dl, tr[i].rel, name);
		}
		file = strrchr(it[n].to, '/') ? strrchr(it[n].to, '/') + 1 : it[n].to;
		if (!strcmp(it[n].to, tr[i].rel) || !xfer_name_ok(file)) continue;
		memcpy(it[n].from, tr[i].rel, sizeof it[n].from);   /* the same size */
		it[n].folder = it[n].remove = false;
		n++;
	}
	qsort(it, (size_t)n, sizeof *it, tidy_by_from);
	for (i = 0; i < n; i++) {
		/* A name too long for the card's paths is skipped, like one taken;
		 * one taken by the same file, as when only its capitals change on
		 * the card's FAT, is not taken */
		it[i].skip = snprintf(path, sizeof path, "%s/%s", abs, it[i].to) >= (int)sizeof path;
		if (!it[i].skip && stat(path, &st) == 0) {
			char from[XFER_PATH_MAX + 32];

			snprintf(from, sizeof from, "%s/%s", abs, it[i].from);
			it[i].skip = stat(from, &sf) != 0 || sf.st_ino != st.st_ino || sf.st_dev != st.st_dev;
		}
		for (k = 0; k < i && !it[i].skip; k++)
			if (!it[k].skip && !strcasecmp(it[k].to, it[i].to)) it[i].skip = true;
	}
	/* Names that would change the order the folder plays in aren't given */
	if (n && plays_by_name(tr, nt, music) && tidy_reorders(it, n, tr, nt)) {
		n = 0;
		*kept = true;
	}
	/* The album, the name most of its tracks' tags give */
	{
		int best = 0, b = -1;

		for (i = 0; i < nt; i++) {
			int c = 0;

			if (!tr[i].tagged || !tr[i].album[0]) continue;
			for (k = 0; k < nt; k++) c += tr[k].tagged && !strcmp(tr[k].album, tr[i].album);
			if (c > best) { best = c; b = i; }
		}
		if (b >= 0 && !ml_tag_album_name(tr[b].album, album, sizeof album)) album[0] = '\0';
	}
	/* What isn't music, gone; and the cover as cover.<ext>, unless there is
	 * one: a picture called a cover, folder or front, else the release's own
	 * ("00-..."), else one named after the album or the folder */
	{
		char want[XFER_NAME_MAX + 1], sq[XFER_NAME_MAX + 1], sa[XFER_NAME_MAX + 1], sb[XFER_NAME_MAX + 1];
		int pick = -1, rank = 0;
		bool has_cover = false;

		squash(album, sa, sizeof sa);
		squash(base, sb, sizeof sb);
		for (i = 0; i < nother && n < max - 2; i++) {
			const char *nm = other[i];

			if (tidy_junk(nm)) {
				memcpy(it[n].from, nm, sizeof it[n].from);          /* the same size */
				it[n].to[0] = '\0';
				it[n].folder = it[n].skip = false;
				it[n].remove = true;
				n++;
				continue;
			}
			if (strchr(nm, '/') || !is_picture(nm)) continue;
			if (!strncasecmp(nm, "cover.", 6)) { has_cover = true; continue; }
			{
				int r = 0;
				char stem[sizeof other[0]];

				memcpy(stem, nm, sizeof stem);
				if (strrchr(stem, '.')) *strrchr(stem, '.') = '\0';
				squash(stem, sq, sizeof sq);
				if (strcasestr(nm, "cover") || strcasestr(nm, "folder") || strcasestr(nm, "front")) r = 3;
				else if (!strncmp(nm, "00", 2)) r = 2;
				else if ((sa[0] && strstr(sq, sa)) || (sb[0] && !strcmp(sq, sb))) r = 1;
				if (r > rank) { rank = r; pick = i; }
			}
		}
		/* An empty folder inside an album or a book goes too, listed with a
		 * slash after its name, "[Complete 10F]/" */
		for (i = 0; nt && i < nempty && n < max - 2; i++) {
			snprintf(it[n].from, sizeof it[n].from, "%s/", empty[i]);
			it[n].to[0] = '\0';
			it[n].folder = it[n].skip = false;
			it[n].remove = true;
			n++;
		}
		if (pick >= 0 && !has_cover) {
			const char *dot = strrchr(other[pick], '.');

			snprintf(want, sizeof want, "cover%s", dot);
			for (k = 5; want[k]; k++) want[k] = (char)tolower((unsigned char)want[k]);
			memcpy(it[n].from, other[pick], sizeof it[n].from);
			snprintf(it[n].to, sizeof it[n].to, "%s", want);
			it[n].folder = it[n].remove = false;
			it[n].skip = snprintf(path, sizeof path, "%s/%s", abs, want) >= (int)sizeof path ||
			             stat(path, &st) == 0;
			n++;
		}
	}
	/* The folder: its album's name, or by the shelf's rules, by its artist
	 * when it sits in one, Music/<artist>/<album>; a book's as Lore names it */
	it[n].to[0] = '\0';
	if (album[0]) {
		if (strcmp(album, base)) snprintf(it[n].to, sizeof it[n].to, "%s", album);
	} else if (!music && nt) {
		snprintf(it[n].to, sizeof it[n].to, "%s", book_folder);
	} else if (music && !nt) {
		tidy_artist_folder(abs, base, it[n].to, sizeof it[n].to);
	} else if (!ml_tidy_folder(base, artist[0] ? artist : NULL, it[n].to, sizeof it[n].to)) {
		it[n].to[0] = '\0';
	}
	if (it[n].to[0] && xfer_name_ok(it[n].to)) {
		snprintf(it[n].from, sizeof it[n].from, "%s", base);
		it[n].folder = true;
		it[n].remove = false;
		it[n].skip = snprintf(path, sizeof path, "%.*s/%s", (int)plen, abs, it[n].to) >=
		             (int)sizeof path;
		if (!it[n].skip && stat(path, &st) == 0)
			it[n].skip = stat(abs, &sf) != 0 || sf.st_ino != st.st_ino || sf.st_dev != st.st_dev;
		n++;
	}
	return n;
}

void hare_set_art(char *(*wanted)(size_t *len, char *why, size_t wn),
                  hare_art_fn match, hare_art_fn crc, hare_art_fn nointro)
{
	g_art_wanted = wanted;
	g_art_match = match;
	g_art_crc = crc;
	g_art_nointro = nointro;
}

void hare_set_albums(char *(*wanted)(size_t *len, char *why, size_t wn),
                     char *(*pick)(int id, const char *json, size_t n,
                                   size_t *len, char *why, size_t wn))
{
	g_albums_wanted = wanted;
	g_albums_pick = pick;
}

void hare_set_after_write(void (*fn)(const char *abs)) { g_after_write = fn; }

void hare_set_page(const char *page) { g_page = page ? page : "index.html"; }

void hare_set_update(const char *dir, const char *version, const char *device,
                     void (*received)(const update_release *offer))
{
	snprintf(g_up_dir, sizeof g_up_dir, "%s", dir ? dir : "");
	snprintf(g_up_version, sizeof g_up_version, "%s", version ? version : "");
	snprintf(g_up_device, sizeof g_up_device, "%s", device ? device : "");
	g_up_received = dir ? received : NULL;
	hare_update_state("idle", NULL);
}

/* Kept to what can go between JSON's quotes as it is: the reasons are this
 * program's own words, but a quote or a backslash in one would break the
 * reply rather than show. */
static void json_safe(char *out, size_t n, const char *in)
{
	size_t i = 0;

	for (; in && *in && i + 1 < n; in++)
		out[i++] = (*in == '"' || *in == '\\' || (unsigned char)*in < 0x20) ? ' ' : *in;
	out[i] = '\0';
}

void hare_update_state(const char *state, const char *why)
{
	json_safe(g_up_state, sizeof g_up_state, state ? state : "idle");
	json_safe(g_up_why, sizeof g_up_why, why ? why : "");
}

/* Whether the launcher is busy with an update it was sent, so another can't
 * be started over it. */
static bool update_busy(void)
{
	return !strcmp(g_up_state, "receiving") || !strcmp(g_up_state, "checking") ||
	       !strcmp(g_up_state, "asking") || !strcmp(g_up_state, "updating");
}

/* The version of an image of this device's already in the folder, or "". */
static void update_have(char *out, size_t n)
{
	char tail[48];
	struct dirent *e;
	DIR *d;

	out[0] = '\0';
	snprintf(tail, sizeof tail, "-%s.img.xz", g_up_device);
	if (!g_up_dir[0] || !(d = opendir(g_up_dir))) return;
	while ((e = readdir(d))) {
		size_t len = strlen(e->d_name), tl = strlen(tail);

		if (len > 8 + tl && !strncmp(e->d_name, "TortOS-v", 8) &&
		    !strcmp(e->d_name + len - tl, tail) && len - 8 - tl < n) {
			memcpy(out, e->d_name + 8, len - 8 - tl);
			out[len - 8 - tl] = '\0';
			break;
		}
	}
	closedir(d);
}

/* Whether update_tidy clears this: everything in the folder but the updater's
 * log and its last result, and `keep`. An older image, a part-file, a request
 * nobody acted on. */
static bool update_clears(const char *name, const char *keep)
{
	return !(name[0] == '.' || !strcmp(name, "update.log") || !strcmp(name, "result") ||
	         (keep && !strcmp(name, keep)));
}

/* The bytes an update has to go in: what is free where the folder is, or on
 * the card under it before the first update has made it, and what update_tidy
 * would clear first. -1 if the card can't say. */
static long long update_room(void)
{
	char parent[XFER_PATH_MAX], path[XFER_PATH_MAX], *slash;
	struct statvfs vfs;
	struct dirent *e;
	struct stat st;
	long long room;
	DIR *d;

	snprintf(parent, sizeof parent, "%s", g_up_dir);
	if ((slash = strrchr(parent, '/'))) *slash = '\0';
	if (statvfs(g_up_dir, &vfs) != 0 && statvfs(parent, &vfs) != 0) return -1;
	room = (long long)vfs.f_bavail * (long long)vfs.f_frsize;
	if (!(d = opendir(g_up_dir))) return room;
	while ((e = readdir(d)))
		if (update_clears(e->d_name, NULL) &&
		    snprintf(path, sizeof path, "%s/%s", g_up_dir, e->d_name) < (int)sizeof path &&
		    stat(path, &st) == 0 && S_ISREG(st.st_mode))
			room += st.st_size;
	closedir(d);
	return room;
}

static void update_tidy(const char *keep)
{
	char path[XFER_PATH_MAX];
	struct dirent *e;
	DIR *d;

	if (!(d = opendir(g_up_dir))) return;
	while ((e = readdir(d))) {
		if (update_clears(e->d_name, keep) &&
		    snprintf(path, sizeof path, "%s/%s", g_up_dir, e->d_name) < (int)sizeof path)
			unlink(path);
	}
	closedir(d);
}

/* The offer in a request's query, held to update_offer's rules. */
static bool update_offer_of(httpd_req *r, update_release *offer, char *why, size_t wn)
{
	char file[128], version[32], size[32], sha[80];

	httpd_query(r, "file", file, sizeof file);
	httpd_query(r, "version", version, sizeof version);
	httpd_query(r, "size", size, sizeof size);
	httpd_query(r, "sha256", sha, sizeof sha);
	return update_offer(file, version, size, sha, g_up_device, g_up_version,
	                    offer, why, wn);
}

/* /api/update, all three ways: see hare_set_update. */
static void route_update(httpd_req *r, bool done)
{
	const char *m = httpd_method(r);
	update_release offer;
	char why[128] = "", path[XFER_PATH_MAX], part[XFER_PATH_MAX], pad[4];
	struct stat st;

	if (!g_up_dir[0]) {
		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_reply_status(r, 404, "no updates here");
		return;
	}
	if (!strcmp(m, "GET")) {
		char json[1024], have[32];

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		update_have(have, sizeof have);
		/* feed and files: where the page asks about a release and downloads
		 * it, so a development build points both elsewhere (update.h). */
		snprintf(json, sizeof json,
		         "{\"version\":\"%s\",\"device\":\"%s\",\"state\":\"%s\","
		         "\"why\":\"%s\",\"have\":\"%s\",\"feed\":\"%s\",\"files\":\"%s\","
		         "\"room\":%lld}",
		         g_up_version, g_up_device, g_up_state, g_up_why, have,
		         UPDATE_FEED, UPDATE_FILES, update_room());
		httpd_reply(r, 200, "application/json", json, strlen(json), NULL);
		return;
	}
	if (strcmp(m, "PUT") && strcmp(m, "POST")) {
		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_reply_status(r, 405, "GET, PUT or POST");
		return;
	}
	if (!update_offer_of(r, &offer, why, sizeof why) ||
	    snprintf(path, sizeof path, "%s/%s", g_up_dir, offer.file) >= (int)sizeof path ||
	    snprintf(part, sizeof part, "%s.part", path) >= (int)sizeof part) {
		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_reply_status(r, 400, why[0] ? why : "that name is too long");
		return;
	}
	httpd_query(r, "pad", pad, sizeof pad);

	/* POST: the copy already in the folder, sent before. */
	if (!strcmp(m, "POST")) {
		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); return; }
		if (update_busy()) { httpd_reply_status(r, 409, "an update is under way"); return; }
		if (stat(path, &st) != 0 || st.st_size != offer.size) {
			httpd_reply_status(r, 404, "that update isn't on the device");
			return;
		}
		hare_update_state("checking", NULL);
		note("checking TortOS %s", offer.version);
		if (g_up_received) g_up_received(&offer);
		httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
		return;
	}

	/* PUT, first call: whether to take the body at all. */
	if (!done) {
		long long want = offer.size + (pad[0] == '1' ? 1 : 0);

		if (update_busy()) {
			httpd_want_body(r, HTTPD_BODY_NONE, NULL);
			httpd_reply_status(r, 409, "an update is under way");
			return;
		}
		if (httpd_content_len(r) != want) {
			httpd_want_body(r, HTTPD_BODY_NONE, NULL);
			httpd_reply_status(r, 400, "not the size it says");
			return;
		}
		mkdir(g_up_dir, 0777);
		update_tidy(NULL);
		if (!room_for(path, (long)(want + (1 << 20)))) {
			httpd_want_body(r, HTTPD_BODY_NONE, NULL);
			httpd_reply_status(r, 507, "not enough room on the card");
			return;
		}
		httpd_want_body(r, HTTPD_BODY_FILE, part);
		httpd_set_tag(r, TAG_UPDATE);
		hare_update_state("receiving", NULL);
		note("receiving TortOS %s", offer.version);
		return;
	}

	/* PUT, the body is here: in place under its own name, then the launcher's
	 * to check. The pad byte comes off first, as for any upload. */
	httpd_set_tag(r, 0);
	if ((pad[0] == '1' && (stat(part, &st) != 0 || st.st_size < 1 ||
	                       truncate(part, st.st_size - 1) != 0)) ||
	    stat(part, &st) != 0 || st.st_size != offer.size || rename(part, path) != 0) {
		remove(part);
		hare_update_state("refused", "it didn't arrive whole");
		note("update didn't arrive whole");
		httpd_reply_status(r, 500, "it didn't arrive whole");
		return;
	}
	hare_update_state("checking", NULL);
	note("checking TortOS %s", offer.version);
	if (g_up_received) g_up_received(&offer);
	httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
}

/* A hook's JSON answer, or its reason as a 500. */
static void reply_json(httpd_req *r, char *json, size_t len, const char *why,
                       const char *fallback)
{
	if (!json) {
		httpd_reply_status(r, 500, why[0] ? why : fallback);
		return;
	}
	httpd_reply(r, 200, "application/json", json, len, NULL);
	free(json);
}

/* The whole of a small file, NUL-terminated, or NULL. For the names the page
 * sent, which the body sink put on disk. */
static char *slurp(const char *path, long max)
{
	FILE *f = fopen(path, "rb");
	char *buf;
	size_t n;

	if (!f) return NULL;
	buf = malloc((size_t)max + 1);
	if (!buf) { fclose(f); return NULL; }
	n = fread(buf, 1, (size_t)max, f);
	fclose(f);
	buf[n] = '\0';
	return buf;
}

/* ---- a folder and everything in it ----------------------------------------
 *
 * lstat, so a link is removed and never followed. The card is vfat and has no
 * links (see xfer.h), and this would still not walk out of a root if it ever
 * had one. Deep enough for any album or disc game; a folder deeper than this
 * is counted as too big rather than half deleted. */
#define TREE_DEPTH 12

/* Files and folders under `dir`, stopping once past `cap`. */
static int tree_count(const char *dir, int depth, int cap, int *files, int *folders)
{
	DIR *d;
	struct dirent *e;
	int n = 0;

	if (depth > TREE_DEPTH) return cap + 1;
	if (!(d = opendir(dir))) return 0;
	while ((e = readdir(d)) && n <= cap) {
		char p[XFER_PATH_MAX];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) continue;
		if (lstat(p, &st) != 0) continue;
		n++;
		if (S_ISDIR(st.st_mode)) {
			(*folders)++;
			n += tree_count(p, depth + 1, cap - n, files, folders);
		} else {
			(*files)++;
		}
	}
	closedir(d);
	return n;
}

static bool tree_delete(const char *dir, int depth)
{
	DIR *d;
	struct dirent *e;
	bool ok = true;

	if (depth > TREE_DEPTH || !(d = opendir(dir))) return false;
	while ((e = readdir(d))) {
		char p[XFER_PATH_MAX];
		struct stat st;

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (snprintf(p, sizeof p, "%s/%s", dir, e->d_name) >= (int)sizeof p) { ok = false; continue; }
		if (lstat(p, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) ok = tree_delete(p, depth + 1) && ok;
		else if (remove(p) != 0) ok = false;
	}
	closedir(d);
	return rmdir(dir) == 0 && ok;
}

/* The name a listing shows for a path, or "" for a root. */
static const char *base_of(const char *p)
{
	const char *s = strrchr(p, '/');
	return s ? s + 1 : p;
}

/* An album's cover where Muse reads one, as a path the page can ask for:
 * <parent>/.media/<album>.jpg or .png (what Album Art fetched, or the files
 * carried), else a cover or folder picture in the album's own folder.
 * `abs`/`req` are the folder being listed, `name` the album in it. */
static bool album_cover(const char *abs, const char *req, const char *name,
                        char *cover, size_t cn)
{
	static const struct { const char *pre, *post; } WAYS[] = {
		{ ".media/", ".jpg" }, { ".media/", ".png" },
		{ "", "/cover.jpg" }, { "", "/cover.png" }, { "", "/cover.jpeg" },
		{ "", "/folder.jpg" }, { "", "/folder.png" }, { "", "/folder.jpeg" },
	};
	size_t i;

	for (i = 0; i < sizeof WAYS / sizeof WAYS[0]; i++) {
		char have[XFER_PATH_MAX];
		struct stat cs;

		if (snprintf(have, sizeof have, "%s/%s%s%s", abs, WAYS[i].pre, name,
		             WAYS[i].post) >= (int)sizeof have) continue;
		if (stat(have, &cs) != 0 || cs.st_size <= 0) continue;
		return snprintf(cover, cn, "%s/%s%s%s", req, WAYS[i].pre, name,
		                WAYS[i].post) < (int)cn;
	}
	return false;
}

static int cmp_str(const void *a, const void *b)
{
	return strcasecmp(*(const char *const *)a, *(const char *const *)b);
}

/* An artist's folder, as a picture: up to four of its albums' covers, the
 * albums in name order, as "covers":[...]. Eric's, 2026-10-05 - an artist
 * row had nothing beside it while its albums one level in all had covers.
 * `abs`/`req` are the folder being listed, `artist` the folder in it. */
#define ARTIST_COVERS 4

static void artist_covers(jbuf *j, const char *abs, const char *req, const char *artist)
{
	char dir[XFER_PATH_MAX], rdir[XFER_PATH_MAX], cover[XFER_PATH_MAX];
	char *names[256];
	int n = 0, i, shown = 0;
	DIR *d;
	struct dirent *e;

	if (snprintf(dir, sizeof dir, "%s/%s", abs, artist) >= (int)sizeof dir ||
	    snprintf(rdir, sizeof rdir, "%s/%s", req, artist) >= (int)sizeof rdir ||
	    !(d = opendir(dir)))
		return;
	while ((e = readdir(d)) && n < (int)(sizeof names / sizeof names[0])) {
		if (e->d_name[0] == '.') continue;
		if ((names[n] = strdup(e->d_name))) n++;
	}
	closedir(d);
	qsort(names, (size_t)n, sizeof names[0], cmp_str);
	for (i = 0; i < n; i++) {
		if (shown < ARTIST_COVERS && album_cover(dir, rdir, names[i], cover, sizeof cover)) {
			/* Two JLITs, not one with a ?: inside: JLIT takes the length of a
			 * literal from sizeof, and of an expression that is a pointer's.
			 * Each cover went out as seven bytes of whatever followed, and a
			 * Music folder of artists would not open (2026-10-05). */
			if (shown++) JLIT(j, ",");
			else         JLIT(j, ",\"covers\":[");
			jstr(j, cover);
		}
		free(names[i]);
	}
	if (shown) JLIT(j, "]");
}

/* Whether a folder holds songs of its own, and so is an album where Muse
 * reads one, rather than an artist's folder of albums. Read until the first:
 * the page gives an album a cover's slot, and an artist none (2026-10-05, an
 * outline beside every artist read as a cover missing). */
static bool holds_songs(const char *dir)
{
	DIR *d = opendir(dir);
	struct dirent *e;
	bool found = false;

	while (d && !found && (e = readdir(d)))
		found = e->d_name[0] != '.' && ml_is_audio(e->d_name);
	if (d) closedir(d);
	return found;
}

static void route_list(httpd_req *r)
{
	/* Two forms of the same path, and the difference matters.
	 *
	 * `raw` is what the browser sent, still percent-encoded, and it is what
	 * xfer_resolve must be given: that function decodes and validates in one
	 * step precisely so nobody can do those in the wrong order.
	 *
	 * `req` is the decoded form, and it is what goes into the JSON. The API
	 * speaks decoded paths in its bodies and encoded ones in its URLs, which
	 * is the only combination that survives a round trip: echoing the encoded
	 * form back put "roms%2FNES" in the breadcrumb and then encoded it again
	 * on the next click. */
	char  raw[XFER_PATH_MAX], req[XFER_PATH_MAX], abs[XFER_PATH_MAX];
	jbuf  j;
	DIR  *d;
	struct dirent *e;
	bool  first = true;

	httpd_query(r, "p", raw, sizeof raw);
	if (raw[0] && !xfer_decode(raw, req, sizeof req)) {
		httpd_reply_status(r, 400, "that is not a path");
		return;
	}
	if (!raw[0]) req[0] = '\0';

	/* No path means the roots themselves, which are not a directory anywhere
	 * on the card and so cannot be listed by reading one. */
	if (!raw[0]) {
		int i;

		j.p = malloc(4096);
		if (!j.p) { httpd_reply_status(r, 500, "out of memory"); return; }
		j.used = 0; j.cap = 4096; j.over = false;
		JLIT(&j, "{\"path\":\"\",\"entries\":[");
		for (i = 0; i < xfer_root_count(); i++) {
			const xfer_root *rt = xfer_root_at(i);

			if (!first) JLIT(&j, ",");
			first = false;
			JLIT(&j, "{\"name\":");
			jstr(&j, rt->label);
			JLIT(&j, ",\"path\":");
			jstr(&j, rt->name);
			JLIT(&j, ",\"dir\":true,\"size\":0}");
		}
		JLIT(&j, "]}");
		if (j.over) httpd_reply_status(r, 500, "listing did not fit");
		else httpd_reply(r, 200, "application/json", j.p, j.used, NULL);
		free(j.p);
		return;
	}

	if (!xfer_resolve(raw, abs, sizeof abs)) {
		httpd_reply_status(r, 403, "not somewhere you can look");
		return;
	}
	d = opendir(abs);
	if (!d) { httpd_reply_status(r, 404, "no such folder"); return; }

	j.p = malloc(JSON_MAX);
	if (!j.p) { closedir(d); httpd_reply_status(r, 500, "out of memory"); return; }
	j.used = 0; j.cap = JSON_MAX; j.over = false;
	JLIT(&j, "{\"path\":");
	jstr(&j, req);
	JLIT(&j, ",\"entries\":[");

	while ((e = readdir(d))) {
		char full[XFER_PATH_MAX];
		struct stat st;
		size_t n = strlen(e->d_name);

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		/* A transfer that died left this behind; it is not a file anyone
		 * asked for and showing it invites someone to try to use it. */
		if (n > 5 && !strcmp(e->d_name + n - 5, ".part")) continue;
		if (snprintf(full, sizeof full, "%s/%s", abs, e->d_name) >= (int)sizeof full)
			continue;
		if (stat(full, &st) != 0) continue;

		{
			char child[XFER_PATH_MAX];

			/* Skipped rather than truncated. A cut path is not this file's
			 * path, it is some other file's - and the browser would send it
			 * back as though it meant this one. Better to be absent from the
			 * listing than to be a name for the wrong thing. */
			if (snprintf(child, sizeof child, "%s/%s", req, e->d_name)
			    >= (int)sizeof child)
				continue;
			if (!first) JLIT(&j, ",");
			first = false;
			JLIT(&j, "{\"name\":");
			jstr(&j, e->d_name);
			JLIT(&j, ",\"path\":");
			jstr(&j, child);

			/* A game's cover, where the shelf reads it: <folder>/.media/
			 * <stem>.png. Named in the listing so the page can draw it beside
			 * the game; a stat per file, in a folder of games only. */
			if (S_ISREG(st.st_mode) && !strncmp(req, "roms/", 5) &&
			    !strstr(req, "/.media")) {
				char stem[XFER_NAME_MAX], cover[XFER_PATH_MAX], have[XFER_PATH_MAX];
				char *dot;
				struct stat cs;

				snprintf(stem, sizeof stem, "%s", e->d_name);
				if ((dot = strrchr(stem, '.'))) *dot = '\0';
				if (snprintf(have, sizeof have, "%s/.media/%s.png", abs, stem)
				    < (int)sizeof have &&
				    snprintf(cover, sizeof cover, "%s/.media/%s.png", req, stem)
				    < (int)sizeof cover &&
				    stat(have, &cs) == 0 && cs.st_size > 0) {
					JLIT(&j, ",\"cover\":");
					jstr(&j, cover);
				}
			}
			/* And an album's or a book's, for a folder in Music or
			 * Audiobooks, a read-along book's EPUB (#102) making one a
			 * book's too. An artist's folder has none, and shows none. */
			if (S_ISDIR(st.st_mode) && e->d_name[0] != '.' &&
			    (!strncmp(req, "music", 5) || !strncmp(req, "books", 5))) {
				char cover[XFER_PATH_MAX];

				if (holds_songs(full) ||
				    (!strncmp(req, "books", 5) && ml_read_along_in(full))) {
					JLIT(&j, ",\"album\":true");
					if (album_cover(abs, req, e->d_name, cover, sizeof cover)) {
						JLIT(&j, ",\"cover\":");
						jstr(&j, cover);
					}
				} else {
					artist_covers(&j, abs, req, e->d_name);
				}
			}
		}
		jfmt(&j, ",\"dir\":%s,\"size\":%lld}",
		     S_ISDIR(st.st_mode) ? "true" : "false", (long long)st.st_size);
	}
	closedir(d);
	JLIT(&j, "]}");

	if (j.over) httpd_reply_status(r, 500, "that folder has more in it than fits");
	else httpd_reply(r, 200, "application/json", j.p, j.used, NULL);
	free(j.p);
}

/* Is there room for `want` more bytes where `path` is going? */
static bool room_for(const char *path, long want)
{
	struct statvfs vfs;
	char dir[XFER_PATH_MAX];
	char *slash;

	snprintf(dir, sizeof dir, "%s", path);
	slash = strrchr(dir, '/');
	if (slash) *slash = '\0';
	if (statvfs(dir, &vfs) != 0) return true;      /* cannot tell: allow it */
	return (double)vfs.f_bavail * (double)vfs.f_frsize >= (double)want;
}

/* ---- the entry points httpd calls ------------------------------------ */


/* A request is over. Only the two that put something on the screen have
 * anything to add to it.
 *
 * An upload still tagged never reached its second call - its body did not
 * arrive whole - so it failed however the connection ended, and its part-file
 * goes when httpd releases the request. A download says whether it went out
 * whole. */
static void on_end(httpd_req *r, bool whole, void *ctx)
{
	char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];
	int tag = httpd_tag(r);

	(void)ctx;
	if (!tag) return;
	/* An update that stopped coming: the page cancelled it or went away. Its
	 * part-file goes with the request, as any upload's does. */
	if (tag == TAG_UPDATE) {
		hare_update_state("idle", NULL);
		note("the update stopped");
		return;
	}
	httpd_query(r, "p", req, sizeof req);
	if (!xfer_resolve(req, abs, sizeof abs)) return;
	if (tag == TAG_RECEIVING) {
		if (g_uploads > 0) g_uploads--;
		note("failed: %s", base_of(abs));
	} else if (whole) {
		note("sent %s", base_of(abs));
	} else {
		note("failed: %s", base_of(abs));
	}
}

static void on_request(httpd_req *r, bool done, void *ctx)
{
	const char *m = httpd_method(r);
	const char *path = httpd_path(r);

	(void)ctx;

	/* ---- the parts that need no session ----------------------------- */
	if (!done && !strcmp(m, "POST") && !strcmp(path, "/api/auth")) {
		if (httpd_content_len(r) > 16) {
			httpd_reply_status(r, 400, "that is not a PIN");
			return;
		}
		httpd_want_body(r, HTTPD_BODY_MEM, NULL);
		return;
	}
	if (done && !strcmp(path, "/api/auth")) {
		size_t n;
		const char *body = httpd_body(r, &n);
		char cookie[128];

		if (now_ms() < g_locked_until) {
			note("PIN locked out");
			httpd_reply_status(r, 429, "too many wrong PINs - wait a moment");
			return;
		}
		if (n != PIN_LEN || !secret_eq(body, g_pin, PIN_LEN)) {
			if (++g_tries >= MAX_TRIES) {
				g_locked_until = now_ms() + LOCKOUT_MS;
				g_tries = 0;
				note("PIN locked out");
			} else {
				note("wrong PIN (%d of %d)", g_tries, MAX_TRIES);
			}
			httpd_reply_status(r, 401, "wrong PIN");
			return;
		}
		g_tries = 0;
		if (g_ntoken >= MAX_SESSIONS) g_ntoken = 0;    /* oldest falls off */
		if (!make_token(g_token[g_ntoken])) {
			httpd_reply_status(r, 500, "no randomness available");
			return;
		}
		snprintf(cookie, sizeof cookie,
		         "Set-Cookie: hare=%s; Path=/; HttpOnly; SameSite=Strict\r\n",
		         g_token[g_ntoken]);
		g_ntoken++;
		note("a browser signed in");
		httpd_reply(r, 200, "text/plain", "ok", 2, cookie);
		return;
	}

	/* The page and its assets. Served before the session check, because the
	 * page IS the PIN prompt - requiring a session to reach it would be a
	 * lock on the door to the lock. */
	if (!done && !strcmp(m, "GET") &&
	    (!strcmp(path, "/") || !strncmp(path, "/web/", 5))) {
		char file[XFER_PATH_MAX];
		const char *name = !strcmp(path, "/") ? g_page : path + 5;

		/* From res/web on the card, so the page can be restyled without a
		 * rebuild. The name is checked the same way a rename target is:
		 * these are assets, not a directory to browse. */
		if (!xfer_name_ok(name)) { httpd_reply_status(r, 404, "no"); return; }
		if (snprintf(file, sizeof file, "%s/%s", g_web, name) >= (int)sizeof file) {
			httpd_reply_status(r, 404, "no");
			return;
		}
		httpd_reply_file(r, file, mime_for(name), NULL);
		return;
	}

	/* ---- everything below needs one --------------------------------- */
	if (!session_valid(r)) {
		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_reply_status(r, 401, "sign in first");
		return;
	}

	if (!strcmp(path, "/api/update")) {
		route_update(r, done);
		return;
	}

	if (!strcmp(path, "/api/list")) {
		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); }
		if (done || httpd_content_len(r) == 0) route_list(r);
		return;
	}

	/* Box art: which games want covers, and which cover each gets from a
	 * collection's names. See hare_set_art. */
	if (!strcmp(path, "/api/art/wanted") && !strcmp(m, "GET")) {
		char why[128] = "";
		size_t len = 0;
		char *json;

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		if (!g_art_wanted) { httpd_reply_status(r, 404, "no box art here"); return; }
		if (!(json = g_art_wanted(&len, why, sizeof why))) {
			httpd_reply_status(r, 500, why[0] ? why : "could not look");
			return;
		}
		httpd_reply(r, 200, "application/json", json, len, NULL);
		free(json);
		return;
	}
	/* The same body either way: a collection's names to match by, or its
	 * No-Intro list to match what they left by checksum. */
	if ((!strcmp(path, "/api/art/match") || !strcmp(path, "/api/art/crc") ||
	     !strcmp(path, "/api/art/nointro")) && !strcmp(m, "POST")) {
		hare_art_fn fn = !strcmp(path, "/api/art/crc") ? g_art_crc
		               : !strcmp(path, "/api/art/nointro") ? g_art_nointro : g_art_match;
		char raw[XFER_PATH_MAX], folder[XFER_PATH_MAX], why[128] = "";
		size_t len = 0;
		char *body, *json;

		if (!done) {
			long n = httpd_content_len(r);

			if (!fn) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 404, "no box art here");
				return;
			}
			if (n <= 0 || n > ART_NAMES_MAX) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 413, "that is not a list of names");
				return;
			}
			httpd_want_body(r, HTTPD_BODY_FILE, ART_NAMES_TMP);
			return;
		}
		httpd_query(r, "s", raw, sizeof raw);
		body = slurp(ART_NAMES_TMP, ART_NAMES_MAX);
		remove(ART_NAMES_TMP);
		if (!raw[0] || !xfer_decode(raw, folder, sizeof folder)) {
			free(body);
			httpd_reply_status(r, 400, "which shelf?");
			return;
		}
		if (!body) { httpd_reply_status(r, 500, "the names did not arrive"); return; }
		json = fn(folder, body, &len, why, sizeof why);
		free(body);
		if (!json) {
			httpd_reply_status(r, 500, why[0] ? why : "could not match");
			return;
		}
		note("box art for %s", folder);
		httpd_reply(r, 200, "application/json", json, len, NULL);
		free(json);
		return;
	}

	/* Album covers: which albums want one, and which release a search reply
	 * names. See hare_set_albums. */
	if (!strcmp(path, "/api/albums/wanted") && !strcmp(m, "GET")) {
		char why[128] = "";
		size_t len = 0;

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		if (!g_albums_wanted) { httpd_reply_status(r, 404, "no album covers here"); return; }
		reply_json(r, g_albums_wanted(&len, why, sizeof why), len, why, "could not look");
		return;
	}
	if (!strcmp(path, "/api/albums/pick") && !strcmp(m, "POST")) {
		char idq[16], why[128] = "";
		size_t len = 0, n;
		char *reply;

		if (!done) {
			long cl = httpd_content_len(r);

			if (!g_albums_pick) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 404, "no album covers here");
				return;
			}
			if (cl <= 0 || cl > PICK_MAX) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 413, "that is not a search reply");
				return;
			}
			httpd_want_body(r, HTTPD_BODY_FILE, PICK_TMP);
			return;
		}
		httpd_query(r, "id", idq, sizeof idq);
		reply = slurp(PICK_TMP, PICK_MAX);
		remove(PICK_TMP);
		if (!idq[0] || !reply) {
			free(reply);
			httpd_reply_status(r, 400, "which album?");
			return;
		}
		n = strlen(reply);
		reply_json(r, g_albums_pick(atoi(idq), reply, n, &len, why, sizeof why),
		           len, why, "could not pick");
		free(reply);
		return;
	}

	/* Download logs: packed when asked, named for the day, and sent. The
	 * pack is removed as soon as it is open - the stream keeps it alive - so
	 * nothing is left in /tmp however the download ends. */
	if (!strcmp(path, "/api/logs") && !strcmp(m, "GET")) {
		char pack[XFER_PATH_MAX], name[128], extra[256];

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		if (!g_pack_logs || !g_pack_logs(pack, sizeof pack, name, sizeof name)) {
			httpd_reply_status(r, 500, "the logs could not be packed");
			return;
		}
		snprintf(extra, sizeof extra,
		         "Content-Disposition: attachment; filename=\"%s\"\r\n", name);
		if (httpd_reply_file(r, pack, "application/gzip", extra)) {
			note("sending the logs");
			httpd_set_tag(r, TAG_SENDING);
		}
		remove(pack);
		return;
	}

	if (!strcmp(path, "/api/file") && !strcmp(m, "GET")) {
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];
		char extra[XFER_PATH_MAX + 64];

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can look");
			return;
		}
		/* Named, so a browser saves it as itself rather than as "file". The
		 * name is quoted and cannot contain a quote - xfer_name_ok refused
		 * control bytes and the filesystem refuses the rest. */
		if (snprintf(extra, sizeof extra,
		             "Content-Disposition: attachment; filename=\"%s\"\r\n",
		             base_of(abs)) >= (int)sizeof extra) {
			/* Dropped whole rather than cut. A truncated header has no
			 * closing quote and no CRLF, so it does not become a shorter
			 * header - it becomes a broken response, with the next header
			 * running into this one. The download still works; the browser
			 * just names the file from the URL. */
			extra[0] = '\0';
		}
		/* A cover drawn beside a game in the list (thumb=1) is not a download
		 * anyone asked for: a folder of them would fill the screen's last
		 * line with covers, one after another. */
		{
			char thumb[4];

			if (httpd_query(r, "thumb", thumb, sizeof thumb)[0]) {
				httpd_reply_file(r, abs, mime_for(abs), NULL);
				return;
			}
		}
		/* Only once the file is really going out: a 404 said "sending" too. */
		if (httpd_reply_file(r, abs, mime_for(abs), extra[0] ? extra : NULL)) {
			note("sending %s", base_of(abs));
			httpd_set_tag(r, TAG_SENDING);
		}
		return;
	}

	if (!strcmp(path, "/api/file") && !strcmp(m, "PUT")) {
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];

		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
			httpd_reply_status(r, 403, "not somewhere you can write");
			return;
		}
		if (!done) {
			char part[XFER_PATH_MAX];

			/* Before room_for, because a name the card cannot store is not a
			 * space problem and must not be reported as one. xfer_resolve
			 * checks where a path goes, not whether its last component is a
			 * legal filename here - that is this call. */
			if (!xfer_name_ok(base_of(abs))) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 400, "that is not a usable name");
				return;
			}
			if (!room_for(abs, httpd_content_len(r))) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 507, "not enough room on the card");
				return;
			}
			/* Into a part-file and renamed at the end, so a transfer that
			 * dies halfway leaves the original alone rather than replacing it
			 * with the front half of something else. The same argument as
			 * atomic.c makes for every config this launcher writes, and it
			 * matters more here: the thing being replaced may be the only
			 * copy of a save. */
			if (snprintf(part, sizeof part, "%s.part", abs) >= (int)sizeof part) {
				httpd_want_body(r, HTTPD_BODY_NONE, NULL);
				httpd_reply_status(r, 400, "that name is too long");
				return;
			}
			httpd_want_body(r, HTTPD_BODY_FILE, part);
			g_uploads++;
			note("receiving %s", base_of(abs));
			httpd_set_tag(r, TAG_RECEIVING);
			return;
		}
		{
			char part[XFER_PATH_MAX];

			/* Checked again, though the first call already refused a name
			 * this long: the two have to agree about where the bytes went,
			 * and "it cannot happen here because of something forty lines
			 * up" is a thing that stops being true when one of them moves. */
			if (g_uploads > 0) g_uploads--;
			/* The body is here. What happens to it is said below, not by
			 * on_end. */
			httpd_set_tag(r, 0);
			if (snprintf(part, sizeof part, "%s.part", abs) >= (int)sizeof part) {
				httpd_reply_status(r, 500, "that name is too long");
				return;
			}
			/* The page sends a file whose length is an exact multiple of 128
			 * KiB with one byte more, because Safari hangs on that length
			 * (app.js says why), and marks it pad=1. The byte comes off here,
			 * before the rename, so the card only ever has the real file. */
			char pad[4];
			if (httpd_query(r, "pad", pad, sizeof pad)[0] == '1') {
				struct stat st;
				if (stat(part, &st) != 0 || st.st_size < 1 ||
				    truncate(part, st.st_size - 1) != 0) {
					remove(part);
					httpd_reply_status(r, 500, "could not put that in place");
					note("failed: %s", base_of(abs));
					return;
				}
			}
			if (rename(part, abs) != 0) {
				remove(part);
				httpd_reply_status(r, 500, "could not put that in place");
				note("failed: %s", base_of(abs));
				return;
			}
			note_write(abs);
			if (g_after_write) g_after_write(abs);
			note("received %s", base_of(abs));
			httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
		}
		return;
	}

	if (!strcmp(path, "/api/rename") && !strcmp(m, "POST")) {
		char req[XFER_PATH_MAX], to[XFER_NAME_MAX];
		char abs[XFER_PATH_MAX], dst[XFER_PATH_MAX];
		char *slash;
		bool music, books;

		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); return; }
		httpd_query(r, "p", req, sizeof req);
		httpd_query(r, "to", to, sizeof to);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can write");
			return;
		}
		/* The destination is decoded HERE and checked as one name. It is not
		 * run through xfer_resolve, because a rename names a sibling: letting
		 * it be a path would let a rename move a file to another root. */
		{
			char dec[XFER_NAME_MAX];

			if (!xfer_decode(to, dec, sizeof dec) || !xfer_name_ok(dec)) {
				httpd_reply_status(r, 400, "that is not a usable name");
				return;
			}
			snprintf(dst, sizeof dst, "%s", abs);
			slash = strrchr(dst, '/');
			if (!slash) { httpd_reply_status(r, 400, "cannot rename that"); return; }
			if ((size_t)(slash - dst) + 1 + strlen(dec) >= sizeof dst) {
				httpd_reply_status(r, 400, "that name is too long");
				return;
			}
			strcpy(slash + 1, dec);
		}
		/* In Music or Audiobooks, Muse stopped first if it plays this or from
		 * in here, and the launcher told after, as for Tidy names. In Books
		 * too, so a book's place and cover follow it, but Muse plays nothing
		 * from there to stop. */
		music = tidy_root(abs) != NULL;
		books = in_books(abs);
		if (music && g_before_delete) g_before_delete(abs);
		if (rename(abs, dst) != 0) {
			httpd_reply_status(r, 500, strerror(errno));
			return;
		}
		if ((music || books) && g_after_rename) g_after_rename(abs, dst, false);
		note_write(dst);
		note_write(abs);   /* it left one name and arrived at another */
		note("renamed %s", base_of(dst));
		httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
		return;
	}

	if (!strcmp(path, "/api/tidy") && (!strcmp(m, "GET") || !strcmp(m, "POST"))) {
		static tidy_item it[TIDY_ITEMS];
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX], from[XFER_PATH_MAX], to[XFER_PATH_MAX];
		const xfer_root *rt;
		bool apply = !strcmp(m, "POST"), kept = false;
		int n, i, renamed = 0, skipped = 0, removed = 0, tracks = 0, folders = 0;
		struct stat st;
		jbuf j = { 0 };

		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); if (apply) return; }
		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can write");
			return;
		}
		if (stat(abs, &st) != 0 || !S_ISDIR(st.st_mode)) {
			httpd_reply_status(r, 404, "not a folder");
			return;
		}
		if (!(rt = tidy_root(abs))) {
			httpd_reply_status(r, 400, "only a folder in Music or Audiobooks");
			return;
		}
		if ((n = tidy_plan(abs, rt, it, TIDY_ITEMS, &tracks, &folders, &kept)) == TIDY_TOO_MANY) {
			char why[96];

			snprintf(why, sizeof why, "Over %d tracks here, too many to tidy at once", TIDY_MAX);
			httpd_reply_status(r, 413, why);
			return;
		}
		if (n < 0) {
			httpd_reply_status(r, 500, strerror(errno));
			return;
		}
		if (apply) {
			/* Muse stopped first if it plays from in here */
			if (n && g_before_delete) g_before_delete(abs);
			/* What isn't music, gone first, so a disc's folder can empty */
			for (i = 0; i < n; i++) {
				if (!it[i].remove) continue;
				if (snprintf(from, sizeof from, "%s/%s", abs, it[i].from) < (int)sizeof from &&
				    (from[strlen(from) - 1] == '/' ? rmdir(from) : unlink(from)) == 0)
					removed++;
				else
					skipped++;
			}
			for (i = 0; i < n; i++) {
				if (it[i].remove) continue;
				if (it[i].skip) { skipped++; continue; }
				if (it[i].folder) continue;
				if (snprintf(from, sizeof from, "%s/%s", abs, it[i].from) >= (int)sizeof from ||
				    snprintf(to, sizeof to, "%s/%s", abs, it[i].to) >= (int)sizeof to) {
					skipped++;
					continue;
				}
				if (rename(from, to) == 0) {
					renamed++;
					if (g_after_rename) g_after_rename(from, to, false);
				} else {
					skipped++;
				}
			}
			/* A disc's old folder that a rename has emptied ("CD1" when its
			 * tracks went to "Disc 1") goes; a full one stays */
			for (i = 0; i < n; i++) {
				char *slash;

				if (it[i].skip || it[i].folder || it[i].remove || !strchr(it[i].from, '/') ||
				    snprintf(from, sizeof from, "%s/%s", abs, it[i].from) >= (int)sizeof from)
					continue;
				if ((slash = strrchr(from, '/'))) { *slash = '\0'; rmdir(from); }
			}
			snprintf(from, sizeof from, "%s", abs);
			for (i = 0; i < n; i++) {
				if (!it[i].folder || it[i].skip) continue;
				if (snprintf(to, sizeof to, "%.*s/%s", (int)(strrchr(abs, '/') - abs), abs,
				             it[i].to) >= (int)sizeof to) {
					skipped++;
					continue;
				}
				if (rename(from, to) == 0) {
					renamed++;
					note_write(from);
					if (g_after_rename) g_after_rename(from, to, false);
					snprintf(abs, sizeof abs, "%s", to);
				} else {
					skipped++;
				}
			}
			note_write(abs);
			note("tidied %d names in %s, %d removed", renamed, base_of(abs), removed);
		}
		j.cap = 512 + (size_t)n * (4 * sizeof it[0].from + 64);
		if (!(j.p = malloc(j.cap))) { httpd_reply_status(r, 500, "out of memory"); return; }
		if (apply) {
			jfmt(&j, "{\"renamed\":%d,\"removed\":%d,\"skipped\":%d,\"folder\":", renamed, removed, skipped);
			jstr(&j, strrchr(abs, '/') + 1);
			JLIT(&j, "}");
		} else {
			jfmt(&j, "{\"tracks\":%d,\"folders\":%d,\"keep_order\":%s,\"items\":[", tracks, folders,
			     kept ? "true" : "false");
			for (i = 0; i < n; i++) {
				if (i) JLIT(&j, ",");
				JLIT(&j, "{\"from\":");
				jstr(&j, it[i].from);
				JLIT(&j, ",\"to\":");
				jstr(&j, it[i].to);
				jfmt(&j, ",\"folder\":%s,\"skip\":%s,\"remove\":%s}", it[i].folder ? "true" : "false",
				     it[i].skip ? "true" : "false", it[i].remove ? "true" : "false");
			}
			JLIT(&j, "]}");
		}
		if (j.over) httpd_reply_status(r, 500, "reply too long");
		else        httpd_reply(r, 200, "application/json", j.p, j.used, NULL);
		free(j.p);
		return;
	}

	if (!strcmp(path, "/api/delete") && !strcmp(m, "POST")) {
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];
		struct stat st;

		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); return; }
		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can write");
			return;
		}
		if (stat(abs, &st) != 0) { httpd_reply_status(r, 404, "not there"); return; }
		/* A folder goes as xfer_delete_rule says, and only with everything
		 * in it when the page asked for that by name (all=1), having shown
		 * what is inside first - see /api/count. It was rmdir alone once:
		 * one click should not take a whole system's ROMs, and a folder
		 * that had to be emptied first was a confirmation nobody had to
		 * design. That still holds where it matters, and an album or a
		 * book no longer has to be emptied a file at a time. */
		if (S_ISDIR(st.st_mode)) {
			const char *why;
			xfer_del rule = xfer_delete_rule(abs, &why);
			char all[4];

			httpd_query(r, "all", all, sizeof all);
			if (rule == XFER_DEL_NO) { httpd_reply_status(r, 403, why); return; }
			if (rmdir(abs) != 0) {
				int files = 0, folders = 0, n;

				if (rule != XFER_DEL_ALL) { httpd_reply_status(r, 409, why); return; }
				if (strcmp(all, "1") != 0) {
					httpd_reply_status(r, 409, "that folder is not empty");
					return;
				}
				n = tree_count(abs, 0, HARE_DELETE_MAX, &files, &folders);
				if (n > HARE_DELETE_MAX) {
					httpd_reply_status(r, 413, "too much in one go; delete it in parts");
					return;
				}
				if (g_before_delete) g_before_delete(abs);
				if (!tree_delete(abs, 0)) {
					httpd_reply_status(r, 500, "some of it could not be deleted");
					note_write(abs);
					return;
				}
			}
		} else if (remove(abs) != 0) {
			httpd_reply_status(r, 500, strerror(errno));
			return;
		}
		note_write(abs);
		note("deleted %s", base_of(abs));
		httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
		return;
	}

	/* What deleting a folder would take, asked before the page asks you:
	 * how much is in it, and whether it may go whole, only empty, or not at
	 * all - xfer_delete_rule, with the reason when it will not. */
	if (!strcmp(path, "/api/count") && !strcmp(m, "GET")) {
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];
		const char *why, *rule;
		int files = 0, folders = 0, n;
		struct stat st;
		jbuf j = { 0 };

		if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can look");
			return;
		}
		if (stat(abs, &st) != 0 || !S_ISDIR(st.st_mode)) {
			httpd_reply_status(r, 404, "not a folder");
			return;
		}
		switch (xfer_delete_rule(abs, &why)) {
		case XFER_DEL_ALL:   rule = "all";   break;
		case XFER_DEL_EMPTY: rule = "empty"; break;
		default:             rule = "no";    break;
		}
		n = tree_count(abs, 0, HARE_DELETE_MAX, &files, &folders);
		j.p = malloc(512);
		if (!j.p) { httpd_reply_status(r, 500, "out of memory"); return; }
		j.cap = 512;
		jfmt(&j, "{\"files\":%d,\"folders\":%d,\"too_many\":%s,\"rule\":\"%s\",\"why\":",
		     files, folders, n > HARE_DELETE_MAX ? "true" : "false", rule);
		jstr(&j, why);
		jfmt(&j, "}");
		if (j.over) httpd_reply_status(r, 500, "reply too long");
		else        httpd_reply(r, 200, "application/json", j.p, j.used, NULL);
		free(j.p);
		return;
	}

	if (!strcmp(path, "/api/mkdir") && !strcmp(m, "POST")) {
		char req[XFER_PATH_MAX], abs[XFER_PATH_MAX];

		if (!done) { httpd_want_body(r, HTTPD_BODY_NONE, NULL); return; }
		httpd_query(r, "p", req, sizeof req);
		if (!xfer_resolve(req, abs, sizeof abs)) {
			httpd_reply_status(r, 403, "not somewhere you can write");
			return;
		}
		if (!xfer_name_ok(base_of(abs))) {
			httpd_reply_status(r, 400, "that is not a usable name");
			return;
		}
		if (mkdir(abs, 0777) != 0) {
			httpd_reply_status(r, 409, strerror(errno));
			return;
		}
		note("made %s", base_of(abs));
		httpd_reply(r, 200, "text/plain", "ok", 2, NULL);
		return;
	}

	if (!done) httpd_want_body(r, HTTPD_BODY_NONE, NULL);
	httpd_reply_status(r, 404, "no such thing here");
}

/* ---- opening and closing --------------------------------------------- */

/* Part-files from a transfer that died. Swept at open rather than at close,
 * because the death that leaves one is usually the death that stops close
 * from running. */
static void sweep_parts(const char *dir, int depth)
{
	DIR *d;
	struct dirent *e;

	if (depth > 3) return;
	d = opendir(dir);
	if (!d) return;
	while ((e = readdir(d))) {
		char full[XFER_PATH_MAX];
		struct stat st;
		size_t n = strlen(e->d_name);

		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
		if (snprintf(full, sizeof full, "%s/%s", dir, e->d_name) >= (int)sizeof full)
			continue;
		if (stat(full, &st) != 0) continue;
		if (S_ISDIR(st.st_mode)) sweep_parts(full, depth + 1);
		else if (n > 5 && !strcmp(e->d_name + n - 5, ".part")) remove(full);
	}
	closedir(d);
}

bool hare_start(const char *roms_dir, const char *card_dir,
                const char *shared_dir, const char *web_dir)
{
	/* 80 first, so the address on the screen is one somebody can type without
	 * a colon in it. It needs root, which this process has; 8080 is there for
	 * anything that has taken 80 already. */
	static const int ports[] = { 80, 8080, 8081 };
	int i;

	xfer_init(roms_dir, card_dir, shared_dir);
	snprintf(g_web, sizeof g_web, "%s", web_dir);
	if (!make_pin()) return false;
	g_ntoken = 0;
	g_tries = 0;
	g_locked_until = 0;
	g_uploads = 0;
	g_shelf_changed = false;
	g_in = g_out = 0;
	g_last[0] = '\0';
	hare_update_state("idle", NULL);

	/* A root that is missing is one nobody can make: the page does not edit
	 * the roots themselves, and the card's top level is not a root. v1.0
	 * shipped no Music/, and updating only TortOS/ does not bring one. EEXIST
	 * is the usual answer and is ignored with the rest. */
	for (i = 0; i < xfer_root_count(); i++) {
		mkdir(xfer_root_at(i)->path, 0777);
		sweep_parts(xfer_root_at(i)->path, 0);
	}

	if (!httpd_start(ports, (int)(sizeof ports / sizeof ports[0]))) return false;
	note("waiting for a browser");
	return true;
}

void hare_stop(void)
{
	httpd_stop();
	/* The PIN and every session die with the screen. There is nothing left
	 * listening and nothing left to guess at. */
	memset(g_pin, 0, sizeof g_pin);
	memset(g_token, 0, sizeof g_token);
	g_ntoken = 0;
	g_uploads = 0;
}

const char *hare_pin(void) { return g_pin; }
int hare_port(void) { return httpd_port(); }

int hare_poll(void)
{
	unsigned long in = 0, out = 0;
	int did = httpd_poll(on_request, on_end, NULL);

	httpd_traffic(&in, &out);
	g_in += in;
	g_out += out;
	return did;
}

void hare_status(hare_stats *out)
{
	if (!out) return;
	out->clients = httpd_conn_count();
	out->in = g_in;
	out->out = g_out;
	out->uploads = g_uploads;
	snprintf(out->last, sizeof out->last, "%s", g_last);
	g_in = g_out = 0;
}
