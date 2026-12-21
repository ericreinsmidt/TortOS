/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TORTOS_MUSELIB_H
#define TORTOS_MUSELIB_H

#include <stdbool.h>
#include <stddef.h>

#include "library.h"
#include "tags.h"

/* What is in /mnt/SDCARD/Music and /mnt/SDCARD/Audiobooks, as Muse's screen
 * browses it: artists, their albums, and each album's tracks. A book is an
 * album that came from Audiobooks - an author, the book, its files - and is
 * read by the same two shapes; what differs is what the launcher does with it.
 *
 * READ FROM THE FOLDERS, NOT THE TAGS. The launcher does not link FFmpeg - the
 * daemon does, and asking it about every file on the card would be a request
 * per track on the way into a screen. Folder and file names are what the card
 * is organized by anyway, and they are what the person who filled it chose.
 *
 * Two shapes are understood:
 *
 *   Music/<artist>/<album>/<tracks>    the ordinary one
 *   Music/<name>/<tracks>              a folder of tracks with no artist above
 *                                      it - a podcast, a compilation - which is
 *                                      its own artist with one album
 *
 * Tracks sort by file name, which puts "01 ..." before "02 ..."; the number
 * is then taken off the name that is shown.
 *
 * A READ-ALONG BOOK (#102) is the one thing read from inside a file: a book's
 * folder in Audiobooks holding an EPUB 3 with media overlays and its audio in
 * it, as Storyteller makes them. The EPUB is the book, its audio files its
 * tracks, in name order, by paths running through it
 * ("Audiobooks/Book/Book.epub/OEBPS/Audio/00001-00001.mp4": the .epub is a
 * file, so no folder can have that path). Audio files beside it are left out,
 * the overlays' timings being for its own. Only the package file is read, a
 * few milliseconds a book, and only for a folder with an EPUB in it. An EPUB
 * without overlays or audio, a damaged one, or one not in a book's folder of
 * its own is not a book there.
 *
 * BOOKS (#110) holds the books to read: every EPUB in it is one, BY ITS NAME
 * ALONE. No file is opened for them in the scan, which runs at every boot, so
 * a shelf of ebooks costs the boot nothing but the names; what a book is
 * called and who wrote it are for whoever first shows it. A folder at the top
 * of Books is its author, as one is in Audiobooks, with the EPUBs in it and in
 * two levels of folders below; an EPUB lying in Books itself is an author of
 * its own until its names are read.
 *
 * Pure: directory reads and the EPUBs' package files, nothing else, so
 * tools/muselib-check.c can hand it a folder and look. */

typedef struct { char name[128]; char path[LIB_PATH]; } ml_track;
/* `singles`: Music/Singles, the songs the launcher moved there from the top of
 * Music/, where they were in no folder and so on no shelf (Eric's call,
 * 2026-10-05). An ordinary album in every way but one: it is no record, so
 * Album Art leaves it alone, and its cover is the one the launcher puts at
 * Music/.media/Singles.png. */
/* `read_along`: a book whose files are inside an EPUB in its folder (#102),
 * their paths running through it. `folder`: how much of its tracks' paths is
 * the album's own folder, "Audiobooks/Author/Book" of both
 * "Audiobooks/Author/Book/01.mp3" and "Audiobooks/Author/Book/Book.epub/OEBPS/
 * Audio/00001-00001.mp4". */
/* `ordered`: its tracks have been put in the album's own order since the scan,
 * or left in name order for good (#114). The scan leaves it false and reads
 * no tag: whoever first shows or plays the album settles it. */
/* `text`: a book to read (#110), an EPUB in Books. Its one track is the EPUB
 * itself, and `folder` is the whole of the EPUB's path, which is what keeps
 * one book's place, names and cover apart from the next one's in the same
 * folder. */
typedef struct {
	char name[128];
	int first, n;                   /* tracks[first..] */
	bool book, singles, read_along, ordered, text;
	int folder;
} ml_album;
#define ML_SINGLES "Singles"
typedef struct { char name[128]; int first, n; bool book; } ml_artist; /* albums[first..] */

typedef struct {
	ml_artist *artists; int nartists;
	ml_album  *albums;  int nalbums;
	ml_track  *tracks;  int ntracks;
} ml_lib;

/* Scan `root`. False only when the folder is not there; an empty folder is an
 * empty library and true. `path` in each track is relative to `root`. */
bool ml_scan(const char *root, ml_lib *out);

/* Both of a card's folders into one library: <card>/Music, then
 * <card>/Audiobooks, whose albums and artists are marked `book`. One library
 * rather than two, so that "which album is this track in" has one answer
 * whichever kind is playing. Paths are relative to the card - "Music/..." and
 * "Audiobooks/..." - and so is everything built from them. False only when
 * neither folder is there. */
