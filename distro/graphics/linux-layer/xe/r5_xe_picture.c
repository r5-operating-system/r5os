/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Without its screen code xe takes all of the card for itself: it empties the table
 * of addresses that the screen reads through, and gives the memory of the picture
 * to somebody else. Here both are set aside first. The driver "framebuffer" goes on
 * writing the picture.
 *
 * Nothing of this has run on a card yet.
 */


#include <drm/drm_managed.h>
#include <linux/pci.h>

#include "regs/xe_gtt_defs.h"
#include "xe_bo.h"
#include "xe_device.h"
#include "xe_ggtt.h"
#include "xe_ttm_stolen_mgr.h"
#include "xe_validation.h"

#include "r5_xe_picture.h"


/* the window through which the processor sees the memory of the card, or on a chip
	in the processor the memory that is set apart for it */
#define WINDOW_BAR		2
/* bits 51:12 of an entry */
#define ADDRESS_OF(pte)	((pte) & GENMASK_ULL(51, 12))

static u64 sStart, sBytes;


void
r5_xe_picture_is_at(u64 start, u64 bytes)
{
	sStart = start;
	sBytes = bytes;
}


static bool
shows(struct xe_ggtt* table, u64 place, u64 memory)
{
	const u64 entry = xe_ggtt_read_pte(table, place);

	return (entry & XE_PAGE_PRESENT) != 0 && (entry & XE_GGTT_PTE_DM) != 0
		&& ADDRESS_OF(entry) == memory;
}


/* where the table has the picture, all of it in one piece */
static bool
find(struct xe_ggtt* table, u64 memory, u64 bytes, u64* _place)
{
	const u64 end = xe_ggtt_start(table) + xe_ggtt_size(table);
	u64 place, done;

	for (place = 0; place + bytes <= end; place += XE_PAGE_SIZE) {
		for (done = 0; done < bytes; done += XE_PAGE_SIZE) {
			if (!shows(table, place + done, memory + done))
				break;
		}
		if (done >= bytes) {
			*_place = place;
			return true;
		}
	}
	return false;
}


static void
let_go(struct drm_device* device, void* buffer)
{
	xe_bo_unpin_map_no_vm(buffer);
}


/*	Makes a buffer of xe of that memory, so that nobody else gets it, at that place
	in the table; -1 is where xe does not come. It goes away after the table was
	closed, so the entries stay when xe stops. */
static int
keep(struct xe_device* xe, u64 memory, u64 bytes, u64 place)
{
	struct xe_tile* tile = xe_device_get_root_tile(xe);
	u32 flags = XE_BO_FLAG_VRAM0 | XE_BO_FLAG_PINNED;
	struct xe_validation_ctx context;
	struct drm_exec exec;
	struct xe_bo* buffer;
	int status = 0;

	if (xe->mem.stolen_mgr != NULL && memory >= xe_ttm_stolen_gpu_offset(xe)) {
		memory -= xe_ttm_stolen_gpu_offset(xe);
		flags = XE_BO_FLAG_STOLEN | XE_BO_FLAG_PINNED;
	} else if (!IS_DGFX(xe))
		return -EINVAL;

	/* what is in it stays: xe empties only what a program gets */
	buffer = xe_bo_create_pin_range_novm(xe, tile, bytes, memory, memory + bytes,
		ttm_bo_type_kernel, flags);
	if (IS_ERR(buffer))
		return PTR_ERR(buffer);
	status = drmm_add_action_or_reset(&xe->drm, let_go, buffer);
	if (status != 0 || place == U64_MAX)
		return status;

	/* the entries are written again, as they were */
	xe_validation_guard(&context, &xe->val, &exec, (struct xe_val_flags) {},
			status) {
		status = drm_exec_lock_obj(&exec, &buffer->ttm.base);
		drm_exec_retry_on_contention(&exec);
		if (status == 0) {
			status = xe_ggtt_insert_bo_at(tile->mem.ggtt, buffer, place,
				place + bytes, &exec);
		}
	}
	return status;
}


int
r5_xe_keep_picture(struct xe_device* xe)
{
	struct pci_dev* card = to_pci_dev(xe->drm.dev);
	struct xe_ggtt* table = xe_device_get_root_tile(xe)->mem.ggtt;
	const u64 window = pci_resource_start(card, WINDOW_BAR);
	const u64 size = pci_resource_len(card, WINDOW_BAR);
	u64 memory, bytes, place, below;
	int status = 0;

	/* another card has the screen, or it is black already */
	if (sBytes == 0 || sStart < window || sStart - window >= size)
		return 0;
	memory = ALIGN_DOWN(sStart - window, XE_PAGE_SIZE);
	bytes = ALIGN(sStart - window + sBytes, XE_PAGE_SIZE) - memory;
	if (bytes > size - memory)
		return -EINVAL;
	/* rather no drawing by the card than a black screen */
	if (!find(table, memory, bytes, &place)) {
		drm_err(&xe->drm, "the picture of the firmware is not in the table\n");
		return -ENODEV;
	}

	/* Memory of an Arc A is given out in pieces of 64 KB. Both ends of the picture get
		the rest of their piece, which nobody has yet. */
	if ((xe->info.vram_flags & XE_VRAM_FLAGS_NEED64K) != 0) {
		const u64 before = memory % SZ_64K;

		if (place % SZ_64K != before) {
			drm_err(&xe->drm, "the picture of the firmware is not in whole pieces\n");
			return -ENODEV;
		}
		memory -= before;
		place -= before;
		bytes = ALIGN(bytes + before, SZ_64K);
	}

	/* xe leaves the begin of the table alone, and only the memory is to be kept */
	below = clamp(xe_ggtt_start(table), place, place + bytes) - place;
	if (below > 0)
		status = keep(xe, memory, below, U64_MAX);
	if (status == 0 && below < bytes)
		status = keep(xe, memory + below, bytes - below, place + below);
	if (status != 0) {
		drm_err(&xe->drm, "the picture of the firmware cannot be kept: %d\n",
			status);
	}
	return status;
}
