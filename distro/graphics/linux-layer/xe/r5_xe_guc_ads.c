/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_guc_ads.c as it is, but GuC may not reset one engine of a Lunar Lake or an
 * Arc B when a job does not stop (14022293748 and 22019794406, r5_xe_safe.h). GuC reads
 * this from its settings when it starts, so it is there again after each reset. The
 * driver then hears nothing of that job, and resets the whole half of the card itself.
 */


#include "xe_guc_ads.h"


#define xe_guc_ads_populate linux_xe_guc_ads_populate
#define xe_guc_ads_populate_minimal linux_xe_guc_ads_populate_minimal

#include "xe_guc_ads.c"

#undef xe_guc_ads_populate
#undef xe_guc_ads_populate_minimal

#include "r5_xe_safe.h"


static void
keep_engines(struct xe_guc_ads* ads)
{
	if (r5_xe_is_safe_way(ads_to_xe(ads))) {
		ads_blob_write(ads, policies.global_flags,
			GLOBAL_POLICY_DISABLE_ENGINE_RESET);
	}
}


/* the settings for the first start of GuC, which only tells about the chip */
void
xe_guc_ads_populate_minimal(struct xe_guc_ads* ads)
{
	linux_xe_guc_ads_populate_minimal(ads);
	keep_engines(ads);
}


/* and those for each start after it */
void
xe_guc_ads_populate(struct xe_guc_ads* ads)
{
	linux_xe_guc_ads_populate(ads);
	keep_engines(ads);
}
