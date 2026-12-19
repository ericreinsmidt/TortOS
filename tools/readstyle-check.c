/* SPDX-License-Identifier: GPL-3.0-or-later */
/* How a book to read looks (#110): every font's sizes measured against its
 * table, the settings' names and what a saved value comes back as. */
#include <SDL.h>
#include <SDL_ttf.h>
#include <stdio.h>
#include <string.h>

#include "../src/readstyle.h"

static int failures;

#define CHECK(cond, ...)                                                      \
	do {                                                                  \
		if (!(cond)) {                                                \
			printf("  FAIL: ");                                   \
			printf(__VA_ARGS__);                                  \
			printf("\n        at %s:%d: %s\n", __FILE__, __LINE__, #cond); \
			failures++;                                           \
		}                                                             \
	} while (0)

#define FONTS "res/fonts/reading"

/* The height of a small x, as the sizes are measured */
static int x_height(const char *file, int pt)
{
	char path[256];
	TTF_Font *f;
	int miny, maxy, h = -1;

	snprintf(path, sizeof path, "%s/%s", FONTS, file);
	if (!(f = TTF_OpenFont(path, pt))) return -1;
	if (!TTF_GlyphMetrics(f, 'x', NULL, NULL, &miny, &maxy, NULL)) h = maxy - miny;
	TTF_CloseFont(f);
	return h;
}

static void sizes(void)
{
	int i, k;

	printf("each font's sizes\n");
	for (i = 0; i < RS_FONT_COUNT; i++) {
		const rs_font *f = &RS_FONT_LIST[i];

		CHECK(x_height(f->italic, 20) > 0, "%s's italic opens: %s", f->label, f->italic);
		for (k = 0; k < RS_SIZES; k++) {
			int want = RS_SIZE_LIST[k].x_height;
			int at = x_height(f->file, f->pt[k]), below = x_height(f->file, f->pt[k] - 1);

			CHECK(at == want, "%s at %d points has an x %d pixels tall for %s: %d", f->label,
			      f->pt[k], want, RS_SIZE_LIST[k].label, at);
			CHECK(below >= 0 && below < want, "and it is the smallest that does: %d points makes %d",
			      f->pt[k] - 1, below);
		}
	}
}

static void names(void)
{
	int i, k;

	printf("the settings\n");
	for (i = 0; i < RS_FONT_COUNT; i++)
		for (k = i + 1; k < RS_FONT_COUNT; k++)
			CHECK(strcmp(RS_FONT_LIST[i].key, RS_FONT_LIST[k].key), "two fonts saved as %s",
			      RS_FONT_LIST[i].key);
	for (i = 0; i < RS_SIZES; i++) {
		CHECK(rs_size_index(RS_SIZE_LIST[i].key) == i, "%s comes back as itself", RS_SIZE_LIST[i].key);
		if (i) CHECK(RS_SIZE_LIST[i].x_height > RS_SIZE_LIST[i - 1].x_height, "sizes grow");
	}
	for (i = 0; i < RS_FONT_COUNT; i++)
		CHECK(rs_font_index(RS_FONT_LIST[i].key) == i, "%s comes back as itself", RS_FONT_LIST[i].key);
	for (i = 0; i < RS_COLORS_COUNT; i++) {
		CHECK(rs_colors_index(RS_COLORS_LIST[i].key) == i, "%s comes back as itself",
		      RS_COLORS_LIST[i].key);
		CHECK(RS_COLORS_LIST[i].page != RS_COLORS_LIST[i].text, "%s's words show on its page",
		      RS_COLORS_LIST[i].label);
	}
	CHECK(!strcmp(RS_FONT_LIST[rs_font_index(NULL)].key, "literata") &&
	      !strcmp(RS_SIZE_LIST[rs_size_index("")].key, "medium") &&
	      !strcmp(RS_COLORS_LIST[rs_colors_index("paper")].key, "night"),
	      "nothing saved, or a name this version does not know: Literata, Medium, Night");

	printf("the speed\n");
	CHECK(rs_speed(NULL) == 250 && rs_speed("") == 250 && rs_speed("fast") == 250 &&
	      rs_speed("300wpm") == 250, "nothing, or not a number: 250");
	CHECK(rs_speed("400") == 400, "a step is itself: %d", rs_speed("400"));
	CHECK(rs_speed("90") == 200 && rs_speed("-5") == 200 && rs_speed("9000") == 600,
	      "kept between 200 and 600: %d %d %d", rs_speed("90"), rs_speed("-5"), rs_speed("9000"));
	CHECK(rs_speed("274") == 250 && rs_speed("275") == 300, "put on the nearest step: %d %d",
	      rs_speed("274"), rs_speed("275"));
}

int main(void)
{
	printf("readstyle: how a book to read looks\n");
	if (TTF_Init() != 0) { printf("TTF_Init: %s\n", TTF_GetError()); return 1; }
	sizes();
	names();
	TTF_Quit();
	if (failures) {
		printf("\n%d failure%s\n", failures, failures == 1 ? "" : "s");
		return 1;
	}
	printf("ok\n");
	return 0;
}
