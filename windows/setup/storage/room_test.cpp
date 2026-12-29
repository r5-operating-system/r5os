/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	r5-room-test: the largest size R5 Setup offers (r5_room_most()) is always
	one it can make (r5_room_place()), also for a Windows volume that does not
	start or end on a whole MiB, and after the download took its space.
*/


#include <stdio.h>

#include <algorithm>

#include "R5InstallLayout.h"
#include "RoomSpace.h"


static const int64_t kKiB = 1024;
static const int64_t kMiB = 1024 * kKiB;
static const int64_t kGiB = 1024 * kMiB;


int
main()
{
	// The same numbers at each run.
	uint32_t state = 5501;
	auto random = [&](int64_t range) {
		state = state * 1664525u + 1013904223u;
		return (int64_t)(((uint64_t)state << 16) % (uint64_t)range);
	};

	int tried = 0;
	int failed = 0;
	for (int i = 0; i < 200000; i++) {
		RoomSpace space = {};
		space.windows.offset = 17 * kMiB + random(2 * 256) * 4 * kKiB;
		space.windows.size = 60 * kGiB + random(40 * 256 * 1024) * 4 * kKiB;
		int64_t windowsEnd = space.windows.offset + space.windows.size;
		int64_t reserve = random(6 * 256 * 1024) * 4 * kKiB;
		space.windowsSizeMin = 20 * kGiB + random(30 * 256 * 1024) * 4 * kKiB;
		space.spaceEnd = r5_install_align_down(windowsEnd
			+ (i % 3 == 0 ? random(20 * 1024) * kMiB : random(2 * kMiB)));
		// The window works in whole MiB.
		int64_t most = r5_room_most(space, reserve) / kMiB * kMiB;
		if (most <= 0)
			continue;
		tried++;

		// The download is on the Windows volume now.
		space.windowsSizeMin = std::min(space.windowsSizeMin
			+ (uint64_t)reserve, space.windows.size);
		RoomPlacement placement;
		if (!r5_room_place(space, most, placement)
			|| placement.windowsSize < (int64_t)space.windowsSizeMin
			|| placement.windowsSize > (int64_t)space.windows.size
			|| placement.r5Size < most
			|| placement.r5Offset < (int64_t)space.windows.offset
				+ placement.windowsSize
			|| placement.recoveryOffset < placement.r5Offset
				+ placement.r5Size
			|| placement.recoveryOffset + placement.recoverySize
				> space.spaceEnd) {
			if (failed++ < 5) {
				fprintf(stderr, "volume at %llu, %llu bytes, at least %llu: "
					"%lld does not fit\n",
					(unsigned long long)space.windows.offset,
					(unsigned long long)space.windows.size,
					(unsigned long long)space.windowsSizeMin,
					(long long)most);
			}
		}
	}
	printf("The largest size fits: %d of %d wrong\n", failed, tried);
	return failed == 0 && tried > 100000 ? 0 : 1;
}
