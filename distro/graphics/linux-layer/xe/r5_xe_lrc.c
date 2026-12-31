/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_lrc.c as it is, with the commands for Arc A (graphics 12.55) that i915 has
 * and xe does not. The card does them each time that a context starts. xe has a place
 * for commands of somebody who tests a chip; that is where they go.
 */


#include <linux/pci.h>

#include "xe_bo.h"
#include "xe_configfs.h"
#include "xe_device.h"
#include "xe_gt.h"
#include "xe_hw_engine_types.h"
#include "xe_lrc.h"
#include "xe_vram.h"

#include "instructions/xe_gpu_commands.h"
#include "instructions/xe_mi_commands.h"


/*	Where the copies of xe see the memory of the card, all of it in one piece
	(IDENTITY_OFFSET and xe_migrate_vram_ofs() in xe_migrate.c). */
#define OWN_MEMORY	(256ull * SZ_1G)
/* what the command below writes at most: four rows of 64 bytes */
#define ROOM		256


/* in the middle of the start of a context, for rendering and computing */
u32
xe_configfs_get_ctx_restore_mid_bb(struct pci_dev* card, enum xe_engine_class class,
	const u32** _commands)
{
	struct xe_device* xe = pdev_to_xe_device(card);
	/* SPDX-SnippetBegin
	 * SPDX-License-Identifier: MIT
	 * SPDX-SnippetCopyrightText: Copyright © 2014 Intel Corporation
	 */
	/* Linux 7.3.11: i915/gt/intel_lrc.c, gen12_emit_indirect_ctx_rcs() and
		dg2_emit_draw_watermark_setting() */
	static const u32 kCommands[] = {
		/* Wa_16014892111, for rendering only */
		MI_LOAD_REGISTER_IMM | MI_LRI_NUM_REGS(1),
		0x26c0,		/* DRAW_WATERMARK */
		0x3ff,		/* VERT_WM_VAL */
		/* Wa_16013000631, for the chip G11 */
		GFX_OP_PIPE_CONTROL(6),
		PIPE_CONTROL_INSTRUCTION_CACHE_INVALIDATE,
		0, 0, 0, 0
	};
	/* SPDX-SnippetEnd */
	const bool renders = class == XE_ENGINE_CLASS_RENDER;
	u32 first = renders ? 0 : 3;
	u32 end = xe->info.subplatform == XE_SUBPLATFORM_DG2_G11
		? ARRAY_SIZE(kCommands) : 3;

	if (xe->info.platform != XE_DG2
		|| (!renders && class != XE_ENGINE_CLASS_COMPUTE))
		return 0;
	if (_commands != NULL)
		*_commands = kCommands + first;
	return end - first;
}


static u32 commands_for_copies(struct xe_lrc* lrc, struct xe_hw_engine* engine,
	u32* batch, size_t room);

/* they are in their place already, and xe copies them onto themselves */
#define xe_configfs_get_ctx_restore_post_bb(card, class, commands) \
	({ \
		*(commands) = batch; \
		commands_for_copies(lrc, hwe, batch, max_len); \
	})

#include "xe_lrc.c"


/*	At the end of the start of a context, for the engine that copies: 16018031267 and
	16018063123. The other half of it is in r5_xe_wa.c. The command needs a place that
	it may write to. That is the end of the page that these commands are in, which has
	nothing. Only the copies of xe itself use this engine in R5, and they see all of the
	card's memory. A context without addresses, with which xe starts the engine, could
	not write anywhere: that one goes without. */
static u32
commands_for_copies(struct xe_lrc* lrc, struct xe_hw_engine* engine, u32* batch,
	size_t room)
{
	struct xe_gt* gt = lrc->gt;
	struct xe_device* xe = gt_to_xe(gt);
	u64 place;
	u32* command = batch;

	if (xe->info.platform != XE_DG2 || engine->class != XE_ENGINE_CLASS_COPY
		|| (lrc->desc & LRC_PRIVILEGE) == 0 || !xe_bo_is_vram(lrc->bo))
		return 0;
	if (room < (LRC_WA_BB_SIZE / 2) / sizeof(u32)) {
		xe_gt_WARN_ON(gt, true);
		return 0;
	}
	/* the commands are in the last page of the buffer */
	place = OWN_MEMORY + xe_bo_addr(lrc->bo, xe_bo_size(lrc->bo) - ROOM,
		XE_PAGE_SIZE) - xe_vram_region_dpa_base(xe->mem.vram);

	/* SPDX-SnippetBegin
	 * SPDX-License-Identifier: MIT
	 * SPDX-SnippetCopyrightText: Copyright © 2014 Intel Corporation
	 */
	/* Linux 7.3.11: i915/gt/intel_lrc.c, xehp_emit_fastcolor_blt_wabb() */
	*command++ = XY_FAST_COLOR_BLT_CMD | (16 - 2);
	*command++ = FIELD_PREP(XY_FAST_COLOR_BLT_MOCS_MASK, gt->mocs.uc_index) | 0x3f;
	*command++ = 0;
	*command++ = 4 << 16 | 1;
	*command++ = lower_32_bits(place);
	*command++ = upper_32_bits(place);
	memset(command, 0, 7 * sizeof(u32));
	command += 7;
	*command++ = 0x20004004;
	*command++ = 0x10;
	*command++ = 0;
	/* SPDX-SnippetEnd */
	return command - batch;
}
