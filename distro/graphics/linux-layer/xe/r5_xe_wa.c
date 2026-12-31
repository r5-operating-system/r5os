/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_wa.c as it is, with the repairs of registers for Arc A (graphics 12.55)
 * that i915 has and xe does not: xe takes that chip only when it is told to. They
 * are in the same lists, so xe writes them again after a reset, and gives the ones of
 * an engine to the small processor of the card. The other repairs of this kind are in
 * r5_xe_lrc.c and r5_xe_gt.c.
 */


#define xe_wa_process_gt linux_xe_wa_process_gt
#define xe_wa_process_engine linux_xe_wa_process_engine

#include "xe_wa.c"

#undef xe_wa_process_gt
#undef xe_wa_process_engine


/* SPDX-SnippetBegin
 * SPDX-License-Identifier: MIT
 * SPDX-SnippetCopyrightText: Copyright © 2014-2018 Intel Corporation
 */
/* Linux 7.3.11: i915/gt/intel_engine_regs.h and i915/gt/intel_workarounds.c */
#define ECOSKPD(base)	XE_REG((base) + 0x1d0, XE_REG_OPTION_MASKED)
#define XEHP_BLITTER_SCHEDULING_MODE_MASK	REG_GENMASK(12, 11)
#define XEHP_BLITTER_ROUND_ROBIN_MODE \
	REG_FIELD_PREP(XEHP_BLITTER_SCHEDULING_MODE_MASK, 1)

static const struct xe_rtp_table_sr r5_gt_was = XE_RTP_TABLE_SR(
	{
		XE_RTP_NAME("14010648519"),
		XE_RTP_RULES(PLATFORM(DG2)),
		XE_RTP_ACTIONS(SET(XEHP_L3NODEARBCFG, XEHP_LNESPARE))
	},
);

/* the other half of these is a command for each context, in r5_xe_lrc.c */
static const struct xe_rtp_table_sr r5_engine_was = XE_RTP_TABLE_SR(
	{
		XE_RTP_NAME("16018031267, 16018063123"),
		XE_RTP_RULES(PLATFORM(DG2), ENGINE_CLASS(COPY)),
		XE_RTP_ACTIONS(FIELD_SET(ECOSKPD(0), XEHP_BLITTER_SCHEDULING_MODE_MASK,
			XEHP_BLITTER_ROUND_ROBIN_MODE, XE_RTP_ACTION_FLAG(ENGINE_BASE)))
	},
);
/* SPDX-SnippetEnd */


void
xe_wa_process_gt(struct xe_gt* gt)
{
	struct xe_rtp_process_ctx context = XE_RTP_PROCESS_CTX_INITIALIZER(gt);

	linux_xe_wa_process_gt(gt);
	xe_rtp_process_to_sr(&context, &r5_gt_was, &gt->reg_sr, false);
}


void
xe_wa_process_engine(struct xe_hw_engine* engine)
{
	struct xe_rtp_process_ctx context = XE_RTP_PROCESS_CTX_INITIALIZER(engine);

	linux_xe_wa_process_engine(engine);
	xe_rtp_process_to_sr(&context, &r5_engine_was, &engine->reg_sr, false);
}
