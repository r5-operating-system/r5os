/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What app_server gets of the modes of a screen. scripts/test-r5-mode-list.cpp
 * tests it on a PC.
 */
#ifndef R5_MODE_LIST_H
#define R5_MODE_LIST_H


#include <SupportDefs.h>

#include <R5Display.h>


/*!	In tenths of a hertz: Display in Settings shows no more of it, so two modes of
	one size with the same number here look the same there.
*/
static inline uint32
r5_mode_rate(const r5_display_mode& mode)
{
	const uint64 pixels = (uint64)mode.hTotal * mode.vTotal;
	return pixels == 0 ? 0
		: (uint32)(((uint64)mode.pixelClockKHz * 10000 + pixels / 2) / pixels);
}


/*!	Leaves one mode for each size and rate, the first in the list, and no interlaced
	ones: app_server's screens are progressive. The order stays, so the mode that the
	screen prefers is still the first. Returns how many there are.
*/
static inline uint32
r5_mode_list_tidy(r5_display_mode* modes, uint32 count)
{
	uint32 kept = 0;
	for (uint32 i = 0; i < count; i++) {
		const r5_display_mode mode = modes[i];
		bool isThere = (mode.flags & R5_DISPLAY_MODE_INTERLACED) != 0;
		for (uint32 j = 0; j < kept && !isThere; j++) {
			isThere = modes[j].hActive == mode.hActive
				&& modes[j].vActive == mode.vActive
				&& r5_mode_rate(modes[j]) == r5_mode_rate(mode);
		}
		if (!isThere)
			modes[kept++] = mode;
	}
	return kept;
}


#endif	// R5_MODE_LIST_H
