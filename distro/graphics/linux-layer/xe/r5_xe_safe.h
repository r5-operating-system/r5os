/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The safe way around seven faults of Lunar Lake and Arc B (graphics 20.x). No free
 * file says which chips have them, so R5 does without the parts of the chip that go
 * wrong, on all of them (docs/design/GPU-LINUX-CORE.md, section 18):
 *
 *	22022079272	all addresses are forgotten each time, never a range:
 *				r5_xe_guc_tlb_inval.c. And the engine itself forgets them before each
 *				job: r5_xe.c.
 *	14022866841, 13011645652, 14020001231
 *				the card does not sleep: r5_xe_guc_rc.c and r5_xe_gt_idle.c.
 *	14022293748, 22019794406
 *				the whole renderer is reset after a hang, not one engine:
 *				r5_xe_guc_ads.c and r5_xe_guc_submit.c. Who only waited for the
 *				one that hung keeps its queue.
 *	16010904313	the clock of a job is read again: xe_wa_oob.rules.
 */
#ifndef R5_XE_SAFE_H
#define R5_XE_SAFE_H


#include "xe_device_types.h"


/* whether the card goes the safe way; an Arc A (graphics 12.55) does not */
static inline bool
r5_xe_is_safe_way(const struct xe_device* xe)
{
	return GRAPHICS_VER(xe) == 20;
}


#endif	/* R5_XE_SAFE_H */
