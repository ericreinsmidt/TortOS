/* SPDX-License-Identifier: GPL-3.0-or-later */
/* See bt_menu.h. No SDL, deliberately. */
#include "bt_menu.h"

#include <stdio.h>
#include <string.h>

const char *bt_menu_footer(const bt_ui *u)
{
	if (!u) return "";
	if (u->note[0]) return u->note;
	/* No adapter means Bluetooth was off at boot and the stack never started.
	 * The switch starts it now (bt_up) and wakes launch.sh's reconnect loop,
	 * so it is the same promise as with the adapter powered off. It said "at
	 * the next boot" from the days when only launch.sh could start the stack. */
	if (u->state == BT_NO_ADAPTER)  return "A: turn on";
	if (u->state == BT_POWERED_OFF) return "A: turn on";
	if (u->scanning)                return "Searching...";
	if (u->n == 0)                  return "Y: search";
	/* On the toggle row rather than a device. */
	/* Not "turn Bluetooth off": the heading and the row it is under both
	 * say Bluetooth already, and a footer repeating it is noise. */
	if (u->cursor < 0) return "A: turn off   Y: search";
	if (u->cursor >= u->n) return "Y: search";
	if (u->dev[u->cursor].connected)
		return "A: disconnect   Y: search   X: forget";
	if (u->dev[u->cursor].bonded)
		return "A: connect   Y: search   X: forget";
	return "A: pair   Y: search";
}

int bt_menu_build(const bt_ui *u, menu_row *out, int max, int visible)
{
	int nrows = 0, i;

	if (!u || !out || max < 3) return 0;

	/* The toggle first, the way the Wi-Fi screen leads with its own. Without
	 * it there was no way to turn the radio off at all from the device.
	 *
	 * Live even with no adapter, because it does something there: it starts
	 * the stack and saves the preference launch.sh reads at the next boot.
	 * Drawn quiet while the footer said to press it would have been the
	 * screen contradicting itself. */
	/* "off" with no adapter too: that is Bluetooth off since boot, and the
	 * switch turns it on like any other off. It said "no adapter", which read
	 * as a fault. */
	out[nrows++] = (menu_row){ "Bluetooth",
	                           u->state == BT_READY ? "on" : "off",
	                           true };

	for (i = u->top; i < u->n && nrows < max - 2 && i < u->top + visible; i++)
		out[nrows++] = (menu_row){ u->dev[i].name, u->vals[i], true };

	/* A footer says something about the list rather than offering anything,
	 * so it sits under a rule - the same reason and the same shape as the key
	 * legend and the Wi-Fi screen's. */
	out[nrows++] = MENU_RULE;
	out[nrows++] = MENU_NOTE(bt_menu_footer(u));
	return nrows;
}
