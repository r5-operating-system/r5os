/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Uses Linux's own drm_mm.c, which gives out ranges of a card's addresses, on
 * the layer. It stands on the trees, with their "highest below" values, and
 * on the lists. Every answer is compared with a plain map of the addresses.
 */


#include <drm/drm_mm.h>
#include <drm/drm_print.h>

#include "test.h"

#define SPACE	2048
#define NODES	256

static struct drm_mm sSpace;
static struct drm_mm_node sNodes[NODES];
static u8 sMap[SPACE];


void
drm_printf(struct drm_printer* printer, const char* format, ...)
{
}


/* the places where a range fits; the lowest and the highest one */
static int
places(int size, int alignment, int start, int end, int* _low, int* _high)
{
	int count = 0;
	int at, i;

	for (at = roundup(start, alignment); at + size <= end; at += alignment) {
		for (i = 0; i < size && sMap[at + i] == 0; i++)
			;
		if (i < size)
			continue;
		if (count++ == 0)
			*_low = at;
		*_high = at;
	}
	return count;
}


static bool
is_place(int size, int alignment, int start, int end, u64 at)
{
	u64 i;

	if (at < start || at + size > end || at % alignment != 0)
		return false;
	for (i = 0; i < size && sMap[at + i] == 0; i++)
		;
	return i == size;
}


void
test_linux(void)
{
	static const enum drm_mm_insert_mode kModes[] = { DRM_MM_INSERT_BEST,
		DRM_MM_INSERT_LOW, DRM_MM_INSERT_HIGH, DRM_MM_INSERT_EVICT };
	u64 random = 7;
	int step, i, used = 0, full = 0;

	memset(sMap, 0, sizeof(sMap));
	drm_mm_init(&sSpace, 0, SPACE);
	for (step = 0; step < 40000; step++) {
		struct drm_mm_node* node;
		int size, alignment, start, end, low = 0, high = 0, count, mode, error;

		random = random * 6364136223846793005ull + 1442695040888963407ull;
		node = &sNodes[random >> 56];
		if (drm_mm_node_allocated(node)) {
			memset(sMap + node->start, 0, node->size);
			drm_mm_remove_node(node);
			used--;
			continue;
		}
		size = 1 + (random >> 40) % 40;
		alignment = 1 << ((random >> 32) % 6);
		start = (random >> 33) % 2 == 0 ? 0 : (random >> 20) % (SPACE / 2);
		end = start == 0 ? SPACE : start + SPACE / 2;
		mode = (random >> 50) % 4;
		count = places(size, alignment, start, end, &low, &high);
		memset(node, 0, sizeof(*node));
		error = drm_mm_insert_node_in_range(&sSpace, node, size, alignment, 0,
			start, end, kModes[mode]);
		CHECK(error == (count == 0 ? -ENOSPC : 0));
		if (error != 0) {
			full++;
			continue;
		}
		CHECK(is_place(size, alignment, start, end, node->start));
		if (kModes[mode] == DRM_MM_INSERT_LOW)
			CHECK(node->start == low);
		if (kModes[mode] == DRM_MM_INSERT_HIGH)
			CHECK(node->start == high);
		memset(sMap + node->start, 1, size);
		used++;
	}
	CHECK(full > 100 && used > 0);
	for (i = 0; i < NODES; i++) {
		if (drm_mm_node_allocated(&sNodes[i]))
			drm_mm_remove_node(&sNodes[i]);
	}
	CHECK(drm_mm_clean(&sSpace));
	drm_mm_takedown(&sSpace);
}