bool ml_scan_card(const char *card, ml_lib *out);

/* Whether the folder `dir` holds a read-along book's EPUB, as the scan would
 * take it: for the transfer page, which shows a book's folder as one. */
bool ml_read_along_in(const char *dir);

/* AN ALBUM IN ITS OWN ORDER (#114). `files` are an album's, in name order,
 * and `disc` and `track` what each one's tags say, 0 for none. They are put
 * in the album's order, by disc and then by track, when every file has a track
 * number and no two share a disc and a track; a file with no disc is on the
 * first. Otherwise nothing moves, and the album plays in name order as it
 * always has: a half-numbered album sorted by half its tags is neither order.
 * True when the tags' order was taken, even where it is the names' too. */
bool ml_tag_order(char **files, const int *disc, const int *track, int n);

/* The same for album `al` of a library: `disc` and `track` are for its tracks
 * as they stand, and the tracks themselves are moved. */
bool ml_album_tag_order(ml_lib *l, int al, const int *disc, const int *track);

/* How many albums of one kind: books, or music. */
int ml_count(const ml_lib *l, bool books);
void ml_free(ml_lib *lib);

/* Whether a file name is audio Muse plays, by extension. */
bool ml_is_audio(const char *name);

/* The name a track is shown by: no extension, and no leading track number -
 * "03 High And Dry.mp3" is "High And Dry", and "1-03 The System.mp3", a disc
 * and a track, is "The System". */
void ml_track_name(const char *file, char *out, int n);

/* What every file in an album starts with, after its own track number, up to
 * and including the last " - " in it (#93): "Weezer - Weezer - " of "Weezer -
 * Weezer - 04 - Buddy Holly.mp3", "The Zombies - " of "01 - The Zombies -
 * Changes.mp3". A length in bytes, 0 for none: fewer than two files, nothing
 * shared that ends in " - ", or a file that would be left with no letter in
 * its name ("The Test Book - 01" stays whole). The _in forms below leave it
 * off; ml_track_name and ml_tidy_file are them with 0. */
size_t ml_shared_prefix(const char *const *files, int n);
void ml_track_name_in(const char *file, size_t shared, char *out, int n);

/* Names as the shelf shows them, the card untouched. A name with no spaces
 * whose words are joined by dots or underscores, the way some downloads come
 * ("American.Music", "Used.To.Be", "Violent.Femmes.-.Why.Do.Birds.Sing_..."),
 * gets spaces; "R.E.M." does not, a word of three letters or more being what
 * tells words from initials. An album's also loses its artist in front
 * ("Artist - "), a release year and everything after it, and words that only
 * name a format ("Mp3", "320kbps"). */
void ml_clean_words(char *s);
void ml_clean_album(char *s, const char *artist);

/* The same, as names to rename to on the card (Tidy names, on the transfer
 * page): a file keeps its track number and its extension, so "01..American.
 * Music.mp3" is "01 American Music.mp3", and a folder is named as the shelf
 * shows it. False when there is nothing to change. */
bool ml_tidy_file(const char *name, char *out, size_t n);
bool ml_tidy_file_in(const char *name, size_t shared, char *out, size_t n);
bool ml_tidy_folder(const char *name, const char *artist, char *out, size_t n);

/* NAMES FROM TAGS, for Tidy names: what a track or an album is called when
 * its files' tags say. Tags keep what a file name throws away ("Don't Stop",
 * not "dont_stop"), so they come first, and these make them names a card can
 * hold.
 *
 * ml_fix_case: a title with no capital at all gets one on each word, and one
 * starting with a small letter gets it capitalised; anything else is left as
 * the tag has it, since guessing better than a tag is only guessing.
 * ml_safe_name: the characters a card's filesystem refuses or a page can't
 * show, swapped or dropped (/ and \ to -, : to " -", " to ', ? * < > | and
 * control bytes gone), spaces run together, and no dot or space at either
 * end. False when nothing is left.
 * ml_tag_file_name: "07 - Title.ext", or "Title.ext" with no number.
 * ml_tag_album_name: the album, less a disc ("Disc 1", "CD 2", "(Disc 1)")
 * or a single's format ("CDM", "CDS") at its end. */
void ml_fix_case(char *s);
bool ml_safe_name(const char *in, char *out, size_t n);
bool ml_tag_file_name(int track, const char *title, const char *ext, char *out, size_t n);
bool ml_tag_album_name(const char *album, char *out, size_t n);

