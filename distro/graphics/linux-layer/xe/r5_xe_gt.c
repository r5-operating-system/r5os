/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_gt.c as it is, with a repair for Arc A that i915 has and xe does not
 * (22011100796): before the whole renderer is reset, its engines are, each by itself.
 */


#include "regs/xe_gt_regs.h"
#include "xe_device.h"
#include "xe_gsc.h"
#include "xe_gt.h"
#include "xe_mmio.h"


/* SPDX-SnippetBegin
 * SPDX-License-Identifier: MIT
 * SPDX-SnippetCopyrightText: Copyright © 2022 Intel Corporation
 */
/* Linux 7.3.11: i915/gt/intel_gt_regs.h, get_reset_domain() in
	i915/gt/intel_engine_cs.c */
#define GRDOM_RENDER			REG_BIT(1)
#define GRDOM_BLT				REG_BIT(2)
#define GRDOM_MEDIA(instance)	REG_BIT(5 + (instance))
#define GRDOM_VECS(instance)	REG_BIT(13 + (instance))

static u32
reset_domain(const struct xe_hw_engine* engine)
{
	switch (engine->class) {
		case XE_ENGINE_CLASS_RENDER:
		case XE_ENGINE_CLASS_COMPUTE:
			return GRDOM_RENDER;
		case XE_ENGINE_CLASS_COPY:
			return GRDOM_BLT;
		case XE_ENGINE_CLASS_VIDEO_DECODE:
			return GRDOM_MEDIA(engine->instance);
		case XE_ENGINE_CLASS_VIDEO_ENHANCE:
			return GRDOM_VECS(engine->instance);
		default:
			return 0;
	}
}
/* SPDX-SnippetEnd */


/*	As good as it goes: the reset of everything comes after it. i915 also stops the
	part for video that two engines share, when one of them uses it; R5 has no video
	on these cards. */
static void
reset_engines(struct xe_gt* gt)
{
	struct xe_hw_engine* engine;
	enum xe_hw_engine_id id;
	u32 domains = 0;

	if (gt_to_xe(gt)->info.platform != XE_DG2)
		return;
	for_each_hw_engine(engine, gt, id)
		domains |= reset_domain(engine);
	xe_mmio_write32(&gt->mmio, GDRST, domains);
	xe_mmio_wait32(&gt->mmio, GDRST, domains, 0, 5000, NULL, false);
}


/* do_gt_reset() calls it right before the reset, and right after it */
#define xe_gsc_wa_14015076503(gt, before) \
	({ \
		xe_gsc_wa_14015076503(gt, before); \
		if (before) \
			reset_engines(gt); \
	})

#include "xe_gt.c"
