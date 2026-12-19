/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "readstyle.h"

#include <stdlib.h>
#include <string.h>

/* The four the mockups were made with and Eric chose (2026-12-18): a book
 * face, an old-style one, one made to be told apart letter by letter, and a
 * plain sans */
const rs_font RS_FONT_LIST[RS_FONT_COUNT] = {
	{ "literata", "Literata", "Literata.ttf", "Literata-Italic.ttf", { 34, 42, 49 } },
	{ "crimson", "Crimson Pro", "CrimsonPro.ttf", "CrimsonPro-Italic.ttf", { 41, 48, 57 } },
	{ "atkinson", "Atkinson Hyperlegible", "AtkinsonHyperlegibleNext.ttf",
	  "AtkinsonHyperlegibleNext-Italic.ttf", { 35, 41, 49 } },
	{ "inter", "Inter", "Inter.ttf", "Inter-Italic.ttf", { 32, 37, 45 } },
};

/* Three, on the Pixel 2's screen (Eric, 2026-12-17): a smaller one was too
 * small there */
const rs_size RS_SIZE_LIST[RS_SIZES] = {
	{ "small", "Small", 18 },
	{ "medium", "Medium", 21 },
	{ "large", "Large", 25 },
};

/* Warm, all four: dark ones for the dark, one for daylight */
const rs_colors RS_COLORS_LIST[RS_COLORS_COUNT] = {
	{ "night", "Night", 0x100C08u, 0xDEC8A4u, 0x827056u, 0xD8BB8Cu },
	{ "dusk", "Dusk", 0x2B241Eu, 0xE2D2B8u, 0x968670u, 0xE2C28Eu },
	{ "amber", "Amber", 0x0A0704u, 0xD6964Eu, 0x7A5228u, 0xE0A058u },
	{ "sepia", "Sepia", 0xE9DABBu, 0x3A2C1Cu, 0x867256u, 0x8A5A24u },
};

#define FIND(list, count, key, fallback)                                       \
	do {                                                                   \
		int i_;                                                        \
		for (i_ = 0; key && i_ < (count); i_++)                        \
			if (!strcmp((list)[i_].key, key)) return i_;           \
		return (fallback);                                             \
	} while (0)

int rs_font_index(const char *key)   { FIND(RS_FONT_LIST, RS_FONT_COUNT, key, 0); }
int rs_size_index(const char *key)   { FIND(RS_SIZE_LIST, RS_SIZES, key, 1); }
int rs_colors_index(const char *key) { FIND(RS_COLORS_LIST, RS_COLORS_COUNT, key, 0); }

int rs_speed(const char *saved)
{
	char *end;
	long v;

	if (!saved || !*saved) return RS_SPEED_DEFAULT;
	v = strtol(saved, &end, 10);
	if (*end) return RS_SPEED_DEFAULT;
	if (v < RS_SPEED_MIN) v = RS_SPEED_MIN;
	if (v > RS_SPEED_MAX) v = RS_SPEED_MAX;
	v = RS_SPEED_MIN + (v - RS_SPEED_MIN + RS_SPEED_STEP / 2) / RS_SPEED_STEP * RS_SPEED_STEP;
	return (int)v;
}
