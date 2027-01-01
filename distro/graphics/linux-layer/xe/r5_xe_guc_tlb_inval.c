/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_guc_tlb_inval.c as it is, but Lunar Lake and Arc B never ask GuC to forget
 * a range of addresses (22022079272, r5_xe_safe.h). They ask for all of them, as xe
 * does itself on a chip that knows no ranges. Every request for the addresses of
 * programs looks at this one flag.
 */


#include "xe_guc_tlb_inval.h"


#define xe_guc_tlb_inval_init_early linux_xe_guc_tlb_inval_init_early

#include "xe_guc_tlb_inval.c"

#undef xe_guc_tlb_inval_init_early

#include "r5_xe_safe.h"


/* for each half of the card, before the first request */
void
xe_guc_tlb_inval_init_early(struct xe_guc* guc, struct xe_tlb_inval* requests)
{
	struct xe_device* xe = guc_to_xe(guc);

	if (r5_xe_is_safe_way(xe))
		xe->info.has_range_tlb_inval = 0;
	linux_xe_guc_tlb_inval_init_early(guc, requests);
}
