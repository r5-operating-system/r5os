/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What of the card stays with R5's driver of the screen: a part of the card's
 * table of addresses, and the window through which the processor sees it
 * (docs/design/GPU-LINUX-CORE.md, section 5).
 */


#include "gt/intel_gt.h"
#include "i915_drv.h"
#include "i915_gem_gtt.h"
#include "i915_vgpu.h"

#include "r5_i915.h"
#include "r5_i915_private.h"


/*	A real guest of GVT leaves parts of the table to others here. R5 does the same
	with the place of the screen, before i915 puts anything in the table. */
static struct {
	struct drm_mm_node place;
	void (*clear)(struct i915_address_space* table, u64 start, u64 bytes);
	void (*scratch)(struct i915_address_space* table, u64 start, u64 bytes);
} sScreen;


/*	i915 clears the whole table when it gives up a card, also what it reserved. */
static void
around_screen(struct i915_address_space* table, u64 start, u64 bytes,
	void (*clear)(struct i915_address_space* table, u64 start, u64 bytes))
{
	const u64 screen = sScreen.place.start;
	const u64 screenEnd = screen + sScreen.place.size;
	const u64 end = start + bytes;

	if (start < min(end, screen))
		clear(table, start, min(end, screen) - start);
	if (max(start, screenEnd) < end)
		clear(table, max(start, screenEnd), end - max(start, screenEnd));
}


static void
clear_around_screen(struct i915_address_space* table, u64 start, u64 bytes)
{
	around_screen(table, start, bytes, sScreen.clear);
}


static void
scratch_around_screen(struct i915_address_space* table, u64 start, u64 bytes)
{
	around_screen(table, start, bytes, sScreen.scratch);
}


int
intel_vgt_balloon(struct i915_ggtt* table)
{
	const struct r5_i915_host* host = gR5I915Host;
	int status;

	if (host == NULL || host->screen_bytes == 0)
		return 0;
	if (!IS_ALIGNED(host->screen_start | host->screen_bytes, PAGE_SIZE)
			|| range_overflows(host->screen_start, host->screen_bytes,
				table->vm.total))
		return -EINVAL;
	memset(&sScreen, 0, sizeof(sScreen));
	status = i915_gem_gtt_reserve(&table->vm, NULL, &sScreen.place,
		host->screen_bytes, host->screen_start, I915_COLOR_UNEVICTABLE,
		PIN_NOEVICT);
	if (status != 0)
		return status;
	sScreen.clear = table->vm.clear_range;
	sScreen.scratch = table->vm.scratch_range;
	table->vm.clear_range = clear_around_screen;
	table->vm.scratch_range = scratch_around_screen;
	return 0;
}


void
intel_vgt_deballoon(struct i915_ggtt* table)
{
	if (drm_mm_node_allocated(&sScreen.place))
		drm_mm_remove_node(&sScreen.place);
}


/*	R5's first frame buffer is in the memory that the firmware set apart. i915 is told
	that there is none (intel_graphics_stolen_res), but on a Meteor Lake it asks the
	card itself. Then all of it is taken before anybody wants a part. */
static struct drm_mm_node sStolen;


int
r5_i915_leave_stolen(struct drm_i915_private* card)
{
	struct drm_mm* stolen = &card->mm.stolen;
	struct drm_mm_node* hole;
	u64 start, end;

	memset(&sStolen, 0, sizeof(sStolen));
	if (!drm_mm_initialized(stolen))
		return 0;
	/* nobody has a part of it yet, so there is one hole */
	drm_mm_for_each_hole(hole, stolen, start, end) {
		sStolen.start = start;
		sStolen.size = end - start;
		return drm_mm_reserve_node(stolen, &sStolen);
	}
	return -ENOSPC;
}


void
r5_i915_return_stolen(void)
{
	if (drm_mm_node_allocated(&sStolen))
		drm_mm_remove_node(&sStolen);
}


/*	Between the look at the card's table and the first use of it. Without a window
	i915 reaches its buffers in memory, as it does with the screen off. */
int
r5_i915_leave_window(struct pci_dev* card)
{
	struct drm_i915_private* i915
		= to_i915((struct drm_device*)pci_get_drvdata(card));

	to_gt(i915)->ggtt->mappable_end = 0;
	return 0;
}