/* A BOOK'S NAMES (#103), as Lore shows them: who wrote it, what it is called,
 * and what it sorts by among the authors. From the most deliberate source
 * there is:
 *
 *   author  the folder it was filed under, Audiobooks/<author>/<book>
 *           (`author_folder`, NULL for a book straight in Audiobooks); then
 *           its first file's tags, album artist before artist unless the two
 *           differ and the book's folder names the artist and not the album
 *           artist, the other being a narrator; then the
 *           book's folder's name up to its first " - ", a guess. "Banks, Iain
 *           M" is shown "Iain M. Banks" when the shape leaves no doubt, and
 *           sorts as it was written.
 *   title   the album tag; a lone file's title tag; the folder's name after
 *           its last " - ", up to a bracket that says what the download
 *           was ("(32 kbps)", "(Unabr - CD ...)") or one never closed.
 *           Without a series or edition at its end, in
 *           brackets ("(Culture book 10)", "[Unabridged]") or after a colon
 *           naming a book's number (": Dungeon Crawler Carl, Book 3"), and
 *           never left empty.
 *
 * `t` is the first file's tags, or NULL for none; `files` how many the book
 * has. An empty author when nothing names one, and an empty sort with it, so
 * such a book sorts after those that have one. */
typedef struct { char author[128], title[128], sort[128]; } ml_book_names;
void ml_book_name(const char *folder, const char *author_folder, const file_tags *t,
                  int files, ml_book_names *out);

/* The series and the book's number in it, from a book's folder: a part
 * between its first " - " and its last that names a book's number ("Bk 1",
 * "Book 3", "Vol. 2", "#4"), its quotes gone: "Stephen King - 'The Dark
 * Tower', Bk 1 - The Gunslinger" is "The Dark Tower, Bk 1". False with none. */
bool ml_book_series(const char *folder, char *out, size_t n);

/* A file's name under its book's title, without the title in front: "The
 * Hobbit 01-03" under "The Hobbit" is "01-03". A leading The, A or An is passed
 * over on both, and case is not minded. `name` itself when it does not start
 * with the title, or nothing would be left. */
const char *ml_drop_title(const char *name, const char *title, char *out, size_t n);

/* What Lore lists a book's track as: ml_drop_title's, or where that would be
 * only the book's title again - a book whose files are "001 Revival.mp3" in
 * "Revival" lists 124 "Revival"s - the number its file `path` starts with,
 * "001". `name` when its file has none. */
const char *ml_book_label(const char *name, const char *path, const char *title, char *out, size_t n);

/* The album `track` - a path relative to the root - is in, or -1. By folder,
 * not by name: two artists can each have a "Greatest Hits", and the folder is
 * the one thing that tells them apart. */
int ml_album_of(const ml_lib *l, const char *track);

/* Where album `al`'s cover is kept, without its extension: in a .media folder
 * beside the album's own, named after it - the way box art sits in
 * Roms/<system>/.media. Music/Radiohead/The Bends keeps its cover in
 * Music/Radiohead/.media/The Bends.jpg, and a folder of tracks straight under
 * the root keeps its in Music/.media. The scan skips dot folders, so a .media
 * is never taken for an album. "" for an album with no tracks. */
void ml_cover_base(const char *root, const ml_lib *l, int al, char *out, size_t n);

/* A picture kept in album `al`'s own folder: cover or folder, .jpg or .png,
 * in any case, and failing those the folder's only picture - a book is often
 * a folder of files and one image named after the book. For an album whose
 * files carry no picture of their own. */
bool ml_folder_image(const char *root, const ml_lib *l, int al, char *out, size_t n);

/* The orders Muse's shelf can be in, which its menu's Sort By steps through.
 *
 * By artist is the folder's own order, the scan's: artists alphabetically,
 * then each one's albums. By album is the same albums by their own titles, the
 * artist breaking a tie - two artists can each have a "Greatest Hits". Case
 * does not count and leading articles do, in both, as on a games shelf.
 *
 * Nothing here orders by date or by listening. Muse keeps no record of what
 * was played, and the card knows no release years - the tags that carry them
 * are read by the daemon, not the scan. */
typedef enum { ML_BY_ARTIST, ML_BY_ALBUM, ML_ORDERS } ml_order;

/* What the setting stores, and what the menu row shows - which for books is
 * Author and Title, the same two orders under the names a book goes by. */
const char *ml_order_name(ml_order o);
const char *ml_order_label(ml_order o, bool books);
/* The order a stored name is. By artist for one it does not know. */
ml_order ml_order_index(const char *name);

/* The shelf of one kind in order `by`: out[k] is the album card k is, for
 * every album that is a book or is not, as `books` says. Returns how many.
 * Out of memory it is the scan's order, which is a shelf and not a wrong one.
 *
 * Books with `names` (one per album, ml_book_name's) go by those (#103): by
 * author, their sort - "Banks, Iain M" under B however it is shown - and a
 * book with no author after the rest; by title, their title. NULL for the
 * folders' names, and for music. */
int ml_shelf_order(const ml_lib *l, ml_order by, bool books, const ml_book_names *names,
                   int *out);

#endif
