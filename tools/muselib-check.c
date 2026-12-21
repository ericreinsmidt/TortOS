/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Does Muse read the Music folder the way its header says?
 *
 *     make check-muselib
 *
 * A folder is built under /tmp in both shapes muselib understands, with the
 * litter a Mac leaves on a card copied from it, and read back. Then the
 * questions the screens ask of it: which album is this track in, where is that
 * album's cover kept, and which album is each card on the shelf in either of
 * its orders. Then read-along books (#102): an EPUB 3 with media overlays in
 * a book's folder, built here with its parts stored, the way Storyteller
 * writes them.
 *
 * No SDL, no daemon, no device.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <zlib.h>

#include "../src/muselib.h"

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

static void touch(const char *rel)
{
	char p[512];
	FILE *f;

	snprintf(p, sizeof p, "%s/%s", root, rel);
	f = fopen(p, "w");
	if (f) fclose(f);
}

static void dir(const char *rel)
{
	char p[512];

	snprintf(p, sizeof p, "%s/%s", root, rel);
	mkdir(p, 0755);
}

static int album_named(const ml_lib *l, const char *name)
{
	int i;

	for (i = 0; i < l->nalbums; i++)
		if (!strcmp(l->albums[i].name, name)) return i;
	return -1;
}

static void names(void)
{
	char out[128];

	printf("track names\n");
	ml_track_name("03 High And Dry.mp3", out, sizeof out);
	CHECK(!strcmp(out, "High And Dry"), "number and space: got \"%s\"", out);
	ml_track_name("01 - Orphan.flac", out, sizeof out);
	CHECK(!strcmp(out, "Orphan"), "number and dash: got \"%s\"", out);
	ml_track_name("1979.mp3", out, sizeof out);
	CHECK(!strcmp(out, "1979"), "a track CALLED a number keeps it: got \"%s\"", out);
	ml_track_name("Intro.opus", out, sizeof out);
	CHECK(!strcmp(out, "Intro"), "no number: got \"%s\"", out);

	/* Names some downloads come with, dots and underscores for spaces, shown
	 * with spaces; the card's names are left as they are */
	printf("names with dots for spaces\n");
	ml_track_name("01..American.Music.mp3", out, sizeof out);
	CHECK(!strcmp(out, "American Music"), "dotted track: got \"%s\"", out);
	ml_track_name("31..Good.Feeling.(Live.At.The.Boathouse._.1991).mp3", out, sizeof out);
	CHECK(!strcmp(out, "Good Feeling (Live At The Boathouse 1991)"),
	      "a track keeps its year: got \"%s\"", out);
	ml_track_name("06..Used.To.Be.mp3", out, sizeof out);
	CHECK(!strcmp(out, "Used To Be"), "short words between: got \"%s\"", out);
	ml_track_name("16..He.Likes.Me.mp3", out, sizeof out);
	CHECK(!strcmp(out, "He Likes Me"), "one long word of three: got \"%s\"", out);
	ml_track_name("07 R.E.M..mp3", out, sizeof out);
	CHECK(!strcmp(out, "R.E.M."), "initials keep their dots: got \"%s\"", out);
	ml_track_name("02 Mr. Brightside.mp3", out, sizeof out);
	CHECK(!strcmp(out, "Mr. Brightside"), "a name with spaces is left alone: got \"%s\"", out);

	snprintf(out, sizeof out, "%s",
	         "Violent.Femmes.-.Why.Do.Birds.Sing_._Deluxe.Edition_._2021_.Mp3.320kbps._PMEDIA_._-xpost");
	ml_clean_album(out, "Violent Femmes");
	CHECK(!strcmp(out, "Why Do Birds Sing Deluxe Edition"),
	      "a release name: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "Violent.Femmes.-.Why.Do.Birds.Sing.2021.MP3");
	ml_clean_album(out, NULL);
	CHECK(!strcmp(out, "Violent Femmes - Why Do Birds Sing"),
	      "a release name standing as its own artist: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "George.Orwell.-.1984.MP3");
	ml_clean_album(out, "George Orwell");
	CHECK(!strcmp(out, "1984"), "a year as the whole title stays: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "The Bends");
	ml_clean_album(out, "Radiohead");
	CHECK(!strcmp(out, "The Bends"), "an ordinary name is left alone: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "Pablo Honey 1993");
	ml_clean_album(out, "Radiohead");
	CHECK(!strcmp(out, "Pablo Honey 1993"),
	      "a year in a spaced name stays: got \"%s\"", out);
	snprintf(out, sizeof out, "%s", "R.E.M.");
	ml_clean_words(out);
	CHECK(!strcmp(out, "R.E.M."), "an artist's initials stay: got \"%s\"", out);

	/* What plays */
	printf("what plays\n");
	CHECK(ml_is_audio("01 Song.mp4") && ml_is_audio("01 Song.MP4"), "an mp4 plays");
	CHECK(ml_is_audio("Book 3.m4b"), "an m4b plays");
	CHECK(!ml_is_audio("01 Song.m4p"), "a locked m4p does not");
	CHECK(!ml_is_audio(".hidden.mp3"), "a hidden file does not");

	/* The same as names on the card, for Tidy names */
	printf("names to rename to\n");
	CHECK(ml_tidy_file("01..American.Music.mp3", out, sizeof out) &&
	      !strcmp(out, "01 American Music.mp3"), "a track keeps its number: got \"%s\"", out);
	CHECK(ml_tidy_file("31..Good.Feeling.(Live.At.The.Boathouse._.1991).mp3", out, sizeof out) &&
	      !strcmp(out, "31 Good Feeling (Live At The Boathouse 1991).mp3"),
	      "and its year: got \"%s\"", out);
	CHECK(ml_tidy_file("Used.To.Be.flac", out, sizeof out) && !strcmp(out, "Used To Be.flac"),
	      "no number: got \"%s\"", out);
	CHECK(!ml_tidy_file("03 High And Dry.mp3", out, sizeof out), "a tidy name is left alone");
	CHECK(!ml_tidy_file("07 R.E.M..mp3", out, sizeof out), "initials are left alone");
	CHECK(!ml_tidy_file("1979.mp3", out, sizeof out), "a number for a name is left alone");
	CHECK(ml_tidy_file("03..Toes.mp3", out, sizeof out) && !strcmp(out, "03 Toes.mp3"),
	      "a one-word track loses its dots: got \"%s\"", out);
	CHECK(ml_tidy_file("03_Toes.mp3", out, sizeof out) && !strcmp(out, "03 Toes.mp3"),
	      "and its underscore: got \"%s\"", out);
	CHECK(!ml_tidy_file("03. Toes.mp3", out, sizeof out), "a number and a dot and a space is left alone");
	CHECK(!ml_tidy_file("03 - Toes.mp3", out, sizeof out), "a number and a dash is left alone");
	CHECK(!ml_tidy_file("1.5.mp3", out, sizeof out), "a number for a title is left alone");
	CHECK(ml_tidy_folder("Violent.Femmes.-.Why.Do.Birds.Sing_._Deluxe.Edition_._2021_.Mp3.320kbps._PMEDIA_._-xpost",
	                     "Violent Femmes", out, sizeof out) &&
	      !strcmp(out, "Why Do Birds Sing Deluxe Edition"), "a release folder: got \"%s\"", out);
	CHECK(!ml_tidy_folder("The Bends", "Radiohead", out, sizeof out), "a tidy folder is left alone");

	/* Names from tags */
	printf("names from tags\n");
	{
		static const struct { const char *in, *want; } cases[] = {
			{ "this charming man (london)", "This Charming Man (London)" },
			{ "waiting For My Ruca", "Waiting For My Ruca" },
			{ "d.J.S", "D.J.S" },
			{ "Don't Stop", "Don't Stop" },
			{ "Pigs on the Wing 1", "Pigs on the Wing 1" },
			{ "RTJ4", "RTJ4" },
			{ "1979", "1979" },
		};
		char s[128];
		size_t i;

		for (i = 0; i < sizeof cases / sizeof cases[0]; i++) {
			snprintf(s, sizeof s, "%s", cases[i].in);
			ml_fix_case(s);
			CHECK(!strcmp(s, cases[i].want), "case of \"%s\": \"%s\", wanted \"%s\"",
			      cases[i].in, s, cases[i].want);
		}
	}
	{
		static const struct { const char *in, *want; } cases[] = {
			{ "AC/DC", "AC-DC" },
			{ "Title: Subtitle", "Title - Subtitle" },
			{ "What Is It?", "What Is It" },
			{ "Say \"Hi\"", "Say 'Hi'" },
			{ "  Spaced   Out  ", "Spaced Out" },
			{ "Ends In Dots...", "Ends In Dots" },
			{ ".hidden", "hidden" },
			{ "A*B<C>D|E", "ABCDE" },
		};
		size_t i;

		for (i = 0; i < sizeof cases / sizeof cases[0]; i++)
			CHECK(ml_safe_name(cases[i].in, out, sizeof out) && !strcmp(out, cases[i].want),
			      "safe \"%s\": \"%s\", wanted \"%s\"", cases[i].in, out, cases[i].want);
		CHECK(!ml_safe_name("???", out, sizeof out), "nothing left: false");
		CHECK(!ml_safe_name("A name too long for it", out, 8), "too long for `out`: false");
	}
	CHECK(ml_tag_file_name(2, "I've Lost My Baby", ".mp3", out, sizeof out) &&
	      !strcmp(out, "02 - I've Lost My Baby.mp3"), "a track from its tags: \"%s\"", out);
	CHECK(ml_tag_file_name(0, "Stop", ".mp3", out, sizeof out) && !strcmp(out, "Stop.mp3"),
	      "no number: \"%s\"", out);
	CHECK(ml_tag_file_name(112, "Long Album", ".flac", out, sizeof out) &&
	      !strcmp(out, "112 - Long Album.flac"), "a three-digit number: \"%s\"", out);
	CHECK(!ml_tag_file_name(3, "??", ".mp3", out, sizeof out), "a title with nothing safe: false");
	{
		static const struct { const char *in, *want; } cases[] = {
			{ "A Cabinet Of Curiosities Disc 1", "A Cabinet Of Curiosities" },
			{ "Some Album (Disc 2)", "Some Album" },
			{ "Some Album [CD1]", "Some Album" },
			{ "Some Album - CD 2", "Some Album" },
			{ "This Charming Man CDM", "This Charming Man" },
			{ "What I Got CDS", "What I Got" },
			{ "Discovery", "Discovery" },
			{ "Disc 1", "Disc 1" },
			{ "Live At The CD Shop", "Live At The CD Shop" },
			{ "Strangeways, Here We Come", "Strangeways, Here We Come" },
		};
		size_t i;

		for (i = 0; i < sizeof cases / sizeof cases[0]; i++)
			CHECK(ml_tag_album_name(cases[i].in, out, sizeof out) && !strcmp(out, cases[i].want),
			      "album \"%s\": \"%s\", wanted \"%s\"", cases[i].in, out, cases[i].want);
	}
}

/* One album's names, for #93: what each file is shown as and renamed to. */
static void album_case(const char *what, const char *const *files, int n,
                       size_t want_shared, const char *const *shown, const char *const *renamed)
{
	char out[256];
	size_t shared = ml_shared_prefix(files, n);
	int i;

	CHECK(shared == want_shared, "%s: %zu bytes shared, wanted %zu", what, shared, want_shared);
	for (i = 0; i < n; i++) {
		ml_track_name_in(files[i], shared, out, sizeof out);
		CHECK(!strcmp(out, shown[i]), "%s: \"%s\" shows as \"%s\", wanted \"%s\"",
		      what, files[i], out, shown[i]);
		if (!renamed) continue;
		if (!ml_tidy_file_in(files[i], shared, out, sizeof out)) snprintf(out, sizeof out, "(unchanged)");
		CHECK(!strcmp(out, renamed[i]), "%s: \"%s\" renames to \"%s\", wanted \"%s\"",
		      what, files[i], out, renamed[i]);
	}
}

/* #93 (asked for by u/Thin-Breadfruit-3892, 2026-11-11): an album whose every
 * file starts the same way, ending in " - ", shows and is tidied without it.
 * The cases are names from real libraries: Eric's (the Zombies, the Hobbit,
 * the Hydrogen Sonata, In C Remixed), and the request's shape on Weezer. */
static void shared_names(void)
{
	printf("an album's shared start\n");
	{
		const char *f[] = { "Weezer - Weezer - 01 - My Name Is Jonas.mp3",
		                    "Weezer - Weezer - 05 - Undone - The Sweater Song.mp3",
		                    "Weezer - Weezer - 10 - Only In Dreams.mp3" };
		const char *show[] = { "My Name Is Jonas", "Undone - The Sweater Song", "Only In Dreams" };
		const char *ren[] = { "01 - My Name Is Jonas.mp3", "05 - Undone - The Sweater Song.mp3",
		                      "10 - Only In Dreams.mp3" };
		album_case("artist, album, number, title", f, 3, strlen("Weezer - Weezer - "), show, ren);
	}
	{
		const char *f[] = { "Weezer - 01 - My Name Is Jonas.mp3", "Weezer - 04 - Buddy Holly.mp3",
		                    "Weezer - 10 - Only In Dreams.mp3" };
		const char *show[] = { "My Name Is Jonas", "Buddy Holly", "Only In Dreams" };
		const char *ren[] = { "01 - My Name Is Jonas.mp3", "04 - Buddy Holly.mp3", "10 - Only In Dreams.mp3" };
		album_case("artist, number, title", f, 3, strlen("Weezer - "), show, ren);
	}
	{
		const char *f[] = { "01 - The Zombies - Care Of Cell 44.mp3", "07 - The Zombies - Changes.mp3",
		                    "12 - The Zombies - Time Of The Season.mp3" };
		const char *show[] = { "Care Of Cell 44", "Changes", "Time Of The Season" };
		const char *ren[] = { "01 - Care Of Cell 44.mp3", "07 - Changes.mp3", "12 - Time Of The Season.mp3" };
		album_case("number, then the artist", f, 3, strlen("The Zombies - "), show, ren);
	}
	{
		const char *f[] = { "JRR Tolkein - The Hobbit 01-01.mp3", "JRR Tolkein - The Hobbit 01-02.mp3",
		                    "JRR Tolkein - The Hobbit 10-21.mp3" };
		const char *show[] = { "The Hobbit 01-01", "The Hobbit 01-02", "The Hobbit 10-21" };
		const char *ren[] = { "The Hobbit 01-01.mp3", "The Hobbit 01-02.mp3", "The Hobbit 10-21.mp3" };
		album_case("a book's author in front", f, 3, strlen("JRR Tolkein - "), show, ren);
	}
	{
		/* Two spaces after the last dash: the second isn't kept to start the
		 * name, where it also kept the dots ("Wizard and Glass", on a card
		 * of Eric's) */
		const char *f[] = { "Author - (Series IV) The Title -  D01.01-16.mp3",
		                    "Author - (Series IV) The Title -  D01.02-16.mp3",
		                    "Author - (Series IV) The Title -  D23.15-15.mp3" };
		const char *show[] = { "D01 01-16", "D01 02-16", "D23 15-15" };
		const char *ren[] = { "D01 01-16.mp3", "D01 02-16.mp3", "D23 15-15.mp3" };
		album_case("a second space after the dash", f, 3, strlen("Author - (Series IV) The Title - "), show, ren);
	}
	{
		const char *f[] = { "The Test Book - 01.mp3", "The Test Book - 02.mp3", "The Test Book - 03.mp3" };
		const char *show[] = { "The Test Book - 01", "The Test Book - 02", "The Test Book - 03" };
		const char *ren[] = { "(unchanged)", "(unchanged)", "(unchanged)" };
		album_case("only a number would be left: kept whole", f, 3, 0, show, ren);
	}
	{
		const char *f[] = { "Weezer - Weezer - 01 - My Name Is Jonas.mp3",
		                    "Weezer - Weezer - 02 - No One Else.mp3", "10 - Only In Dreams.mp3" };
		const char *show[] = { "Weezer - Weezer - 01 - My Name Is Jonas",
		                       "Weezer - Weezer - 02 - No One Else", "Only In Dreams" };
		album_case("one file without it: nothing comes off", f, 3, 0, show, NULL);
	}
	{
		const char *f[] = { "Weezer - Weezer - 05 - Undone - The Sweater Song.mp3" };
		const char *show[] = { "Weezer - Weezer - 05 - Undone - The Sweater Song" };
		album_case("one file alone: nothing to compare", f, 1, 0, show, NULL);
	}
	{
		const char *f[] = { "Hydrogen Sonata disc 01.mp3", "Hydrogen Sonata disc 02.mp3" };
		const char *show[] = { "Hydrogen Sonata disc 01", "Hydrogen Sonata disc 02" };
		album_case("shared, but no \" - \"", f, 2, 0, show, NULL);
	}
	{
		const char *f[] = { "2-01 In C - Extension.mp3", "2-05 In C.mp3", "2-06 In C Remix.mp3" };
		const char *show[] = { "In C - Extension", "In C", "In C Remix" };
		album_case("a \" - \" in one title, not shared", f, 3, 0, show, NULL);
	}
	{
		const char *f[] = { "01 Venus.mp3", "02 Cherry Blossom Girl.mp3" };
		const char *show[] = { "Venus", "Cherry Blossom Girl" };
		album_case("an ordinary album", f, 2, 0, show, NULL);
	}

	printf("a disc and a track\n");
	{
		char out[128];

		ml_track_name("1-01 The System.mp3", out, sizeof out);
		CHECK(!strcmp(out, "The System"), "disc 1, track 1: got \"%s\"", out);
		ml_track_name("2-04 Right Stuff (10_ Version).mp3", out, sizeof out);
		CHECK(!strcmp(out, "Right Stuff (10_ Version)"), "disc 2, track 4: got \"%s\"", out);
		ml_track_name("3-01 It's Still Called The Blues.mp3", out, sizeof out);
		CHECK(!strcmp(out, "It's Still Called The Blues"), "disc 3: got \"%s\"", out);
		ml_track_name("1-800-273-8255.mp3", out, sizeof out);
		CHECK(!strcmp(out, "1-800-273-8255"), "a title of numbers and dashes stays whole: got \"%s\"", out);
		ml_track_name("3-Toes.mp3", out, sizeof out);
		CHECK(!strcmp(out, "Toes"), "a number and a dash, then a name: got \"%s\"", out);
		CHECK(!ml_tidy_file("1-01 The System.mp3", out, sizeof out),
		      "Tidy names leaves a disc and track alone, which keeps them in order");
	}
}

/* One book's names, from its folders and its first file's tags (#103) */
static void book_case(const char *what, const char *folder, const char *author_folder,
                      const char *title, const char *artist, const char *album,
                      const char *album_artist, int files,
                      const char *want_author, const char *want_title, const char *want_sort)
{
	file_tags t;
	ml_book_names b;

	memset(&t, 0, sizeof t);
	if (title) snprintf(t.title, sizeof t.title, "%s", title);
	if (artist) snprintf(t.artist, sizeof t.artist, "%s", artist);
	if (album) snprintf(t.album, sizeof t.album, "%s", album);
	if (album_artist) snprintf(t.album_artist, sizeof t.album_artist, "%s", album_artist);
	ml_book_name(folder, author_folder, (title || artist || album || album_artist) ? &t : NULL,
	             files, &b);
	CHECK(!strcmp(b.author, want_author), "%s: author \"%s\", wanted \"%s\"", what, b.author, want_author);
	CHECK(!strcmp(b.title, want_title), "%s: title \"%s\", wanted \"%s\"", what, b.title, want_title);
	CHECK(!strcmp(b.sort, want_sort), "%s: sorts as \"%s\", wanted \"%s\"", what, b.sort, want_sort);
}

static void series_case(const char *folder, const char *want)
{
	char out[128] = "";
	bool got = ml_book_series(folder, out, sizeof out);

	CHECK(want ? got && !strcmp(out, want) : !got, "\"%s\": series \"%s\", wanted \"%s\"", folder,
	      got ? out : "(none)", want ? want : "(none)");
}

static void label_case(const char *name, const char *path, const char *title, const char *want)
{
	char out[128];
	const char *got = ml_book_label(name, path, title, out, sizeof out);

	CHECK(!strcmp(got, want), "\"%s\" (%s) under \"%s\" is listed \"%s\", wanted \"%s\"", name, path, title,
	      got, want);
}

static void drop_case(const char *name, const char *title, const char *want)
{
	char out[128];
	const char *got = ml_drop_title(name, title, out, sizeof out);

	CHECK(!strcmp(got, want), "\"%s\" under \"%s\" shows \"%s\", wanted \"%s\"", name, title, got, want);
}

/* #103: the names of real books - Eric's three, as their folders and tags are
 * - then each way the rule can go */
static void book_names(void)
{
	printf("a book's series, from its folder\n");
	series_case("Stephen King - 'The Dark Tower', Bk 1 - The Gunslinger  (NMR", "The Dark Tower, Bk 1");
	series_case("Matt Dinniman - Dungeon Crawler Carl, Book 3 - The Dungeon Anarchist's Cookbook",
	            "Dungeon Crawler Carl, Book 3");
	series_case("Author - \"Saga\" Vol. 2 - Title", "Saga Vol. 2");
	series_case("Author - The Hitchhiker's Guide #1 - Title", "The Hitchhiker's Guide #1");
	series_case("Banks, Iain M - Culture 10 - The Hydrogen Sonata", NULL);
	series_case("Bk 1 - Title", NULL);
	series_case("Stephen King - The Stand", NULL);
	printf("a book's tracks as Lore lists them\n");
	label_case("Revival", "Audiobooks/Revival/001 Revival.mp3", "Revival", "001");
	label_case("Revival", "Audiobooks/Revival/124 Revival.mp3", "Revival", "124");
	label_case("The Shining", "Audiobooks/Shining/1-03 The Shining.mp3", "Shining", "1-03");
	label_case("The Hobbit 01-03", "Audiobooks/Hobbit/JRR Tolkien - The Hobbit 01-03.mp3", "The Hobbit", "01-03");
	label_case("Chapter One", "Audiobooks/Book/01 Chapter One.mp3", "The Book", "Chapter One");
	label_case("Revival", "Audiobooks/Revival/Revival.mp3", "Revival", "Revival");
	printf("a book's author and title\n");
	book_case("the Hobbit, by its tags", "JRR Tolkien - The Hobbit", NULL,
	          "The Hobbit 01-01", "JRR Tolkein", "The Hobbit", NULL, 218,
	          "JRR Tolkein", "The Hobbit", "JRR Tolkein");
	book_case("the Hydrogen Sonata, a series in brackets", "Banks, Iain M - Culture 10 - The Hydrogen Sonata", NULL,
	          "Rip as One", "Banks, Iain M", "The Hydrogen Sonata (Culture book 10)", NULL, 14,
	          "Iain M. Banks", "The Hydrogen Sonata", "Banks, Iain M");
	book_case("Dungeon Crawler Carl, a series after a colon",
	          "Dungeon Crawler Carl, Book 3, The Dungeon Anarchists Cookbook - Matt Dinniman", NULL,
	          "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", "Matt Dinniman",
	          "The Dungeon Anarchist's Cookbook: Dungeon Crawler Carl, Book 3", NULL, 1,
	          "Matt Dinniman", "The Dungeon Anarchist's Cookbook", "Matt Dinniman");
	book_case("filed under its author: the folder over the tag", "The Hobbit", "JRR Tolkien",
	          "The Hobbit 01-01", "JRR Tolkein", "The Hobbit", NULL, 218,
	          "JRR Tolkien", "The Hobbit", "JRR Tolkien");
	book_case("the album artist before the artist (a narrator)", "Harry Potter 1", NULL,
	          NULL, "Stephen Fry", "Harry Potter and the Philosopher's Stone", "J.K. Rowling", 17,
	          "J.K. Rowling", "Harry Potter and the Philosopher's Stone", "J.K. Rowling");
	book_case("the artist, when the folder names the artist and not the album artist (a narrator)",
	          "Stephen_King_-_Revival__2015__MP3", NULL,
	          "Revival", "Stephen King", "Revival", "David Nathan", 124,
	          "Stephen King", "Revival", "Stephen King");
	book_case("the album artist, when the folder names both", "David Nathan reads Stephen King - Revival", NULL,
	          "Revival", "Stephen King", "Revival", "David Nathan", 124,
	          "David Nathan", "Revival", "David Nathan");
	book_case("no tags: the title up to a bracket saying what the download was",
	          "Stephen King - 11-22-63  (32 kbps) NMR", NULL, NULL, NULL, NULL, NULL, 30,
	          "Stephen King", "11-22-63", "Stephen King");
	book_case("no tags: a release group's tag in front", "NMR- Stephen King - The Eyes of the Dragon", NULL,
	          NULL, NULL, NULL, NULL, 146, "Stephen King", "The Eyes of the Dragon", "Stephen King");
	book_case("no tags: and a bracket never closed", "Stephen King - The Gunslinger  (NMR", NULL,
	          NULL, NULL, NULL, NULL, 134, "Stephen King", "The Gunslinger", "Stephen King");
	book_case("no tags: a bracket that is part of the title stays", "Andy Weir - The Martian (Classroom Edition) Notes",
	          NULL, NULL, NULL, NULL, NULL, 3, "Andy Weir", "The Martian (Classroom Edition) Notes", "Andy Weir");
	book_case("no tags: author - title", "Ursula K Le Guin - A Wizard of Earthsea", NULL,
	          NULL, NULL, NULL, NULL, 9,
	          "Ursula K Le Guin", "A Wizard of Earthsea", "Ursula K Le Guin");
	book_case("no tags: author - series - title", "Banks, Iain M - Culture 10 - The Hydrogen Sonata", NULL,
	          NULL, NULL, NULL, NULL, 14,
	          "Iain M. Banks", "The Hydrogen Sonata", "Banks, Iain M");
	book_case("no tags and no author", "Beowulf", NULL,
	          NULL, NULL, NULL, NULL, 3,
	          "", "Beowulf", "");
	book_case("a lone file named by its title tag", "dune-rip", NULL,
	          "Dune", "Frank Herbert", NULL, NULL, 1,
	          "Frank Herbert", "Dune", "Frank Herbert");
	book_case("many files' title tags are not the book's", "Banks, Iain M - Culture 10 - The Hydrogen Sonata", NULL,
	          "Rip as One", "Banks, Iain M", NULL, NULL, 14,
	          "Iain M. Banks", "The Hydrogen Sonata", "Banks, Iain M");
	book_case("a subtitle stays", "Yuval Noah Harari - Sapiens", NULL,
	          NULL, "Yuval Noah Harari", "Sapiens: A Brief History of Humankind", NULL, 30,
	          "Yuval Noah Harari", "Sapiens: A Brief History of Humankind", "Yuval Noah Harari");
	book_case("an edition in brackets goes", "Andy Weir - The Martian", NULL,
	          NULL, "Andy Weir", "The Martian (Unabridged)", NULL, 12,
	          "Andy Weir", "The Martian", "Andy Weir");
	book_case("and in square ones", "Andy Weir - Project Hail Mary", NULL,
	          NULL, "Andy Weir", "Project Hail Mary [Unabridged]", NULL, 12,
	          "Andy Weir", "Project Hail Mary", "Andy Weir");
	book_case("a series by volume after a colon", "Brian K Vaughan - Saga", NULL,
	          NULL, "Brian K. Vaughan", "Saga: Vol. 2", NULL, 4,
	          "Brian K. Vaughan", "Saga", "Brian K. Vaughan");
	book_case("a series by number after a colon", "James S A Corey - Leviathan Wakes", NULL,
	          NULL, "James S. A. Corey", "Leviathan Wakes: The Expanse #1", NULL, 20,
	          "James S. A. Corey", "Leviathan Wakes", "James S. A. Corey");
	book_case("a title all in brackets is kept", "Unknown - (untitled)", NULL,
	          NULL, NULL, "(untitled)", NULL, 2,
	          "Unknown", "(untitled)", "Unknown");
	book_case("spaces round a tag come off", "x", NULL,
	          NULL, "  Matt Dinniman ", "  Carl's Doomsday Scenario ", NULL, 1,
	          "Matt Dinniman", "Carl's Doomsday Scenario", "Matt Dinniman");
	/* The rule's one known failure, kept here so a change to it is seen: a
	 * folder named title first, with no tags to say otherwise, reads
	 * backwards. Tags, or an author folder, put it right. */
	book_case("known: no tags, the author last in the folder's name",
	          "Dungeon Crawler Carl, Book 3, The Dungeon Anarchists Cookbook - Matt Dinniman", NULL,
	          NULL, NULL, NULL, NULL, 1,
	          "Dungeon Crawler Carl, Book 3, The Dungeon Anarchists Cookbook", "Matt Dinniman",
	          "Dungeon Crawler Carl, Book 3, The Dungeon Anarchists Cookbook");

	printf("\"Last, First\" turned round\n");
	book_case("surname, names, an initial", "x", NULL, NULL, "Banks, Iain M", "B", NULL, 2,
	          "Iain M. Banks", "B", "Banks, Iain M");
	book_case("an initial already dotted", "x", NULL, NULL, "Banks, Iain M.", "B", NULL, 2,
	          "Iain M. Banks", "B", "Banks, Iain M.");
	book_case("a surname with a particle", "x", NULL, NULL, "Le Guin, Ursula K", "B", NULL, 2,
	          "Ursula K. Le Guin", "B", "Le Guin, Ursula K");
	book_case("van, two initials", "x", NULL, NULL, "van Vogt, A E", "B", NULL, 2,
	          "A. E. van Vogt", "B", "van Vogt, A E");
	book_case("dotted initials run together", "x", NULL, NULL, "Tolkien, J.R.R.", "B", NULL, 2,
	          "J.R.R. Tolkien", "B", "Tolkien, J.R.R.");
	book_case("one name after the comma", "x", NULL, NULL, "Dumas, Alexandre", "B", NULL, 2,
	          "Alexandre Dumas", "B", "Dumas, Alexandre");
	book_case("two authors stay as written", "x", NULL, NULL, "Neil Gaiman, Terry Pratchett", "B", NULL, 2,
	          "Neil Gaiman, Terry Pratchett", "B", "Neil Gaiman, Terry Pratchett");
	book_case("three authors stay", "x", NULL, NULL, "Stephen King, Owen King, Peter Straub", "B", NULL, 2,
	          "Stephen King, Owen King, Peter Straub", "B", "Stephen King, Owen King, Peter Straub");
	book_case("two words before the comma, not a particle", "x", NULL, NULL, "Martin Jr., George", "B", NULL, 2,
	          "Martin Jr., George", "B", "Martin Jr., George");
	book_case("an ampersand stays", "x", NULL, NULL, "Pratchett, Terry & Gaiman, Neil", "B", NULL, 2,
	          "Pratchett, Terry & Gaiman, Neil", "B", "Pratchett, Terry & Gaiman, Neil");
	book_case("more than three names after the comma stay", "x", NULL, NULL, "Smith, A B C D", "B", NULL, 2,
	          "Smith, A B C D", "B", "Smith, A B C D");
	book_case("an author folder is turned round too", "The Hydrogen Sonata", "Banks, Iain M",
	          NULL, NULL, NULL, NULL, 14,
	          "Iain M. Banks", "The Hydrogen Sonata", "Banks, Iain M");

	printf("a file's name under its book's title\n");
	drop_case("The Hobbit 01-03", "The Hobbit", "01-03");
	drop_case("Hydrogen Sonata disc 03", "The Hydrogen Sonata", "disc 03");
	drop_case("Beowulf 03", "Beowulf", "03");
	drop_case("THE HOBBIT - 02", "The Hobbit", "02");
	drop_case("A Wizard of Earthsea 1", "Wizard of Earthsea", "1");
	drop_case("Dune: Part 2", "Dune", "Part 2");
	drop_case("Part One - Dune", "Dune", "Part One - Dune");
	drop_case("The Hobbitses 03", "The Hobbit", "The Hobbitses 03");
	drop_case("The Hobbit", "The Hobbit", "The Hobbit");
	drop_case("Chapter 1", "", "Chapter 1");
}

static void scan(void)
{
	ml_lib l;
	char base[512], want[512];
	int bends, bends2, pod, i;

	printf("the folder\n");
	dir("Radiohead");
	dir("Radiohead/The Bends");
	dir("Radiohead/The Bends 2");
	dir("Radiohead/.media");
	dir("Podcast");
	dir("Empty");
	touch("Radiohead/The Bends/02 Bones.mp3");
	touch("Radiohead/The Bends/01 Planet Telex.mp3");
	touch("Radiohead/The Bends/._01 Planet Telex.mp3");   /* AppleDouble */
	touch("Radiohead/The Bends/notes.txt");
	touch("Radiohead/The Bends 2/01 Bonus.mp3");
	touch("Radiohead/.media/The Bends.jpg");               /* a cover, not an album */
	touch("Podcast/ep1.mp3");
	touch("loose.mp3");                                   /* under the root: no album */
	dir("Singles");                                       /* where the launcher moves it */
	touch("Singles/A Single.mp3");

	CHECK(ml_scan(root, &l), "a folder that is there scans");
	CHECK(l.nartists == 3, "two artists with music and Singles, not the empty one: %d",
	      l.nartists);
	CHECK(l.nalbums == 4, "three albums and Singles, and .media is not one: %d", l.nalbums);
	CHECK(l.ntracks == 5, "five tracks, no AppleDouble, no text, nothing loose: %d",
	      l.ntracks);

	printf("Singles\n");
	{
		int s = album_named(&l, ML_SINGLES);

		CHECK(s >= 0 && l.albums[s].singles && !l.albums[s].book,
		      "Music/Singles is an album marked as Singles");
		CHECK(album_named(&l, "The Bends") >= 0 &&
		      !l.albums[album_named(&l, "The Bends")].singles,
		      "and no other album is");
	}

	bends  = album_named(&l, "The Bends");
	bends2 = album_named(&l, "The Bends 2");
	pod    = album_named(&l, "Podcast");
	CHECK(bends >= 0 && bends2 >= 0 && pod >= 0, "the albums are named by folder");
	if (bends < 0 || bends2 < 0 || pod < 0) { ml_free(&l); return; }
	CHECK(l.albums[bends].n == 2, "The Bends has two tracks: %d", l.albums[bends].n);
	CHECK(!strcmp(l.tracks[l.albums[bends].first].name, "Planet Telex"),
	      "sorted by file name, shown without the number: \"%s\"",
	      l.tracks[l.albums[bends].first].name);

	printf("which album a track is in\n");
	CHECK(ml_album_of(&l, "Radiohead/The Bends/02 Bones.mp3") == bends,
	      "a track in The Bends");
	CHECK(ml_album_of(&l, "Radiohead/The Bends 2/01 Bonus.mp3") == bends2,
	      "a folder whose name starts with another's is its own album");
	CHECK(ml_album_of(&l, "Podcast/ep1.mp3") == pod, "the flat shape");
	CHECK(ml_album_of(&l, "Radiohead/Pablo Honey/01 You.mp3") == -1,
	      "a folder the scan never saw");
	CHECK(ml_album_of(&l, "") == -1, "nothing playing");

	printf("where covers are kept\n");
	ml_cover_base(root, &l, bends, base, sizeof base);
	snprintf(want, sizeof want, "%s/Radiohead/.media/The Bends", root);
	CHECK(!strcmp(base, want), "beside the album: got %s", base);
	ml_cover_base(root, &l, pod, base, sizeof base);
	snprintf(want, sizeof want, "%s/.media/Podcast", root);
	CHECK(!strcmp(base, want), "under the root for the flat shape: got %s", base);
	ml_cover_base(root, &l, l.nalbums, base, sizeof base);
	CHECK(base[0] == '\0', "no album, no path");

	for (i = 0; i < l.ntracks; i++)
		CHECK(l.tracks[i].path[0] != '/', "paths are relative: %s", l.tracks[i].path);
	ml_free(&l);
}

/* The shelf's two orders, on a folder where they differ: two artists with a
 * "Greatest Hits" each, and an album named in lower case, which has to sort
 * where its letters say and not after every capital. */
static void orders(void)
{
	static const char *const want[] = {
		"amnesiac", "Greatest Hits", "Greatest Hits", "Parklife", "The Bends"
	};
	char sub[300];
	ml_lib l;
	int out[8], k;

	printf("the shelf's orders\n");
	CHECK(ml_order_index("album") == ML_BY_ALBUM, "album is stored as \"album\"");
	CHECK(ml_order_index("artist") == ML_BY_ARTIST, "artist as \"artist\"");
	CHECK(ml_order_index("name") == ML_BY_ARTIST && ml_order_index(NULL) == ML_BY_ARTIST,
	      "anything else is the folder's own order");
	CHECK(!strcmp(ml_order_label(ML_BY_ALBUM, false), "Album") &&
	      !strcmp(ml_order_label(ML_BY_ARTIST, false), "Artist"), "what the menu says");
	CHECK(!strcmp(ml_order_label(ML_BY_ALBUM, true), "Title") &&
	      !strcmp(ml_order_label(ML_BY_ARTIST, true), "Author"),
	      "and what it says on the books");
	CHECK(!strcmp(ml_order_name((ml_order)ML_ORDERS), "artist"),
	      "a number out of range reads as the first order, not past the table");

	dir("o");
	dir("o/Blur");
	dir("o/Blur/Parklife");
	dir("o/Blur/Greatest Hits");
	dir("o/Queen");
	dir("o/Queen/Greatest Hits");
	dir("o/Radiohead");
	dir("o/Radiohead/The Bends");
	dir("o/Radiohead/amnesiac");
	touch("o/Blur/Parklife/01 Girls And Boys.mp3");
	touch("o/Blur/Greatest Hits/01 Beetlebum.mp3");
	touch("o/Queen/Greatest Hits/01 Bohemian Rhapsody.mp3");
	touch("o/Radiohead/The Bends/01 Planet Telex.mp3");
	touch("o/Radiohead/amnesiac/01 Packt.mp3");
	snprintf(sub, sizeof sub, "%s/o", root);
	CHECK(ml_scan(sub, &l) && l.nalbums == 5, "five albums: %d", l.nalbums);
	if (l.nalbums != 5) { ml_free(&l); return; }

	CHECK(ml_shelf_order(&l, ML_BY_ARTIST, false, NULL, out) == 5, "every album is music");
	for (k = 0; k < 5; k++)
		CHECK(out[k] == k, "by artist is the scan's order: card %d is album %d", k, out[k]);

	ml_shelf_order(&l, ML_BY_ALBUM, false, NULL, out);
	for (k = 0; k < 5; k++)
		CHECK(!strcmp(l.albums[out[k]].name, want[k]),
		      "by album, card %d: want %s, got %s", k, want[k], l.albums[out[k]].name);
	CHECK(!strncmp(l.tracks[l.albums[out[1]].first].path, "Blur/", 5) &&
	      !strncmp(l.tracks[l.albums[out[2]].first].path, "Queen/", 6),
	      "two of one title go in their artists' order");
	CHECK(ml_shelf_order(&l, ML_BY_ALBUM, true, NULL, out) == 0, "and none is a book");
	ml_free(&l);
}

/* A card's two folders read as one library, the books marked: what Muse's
 * shelf filters on, and what the launcher resumes. Then the pictures a folder
 * carries, which is where a book's cover usually is. */
static void card(void)
{
	char c[300], img[600], want[600];
	ml_lib l;
	int out[8], dcc, hs, n;

	printf("a card's Music and Audiobooks\n");
	dir("card");
	dir("card/Music");
	dir("card/Music/Blur");
	dir("card/Music/Blur/Parklife");
	touch("card/Music/Blur/Parklife/01 Girls And Boys.mp3");
	touch("card/Music/Blur/Parklife/cover.JPG");
	dir("card/Audiobooks");
	dir("card/Audiobooks/Dungeon Crawler Carl 3");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.m4b");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.jpg");
	touch("card/Audiobooks/Dungeon Crawler Carl 3/Book 3.cue");
	dir("card/Audiobooks/Banks");
	dir("card/Audiobooks/Banks/The Hydrogen Sonata");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/disc 02.mp3");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/disc 01.mp3");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/back.jpg");
	touch("card/Audiobooks/Banks/The Hydrogen Sonata/front.jpg");
	snprintf(c, sizeof c, "%s/card", root);

	CHECK(ml_scan_card(c, &l), "a card with both folders scans");
	CHECK(l.nalbums == 3 && ml_count(&l, false) == 1 && ml_count(&l, true) == 2,
	      "one album and two books: %d, %d, %d", l.nalbums, ml_count(&l, false),
	      ml_count(&l, true));
	dcc = album_named(&l, "Dungeon Crawler Carl 3");
	hs  = album_named(&l, "The Hydrogen Sonata");
	CHECK(dcc >= 0 && hs >= 0, "books named by folder, in both shapes");
	if (dcc < 0 || hs < 0) { ml_free(&l); return; }
	CHECK(l.albums[dcc].book && l.albums[hs].book && !l.albums[album_named(&l, "Parklife")].book,
	      "the books are marked, the album is not");
	CHECK(!strcmp(l.tracks[l.albums[hs].first].path,
	              "Audiobooks/Banks/The Hydrogen Sonata/disc 01.mp3"),
	      "paths are relative to the card: %s", l.tracks[l.albums[hs].first].path);
	CHECK(ml_album_of(&l, "Audiobooks/Dungeon Crawler Carl 3/Book 3.m4b") == dcc,
	      "which book a file is in");
	n = ml_shelf_order(&l, ML_BY_ARTIST, true, NULL, out);
	CHECK(n == 2 && out[0] == hs && out[1] == dcc,
	      "the book shelf is the books alone, by author: %d", n);
	CHECK(ml_shelf_order(&l, ML_BY_ARTIST, false, NULL, out) == 1, "the music shelf the album alone");

	printf("books in order by their names\n");
	{
		ml_book_names names[8];

		memset(names, 0, sizeof names);
		ml_book_name("The Hydrogen Sonata", "Banks", NULL, 2, &names[hs]);
		ml_book_name("Dungeon Crawler Carl 3", NULL, NULL, 1, &names[dcc]);
		n = ml_shelf_order(&l, ML_BY_ARTIST, true, names, out);
		CHECK(n == 2 && out[0] == hs && out[1] == dcc,
		      "by author, a book with none after the rest: %d, %d", out[0], out[1]);
		n = ml_shelf_order(&l, ML_BY_ALBUM, true, names, out);
		CHECK(n == 2 && out[0] == dcc && out[1] == hs, "by title: %d, %d", out[0], out[1]);
		snprintf(names[dcc].sort, sizeof names[dcc].sort, "Adams, Douglas");
		snprintf(names[hs].sort, sizeof names[hs].sort, "Zola, Emile");
		n = ml_shelf_order(&l, ML_BY_ARTIST, true, names, out);
		CHECK(n == 2 && out[0] == dcc && out[1] == hs,
		      "by the sort, not the folders' order: %d, %d", out[0], out[1]);
	}

	ml_cover_base(c, &l, dcc, img, sizeof img);
	snprintf(want, sizeof want, "%s/Audiobooks/.media/Dungeon Crawler Carl 3", c);
	CHECK(!strcmp(img, want), "a book's cover is kept like an album's: %s", img);

	printf("pictures in a folder\n");
	snprintf(want, sizeof want, "%s/Audiobooks/Dungeon Crawler Carl 3/Book 3.jpg", c);
	CHECK(ml_folder_image(c, &l, dcc, img, sizeof img) && !strcmp(img, want),
	      "the only picture, whatever it is called: %s", img);
	snprintf(want, sizeof want, "%s/Music/Blur/Parklife/cover.JPG", c);
	CHECK(ml_folder_image(c, &l, album_named(&l, "Parklife"), img, sizeof img) &&
	      !strcmp(img, want), "cover, in any case: %s", img);
	CHECK(!ml_folder_image(c, &l, hs, img, sizeof img),
	      "two pictures and neither named cover: no guess");
	ml_free(&l);

	printf("an album's shared start, scanned\n");
	snprintf(c, sizeof c, "%s/shared", root);
	mkdir(c, 0755);
	dir("shared/Music");
	dir("shared/Music/Weezer");
	dir("shared/Music/Weezer/Weezer");
	touch("shared/Music/Weezer/Weezer/Weezer - Weezer - 01 - My Name Is Jonas.mp3");
	touch("shared/Music/Weezer/Weezer/Weezer - Weezer - 04 - Buddy Holly.mp3");
	CHECK(ml_scan_card(c, &l), "a card with one album scans");
	CHECK(l.ntracks == 2 && !strcmp(l.tracks[0].name, "My Name Is Jonas") &&
	      !strcmp(l.tracks[1].name, "Buddy Holly"),
	      "the shelf shows the titles alone: \"%s\", \"%s\"",
	      l.ntracks > 0 ? l.tracks[0].name : "", l.ntracks > 1 ? l.tracks[1].name : "");
	ml_free(&l);

	snprintf(c, sizeof c, "%s/nothing", root);
	CHECK(!ml_scan_card(c, &l), "a card with neither folder does not scan");
	ml_free(&l);
}

/* ---- read-along books (#102) ---------------------------------------------- */

/* A small EPUB at `rel`, every part stored: the package names `audio` (hrefs
 * from the package's folder, in that order) and, when `timed`, gives its one
 * chapter an overlay. The scan reads only the package, so the audio is a few
 * bytes standing in for it. */
static void put_le(FILE *f, unsigned long v, int bytes)
{
	while (bytes--) { fputc((int)(v & 255), f); v >>= 8; }
}

/* The next epub_at marks its audio as deflated (method 8), as an EPUB that
 * packs its audio would: the scan reads only that it is, never the bytes */
static bool audio_packed;

static void epub_at(const char *rel, const char *const *audio, int naudio, bool timed)
{
	static const char *container =
		"<container version=\"1.0\" xmlns=\"urn:oasis:names:tc:opendocument:xmlns:container\">"
		"<rootfiles><rootfile full-path=\"OEBPS/content.opf\"/></rootfiles></container>";
	char opf[2048], names[8][128], p[512];
	const char *data[8];
	unsigned long at[8];
	size_t k;
	int n = 0, i;
	FILE *f;

	k = (size_t)snprintf(opf, sizeof opf,
		"<package xmlns=\"http://www.idpf.org/2007/opf\" version=\"3.0\"><metadata "
		"xmlns:dc=\"http://purl.org/dc/elements/1.1/\"><dc:title>A Read-Along Book</dc:title>"
		"<dc:creator>Some Author</dc:creator></metadata><manifest>"
		"<item id=\"c1\" href=\"Text/ch1.xhtml\" media-type=\"application/xhtml+xml\"%s/>"
		"<item id=\"ov1\" href=\"MediaOverlays/ch1.smil\" media-type=\"application/smil+xml\"/>",
		timed ? " media-overlay=\"ov1\"" : "");
	for (i = 0; i < naudio; i++)
		k += (size_t)snprintf(opf + k, sizeof opf - k,
			"<item id=\"a%d\" href=\"%s\" media-type=\"audio/mp4\"/>", i, audio[i]);
	snprintf(opf + k, sizeof opf - k, "</manifest><spine><itemref idref=\"c1\"/></spine></package>");

	snprintf(names[n], sizeof names[n], "mimetype");             data[n++] = "application/epub+zip";
	snprintf(names[n], sizeof names[n], "META-INF/container.xml"); data[n++] = container;
	snprintf(names[n], sizeof names[n], "OEBPS/content.opf");    data[n++] = opf;
	snprintf(names[n], sizeof names[n], "OEBPS/Text/ch1.xhtml"); data[n++] = "<p id=\"s1\">Words.</p>";
	snprintf(names[n], sizeof names[n], "OEBPS/MediaOverlays/ch1.smil");
	data[n++] = "<smil><body><par><text src=\"../Text/ch1.xhtml#s1\"/>"
	            "<audio src=\"../Audio/00001-00001.mp4\" clipBegin=\"0s\" clipEnd=\"1s\"/></par></body></smil>";
	for (i = 0; i < naudio && n < 8; i++) {
		snprintf(names[n], sizeof names[n], "OEBPS/%s", audio[i]);
		data[n++] = "not really audio";
	}

	snprintf(p, sizeof p, "%s/%s", root, rel);
	if (!(f = fopen(p, "wb"))) { perror(p); return; }
	for (i = 0; i < n; i++) {
		size_t len = strlen(data[i]), nl = strlen(names[i]);

		unsigned long method = audio_packed && !strncmp(names[i], "OEBPS/Audio/", 12) ? 8 : 0;

		at[i] = (unsigned long)ftell(f);
		put_le(f, 0x04034b50, 4); put_le(f, 20, 2); put_le(f, 0, 2); put_le(f, method, 2);
		put_le(f, 0, 4); put_le(f, crc32(0, (const unsigned char *)data[i], (uInt)len), 4);
		put_le(f, len, 4); put_le(f, len, 4); put_le(f, nl, 2); put_le(f, 0, 2);
		fwrite(names[i], 1, nl, f);
		fwrite(data[i], 1, len, f);
	}
	{
		unsigned long cd = (unsigned long)ftell(f), end;

		for (i = 0; i < n; i++) {
			size_t len = strlen(data[i]), nl = strlen(names[i]);

			unsigned long method = audio_packed && !strncmp(names[i], "OEBPS/Audio/", 12) ? 8 : 0;

			put_le(f, 0x02014b50, 4); put_le(f, 20, 2); put_le(f, 20, 2); put_le(f, 0, 2);
			put_le(f, method, 2); put_le(f, 0, 4);
			put_le(f, crc32(0, (const unsigned char *)data[i], (uInt)len), 4);
			put_le(f, len, 4); put_le(f, len, 4); put_le(f, nl, 2);
			put_le(f, 0, 2); put_le(f, 0, 2); put_le(f, 0, 2); put_le(f, 0, 2);
			put_le(f, 0, 4); put_le(f, at[i], 4);
			fwrite(names[i], 1, nl, f);
		}
		end = (unsigned long)ftell(f);
		put_le(f, 0x06054b50, 4); put_le(f, 0, 2); put_le(f, 0, 2);
		put_le(f, (unsigned long)n, 2); put_le(f, (unsigned long)n, 2);
		put_le(f, end - cd, 4); put_le(f, cd, 4); put_le(f, 0, 2);
	}
	fclose(f);
	audio_packed = false;
}

static const char *track_path(const ml_lib *l, int al, int i)
{
	return al >= 0 && i < l->albums[al].n ? l->tracks[l->albums[al].first + i].path : "";
}

/* An EPUB 3 with media overlays in a book's folder is the book: Storyteller
 * writes the audio inside it, cut at the audiobook's chapters and named in
 * the order it plays ("00001-00001.mp4", "00001-00002.mp4"), so its tracks
 * are those files in name order, as paths through the .epub, which is a file
 * and so cannot be a folder of the same name. */
static void read_along(void)
{
	static const char *const storyteller[] = {      /* the manifest's order is not the play order */
		"Audio/00001-00002.mp4", "Audio/00001-00001.mp4", "Audio/00002-00001.mp4",
	};
	static const char *const one[] = { "Audio/00001-00001.mp4" };
	char c[300], img[600], want[600];
	ml_lib l;
	int ra, au, both, plain, two, odd, n;

	printf("read-along books\n");
	dir("ra");
	dir("ra/Music");
	dir("ra/Music/Album");
	epub_at("ra/Music/Album/In Music.epub", one, 1, true);  /* Music is not books */
	dir("ra/Audiobooks");
	dir("ra/Audiobooks/Read Along");
	epub_at("ra/Audiobooks/Read Along/Read Along.epub", storyteller, 3, true);
	touch("ra/Audiobooks/Read Along/._Read Along.epub");         /* AppleDouble */
	touch("ra/Audiobooks/Read Along/cover.jpg");
	dir("ra/Audiobooks/Some Author");
	dir("ra/Audiobooks/Some Author/Second Book");
	epub_at("ra/Audiobooks/Some Author/Second Book/Second.epub", one, 1, true);
	dir("ra/Audiobooks/Both");                                   /* the audiobook beside it */
	epub_at("ra/Audiobooks/Both/Both.epub", storyteller, 3, true);
	touch("ra/Audiobooks/Both/Both 01.mp3");
	touch("ra/Audiobooks/Both/Both 02.mp3");
	dir("ra/Audiobooks/Plain");                                  /* an ebook with no timing */
	epub_at("ra/Audiobooks/Plain/Plain.epub", one, 1, false);
	touch("ra/Audiobooks/Plain/Plain 01.mp3");
	dir("ra/Audiobooks/Untimed");
	epub_at("ra/Audiobooks/Untimed/Untimed.epub", one, 1, false);
	dir("ra/Audiobooks/No Audio");
	epub_at("ra/Audiobooks/No Audio/No Audio.epub", NULL, 0, true);
	dir("ra/Audiobooks/Packed");                                 /* its audio deflated */
	audio_packed = true;
	epub_at("ra/Audiobooks/Packed/Packed.epub", storyteller, 3, true);
	dir("ra/Audiobooks/Broken");
	touch("ra/Audiobooks/Broken/Broken.epub");                   /* empty: no zip */
	dir("ra/Audiobooks/Broken Beside");
	touch("ra/Audiobooks/Broken Beside/Broken Beside.epub");
	touch("ra/Audiobooks/Broken Beside/Broken Beside 01.mp3");
	dir("ra/Audiobooks/Two");                                    /* two timed: the first by name */
	epub_at("ra/Audiobooks/Two/B.epub", storyteller, 3, true);
	epub_at("ra/Audiobooks/Two/A.epub", one, 1, true);
	epub_at("ra/Audiobooks/Loose.epub", storyteller, 3, true);   /* a book needs a folder */
	dir("ra/Audiobooks/Odd.epub");                               /* a folder, named like one */
	touch("ra/Audiobooks/Odd.epub/01 Odd.mp3");
	snprintf(c, sizeof c, "%s/ra", root);

	CHECK(ml_scan_card(c, &l), "a card with read-along books scans");
	ra    = album_named(&l, "Read Along");
	au    = album_named(&l, "Second Book");
	both  = album_named(&l, "Both");
	plain = album_named(&l, "Plain");
	two   = album_named(&l, "Two");
	odd   = ml_album_of(&l, "Audiobooks/Odd.epub/01 Odd.mp3");  /* shown "Odd epub" */
	CHECK(ml_count(&l, false) == 0, "an EPUB in Music is no album: %d", ml_count(&l, false));
	CHECK(ml_count(&l, true) == 7,
	      "seven books, none for an untimed EPUB alone, one with no audio, one with its audio "
	      "packed, a damaged one, or one straight in Audiobooks: %d", ml_count(&l, true));
	CHECK(ml_album_of(&l, "Audiobooks/Loose.epub/OEBPS/Audio/00001-00001.mp4") == -1,
	      "a read-along EPUB needs a folder of its own, as a book's audio does");
	CHECK(album_named(&l, "Untimed") < 0 && album_named(&l, "No Audio") < 0 &&
	      album_named(&l, "Broken") < 0, "those three are not on the shelf");
	CHECK(album_named(&l, "Packed") < 0,
	      "nor one whose audio is packed in its EPUB, which nothing here unpacks");
	CHECK(ra >= 0 && au >= 0 && both >= 0 && plain >= 0 && two >= 0 && odd >= 0,
	      "the books are named by folder: %d %d %d %d %d %d", ra, au, both, plain, two, odd);
	if (ra < 0 || au < 0 || both < 0 || plain < 0 || two < 0 || odd < 0) { ml_free(&l); return; }

	CHECK(l.albums[ra].book && l.albums[ra].n == 3, "a timed EPUB alone is a book of its audio: %d",
	      l.albums[ra].n);
	CHECK(!strcmp(track_path(&l, ra, 0), "Audiobooks/Read Along/Read Along.epub/OEBPS/Audio/00001-00001.mp4") &&
	      !strcmp(track_path(&l, ra, 1), "Audiobooks/Read Along/Read Along.epub/OEBPS/Audio/00001-00002.mp4") &&
	      !strcmp(track_path(&l, ra, 2), "Audiobooks/Read Along/Read Along.epub/OEBPS/Audio/00002-00001.mp4"),
	      "in name order, as paths through the EPUB: %s, %s, %s",
	      track_path(&l, ra, 0), track_path(&l, ra, 1), track_path(&l, ra, 2));
	CHECK(l.albums[au].book && l.albums[au].n == 1, "filed under an author, the same: %d", l.albums[au].n);
	{
		int r;

		for (r = 0; r < l.nartists; r++)
			if (au >= l.artists[r].first && au < l.artists[r].first + l.artists[r].n) break;
		CHECK(r < l.nartists && !strcmp(l.artists[r].name, "Some Author"),
		      "its author's folder is its artist: %s", r < l.nartists ? l.artists[r].name : "");
	}
	CHECK(l.albums[both].n == 3 &&
	      !strcmp(track_path(&l, both, 0), "Audiobooks/Both/Both.epub/OEBPS/Audio/00001-00001.mp4"),
	      "audio beside a timed EPUB is left out, the EPUB's played: %d, %s",
	      l.albums[both].n, track_path(&l, both, 0));
	CHECK(l.albums[plain].n == 1 && !strcmp(track_path(&l, plain, 0), "Audiobooks/Plain/Plain 01.mp3"),
	      "an untimed EPUB beside audio changes nothing: %d, %s", l.albums[plain].n, track_path(&l, plain, 0));
	n = album_named(&l, "Broken Beside");
	CHECK(n >= 0 && l.albums[n].n == 1 &&
	      !strcmp(track_path(&l, n, 0), "Audiobooks/Broken Beside/Broken Beside 01.mp3"),
	      "nor does a damaged one: %s", n >= 0 ? track_path(&l, n, 0) : "");
	CHECK(l.albums[two].n == 1 &&
	      !strcmp(track_path(&l, two, 0), "Audiobooks/Two/A.epub/OEBPS/Audio/00001-00001.mp4"),
	      "two timed EPUBs in a folder: the first by name: %s", track_path(&l, two, 0));
	CHECK(l.albums[odd].n == 1 && !strcmp(track_path(&l, odd, 0), "Audiobooks/Odd.epub/01 Odd.mp3"),
	      "a folder named like an EPUB is a folder: %s", track_path(&l, odd, 0));

	printf("which read-along book a track is in\n");
	CHECK(ml_album_of(&l, "Audiobooks/Read Along/Read Along.epub/OEBPS/Audio/00002-00001.mp4") == ra,
	      "a file inside the EPUB");
	CHECK(ml_album_of(&l, "Audiobooks/Both/Both 01.mp3") == -1, "the audio left out of it is in none");

	printf("a read-along book's covers\n");
	ml_cover_base(c, &l, ra, img, sizeof img);
	snprintf(want, sizeof want, "%s/Audiobooks/.media/Read Along", c);
	CHECK(!strcmp(img, want), "kept beside the book's folder, not inside the EPUB: %s", img);
	ml_cover_base(c, &l, au, img, sizeof img);
	snprintf(want, sizeof want, "%s/Audiobooks/Some Author/.media/Second Book", c);
	CHECK(!strcmp(img, want), "and under its author: %s", img);
	snprintf(want, sizeof want, "%s/Audiobooks/Read Along/cover.jpg", c);
	CHECK(ml_folder_image(c, &l, ra, img, sizeof img) && !strcmp(img, want),
	      "a picture in the book's folder: %s", img);

	printf("a read-along book's folder, as the transfer page asks\n");
	snprintf(want, sizeof want, "%s/Audiobooks/Read Along", c);
	CHECK(ml_read_along_in(want), "a timed EPUB in it");
	snprintf(want, sizeof want, "%s/Audiobooks/Two", c);
	CHECK(ml_read_along_in(want), "two of them");
	snprintf(want, sizeof want, "%s/Audiobooks/Plain", c);
	CHECK(!ml_read_along_in(want), "an untimed EPUB is not one");
	snprintf(want, sizeof want, "%s/Audiobooks/Broken", c);
	CHECK(!ml_read_along_in(want), "nor a damaged one");
	snprintf(want, sizeof want, "%s/Audiobooks/Some Author", c);
	CHECK(!ml_read_along_in(want), "nor an author's folder of books");
	ml_free(&l);
}

/* An album's files after ml_tag_order, as one string to compare */
static void order_case(const char *what, const char *const *names_in, const int *disc,
                       const int *track, int n, bool taken, const char *want)
{
	char *files[16], got[512] = "";
	bool used;
	int i;

	for (i = 0; i < n; i++) files[i] = (char *)names_in[i];
	used = ml_tag_order(files, disc, track, n);
	for (i = 0; i < n; i++) {
		if (i) strcat(got, " ");
		strcat(got, files[i]);
	}
	CHECK(used == taken, "%s: the tags' order %s taken", what, used ? "was" : "was not");
	CHECK(!strcmp(got, want), "%s: got \"%s\", wanted \"%s\"", what, got, want);
}

/* An album in its tags' order, or in its names' (#114) */
static void tag_order(void)
{
	static const char *const five[] = { "a", "b", "c", "d", "e" };
	static const int none[5] = { 0 };

	printf("an album's order from its tags\n");
	{
		const int track[] = { 3, 1, 5, 2, 4 };
		const int disc[]  = { 1, 1, 1, 1, 1 };

		order_case("every file numbered", five, disc, track, 5, true, "b d a e c");
		order_case("numbered, no disc given", five, none, track, 5, true, "b d a e c");
	}
	{
		const int track[] = { 1, 2, 1, 2, 3 };
		const int disc[]  = { 2, 2, 1, 1, 1 };
		const int some[]  = { 2, 2, 0, 0, 0 };

		order_case("two discs", five, disc, track, 5, true, "c d e a b");
		order_case("a disc given only on the second", five, some, track, 5, true, "c d e a b");
	}
	{
		const int track[] = { 1, 2, 3, 4, 5 };

		order_case("already in order", five, none, track, 5, true, "a b c d e");
	}
	{
		const int track[] = { 3, 1, 0, 2, 4 };

		order_case("one file with no number", five, none, track, 5, false, "a b c d e");
		order_case("no file with a number", five, none, none, 5, false, "a b c d e");
	}
	{
		const int track[] = { 3, 1, 3, 2, 4 };
		const int disc[]  = { 1, 1, 2, 1, 1 };
		const int twice[] = { 1, 1, 0, 1, 1 };

		order_case("a number on two discs", five, disc, track, 5, true, "b d a e c");
		order_case("a number twice on one disc", five, twice, track, 5, false, "a b c d e");
		order_case("a number twice, no discs", five, none, track, 5, false, "a b c d e");
	}
	{
		const int track[] = { 7 };

		order_case("one file", five, none, track, 1, true, "a");
		order_case("no files", five, none, none, 0, false, "");
	}
}

/* The same through a library: the tracks themselves move, names and all,
 * and no other album's do */
static void album_tag_order(void)
{
	static const char *const files[] = { "a.mp3", "b.mp3", "c.mp3" };
	const int none[] = { 0, 0, 0 }, track[] = { 2, 3, 1 }, twice[] = { 2, 2, 1 };
	ml_lib l;
	int al = -1, other = -1, i;
	char got[64] = "";

	printf("an album's tracks moved into its tags' order\n");
	dir("order");
	dir("order/Artist");
	dir("order/Artist/Album");
	dir("order/Artist/Other");
	for (i = 0; i < 3; i++) {
		char rel[128];

		snprintf(rel, sizeof rel, "order/Artist/Album/%s", files[i]);
		touch(rel);
		snprintf(rel, sizeof rel, "order/Artist/Other/%s", files[i]);
		touch(rel);
	}
	{
		char at[512];

		snprintf(at, sizeof at, "%s/order", root);
		CHECK(ml_scan(at, &l), "the folder scans");
	}
	for (i = 0; i < l.nalbums; i++) {
		if (!strcmp(l.albums[i].name, "Album")) al = i;
		if (!strcmp(l.albums[i].name, "Other")) other = i;
	}
	CHECK(al >= 0 && other >= 0 && l.albums[al].n == 3, "both albums are there");
	if (al < 0 || other < 0 || l.albums[al].n != 3) { ml_free(&l); return; }
	CHECK(!l.albums[al].ordered, "a scanned album is not yet settled");

	CHECK(!ml_album_tag_order(&l, al, none, twice), "a repeated number moves nothing");
	CHECK(!strcmp(l.tracks[l.albums[al].first].name, "a"), "name order is kept");

	CHECK(ml_album_tag_order(&l, al, none, track), "a numbered album takes its order");
	for (i = 0; i < 3; i++) {
		const ml_track *t = &l.tracks[l.albums[al].first + i];

		strcat(got, t->name);
		CHECK(strstr(t->path, "Album/") && strstr(t->path, t->name),
		      "a track's path moved with its name: %s, %s", t->name, t->path);
	}
	CHECK(!strcmp(got, "cab"), "the tracks are c, a, b: got \"%s\"", got);
	CHECK(!strcmp(l.tracks[l.albums[other].first].name, "a") &&
	      !strcmp(l.tracks[l.albums[other].first + 2].name, "c"),
	      "the album beside it is as it was");
	CHECK(!ml_album_tag_order(&l, -1, none, track) && !ml_album_tag_order(&l, l.nalbums, none, track),
	      "no such album moves nothing");
	ml_free(&l);
}

/* #110: every EPUB in Books is a book to read, by its name, its one track
 * the EPUB; none is opened by the scan. Audiobooks stays as it was. */
static void books_to_read(void)
{
	static const char *const one[] = { "Audio/00001-00001.mp4" };
	static const char *const named[] = { "Loose", "Not A Zip", "Narrated", "Third", "Fourth", "Fifth" };
	static const char *const path[] = {
		"Books/Loose.epub", "Books/Not A Zip.epub", "Books/Narrated.epub",
		"Books/Some Author/Third.epub", "Books/Some Author/Series/Fourth.epub",
		"Books/Some Author/Series/Deep/Fifth.epub",
	};
	char c[300], img[600], want[600];
	ml_lib l;
	int k, n, r;

	printf("books to read\n");
	dir("bk");
	dir("bk/Audiobooks");
	dir("bk/Audiobooks/Plain");                                  /* Audiobooks as it was */
	epub_at("bk/Audiobooks/Plain/Plain.epub", NULL, 0, false);
	dir("bk/Books");
	epub_at("bk/Books/Loose.epub", NULL, 0, false);
	touch("bk/Books/Not A Zip.epub");                            /* not opened, so a book */
	epub_at("bk/Books/Narrated.epub", one, 1, true);             /* in Books, one to read */
	touch("bk/Books/._Loose.epub");                              /* AppleDouble */
	dir("bk/Books/.media");
	touch("bk/Books/.media/Loose.epub.jpg");
	dir("bk/Books/Some Author");
	epub_at("bk/Books/Some Author/Third.epub", NULL, 0, false);
	touch("bk/Books/Some Author/notes.txt");
	dir("bk/Books/Some Author/Series");
	epub_at("bk/Books/Some Author/Series/Fourth.epub", NULL, 0, false);
	dir("bk/Books/Some Author/Series/Deep");
	epub_at("bk/Books/Some Author/Series/Deep/Fifth.epub", NULL, 0, false);
	dir("bk/Books/Some Author/Series/Deep/Deeper");              /* past two levels down */
	epub_at("bk/Books/Some Author/Series/Deep/Deeper/Sixth.epub", NULL, 0, false);
	dir("bk/Books/Empty Author");
	snprintf(c, sizeof c, "%s/bk", root);
	CHECK(ml_scan_card(c, &l), "a card with only books scans");

	CHECK(ml_count(&l, false) == 0, "no albums: %d", ml_count(&l, false));
	CHECK(ml_count(&l, true) == 6, "six books, none for the untimed EPUB in Audiobooks or one three "
	      "folders below an author: %d", ml_count(&l, true));
	CHECK(album_named(&l, "Plain") < 0 && album_named(&l, "Sixth") < 0, "those two are not on the shelf");
	for (k = 0; k < 6; k++) {
		n = album_named(&l, named[k]);
		CHECK(n >= 0 && l.albums[n].text && l.albums[n].book && !l.albums[n].read_along &&
		      l.albums[n].n == 1 && !strcmp(track_path(&l, n, 0), path[k]),
		      "%s is a book to read, its track the EPUB: %s", named[k], n >= 0 ? track_path(&l, n, 0) : "");
		CHECK(n >= 0 && l.albums[n].folder == (int)strlen(path[k]),
		      "and its whole path keeps it apart: %d", n >= 0 ? l.albums[n].folder : -1);
		CHECK(n >= 0 && ml_album_of(&l, path[k]) == n, "found again by its file");
	}
	n = album_named(&l, "Third");
	for (r = 0; r < l.nartists; r++)
		if (n >= l.artists[r].first && n < l.artists[r].first + l.artists[r].n) break;
	CHECK(r < l.nartists && !strcmp(l.artists[r].name, "Some Author") && l.artists[r].n == 3 &&
	      l.artists[r].book, "a top folder is the author of all three in it: %s",
	      r < l.nartists ? l.artists[r].name : "");
	n = album_named(&l, "Loose");
	for (r = 0; r < l.nartists; r++)
		if (n >= l.artists[r].first && n < l.artists[r].first + l.artists[r].n) break;
	CHECK(r < l.nartists && !strcmp(l.artists[r].name, "Loose") && l.artists[r].n == 1 &&
	      l.artists[r].book, "one lying in Books is under its own name: %s",
	      r < l.nartists ? l.artists[r].name : "");
	for (r = 0; r < l.nartists; r++)
		CHECK(strcmp(l.artists[r].name, "Empty Author"), "an empty folder is no author");
	ml_cover_base(c, &l, n, img, sizeof img);
	snprintf(want, sizeof want, "%s/Books/.media/Loose.epub", c);
	CHECK(!strcmp(img, want), "a book's cover is kept by its file's name: %s", img);
	n = album_named(&l, "Fourth");
	ml_cover_base(c, &l, n, img, sizeof img);
	snprintf(want, sizeof want, "%s/Books/Some Author/Series/.media/Fourth.epub", c);
	CHECK(!strcmp(img, want), "beside it in its folder: %s", img);
	CHECK(ml_album_of(&l, "Books/Some Author/Other.epub") == -1 &&
	      ml_album_of(&l, "Books/Some Author/notes.txt") == -1,
	      "another file in an author's folder is in none of them");
	ml_free(&l);
}

int main(void)
{
	char cmd[300];

	snprintf(root, sizeof root, "/tmp/muselib-check.XXXXXX");
	if (!mkdtemp(root)) { perror("mkdtemp"); return 1; }

	printf("muselib: the Music and Audiobooks folders\n");
	names();
	shared_names();
	book_names();
	scan();
	orders();
	tag_order();
	album_tag_order();
	card();
	read_along();
	books_to_read();

	snprintf(cmd, sizeof cmd, "rm -rf '%s'", root);
	if (system(cmd) != 0) { }

	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
