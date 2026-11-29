/* SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef TORTOS_CONFIG_H
#define TORTOS_CONFIG_H

#include <stdbool.h>

/* How many systems systems.cfg may name, and the shelf's slots: those and the
 * three shelves TortOS adds itself, Favorites, Lore and Muse, which have a
 * slot each whatever the file holds. It was 16 for all of them together, sized
 * for the eleven shipped, so a card with systems added lost Muse at fifteen
 * and Favorites at sixteen, with nothing said. Everything walks to the count,
 * so the eleven shipped cost what they did; only these tables are longer. */
#define CFG_MAX_LISTED  30
#define CFG_MAX_SYSTEMS (CFG_MAX_LISTED + 3)
#define CFG_STR 256

typedef struct {
	char name[CFG_STR];   /* display name, e.g. "TurboGrafx-16" */
	char folder[CFG_STR]; /* ROM folder under Roms/            */
	char core[CFG_STR];   /* core short name, e.g. "mednafen_pce_fast" */
	char tag[8];          /* saves, states and per-game configs hang off this,
	                       * so it is also the folder name under Saves/. Three
	                       * characters at most: this array is the limit, and a
	                       * longer tag is silently truncated into it. */
	char card[CFG_STR];   /* card art filename under TortOS/cards/ */
	unsigned accent;      /* 0xRRGGBB, tints the focus glow and the rail */
	char exts[CFG_STR];   /* which extensions in that folder are games; empty
	                       * means everything, which also means save files and
	                       * stray text files show up as games */
	/* Firmware a DISC image needs, resolved against Bios/. Empty for a system
	 * that needs none. Per-system and disc-only rather than per-system alone,
	 * because a PC Engine HuCard runs with no System Card and a CD does not -
	 * declaring it for the whole shelf would refuse the cartridges too. */
	char disc_bios[CFG_STR];
} system_cfg;

typedef struct {
	system_cfg systems[CFG_MAX_SYSTEMS];
	int count;
} systems_cfg;


bool cfg_load_systems(const char *path, systems_cfg *out);

#endif
