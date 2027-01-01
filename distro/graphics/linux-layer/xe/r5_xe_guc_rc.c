/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_guc_rc.c as it is, but Lunar Lake and Arc B do not sleep (r5_xe_safe.h).
 * xe asks for sleep each time that it loaded GuC: at the start and after a reset.
 * There R5 takes it back, as xe does itself on Ponte Vecchio.
 */


#include "xe_guc_rc.h"


#define xe_guc_rc_enable linux_xe_guc_rc_enable

#include "xe_guc_rc.c"

#undef xe_guc_rc_enable

#include "r5_xe_safe.h"


/*	xe_guc_rc_disable() says nothing when it fails. A card that may still sleep must not
	go on: the start fails with this error, and so does a reset. */
static int
stay_awake(struct xe_guc* guc)
{
	struct xe_gt* gt = guc_to_gt(guc);
	int status;

	CLASS(xe_force_wake, awake)(gt_to_fw(gt), XE_FW_GT);
	if (!xe_force_wake_ref_has_domain(awake.domains, XE_FW_GT))
		return -ETIMEDOUT;
	status = guc_action_setup_gucrc(guc, GUCRC_HOST_CONTROL);
	if (status != 0)
		return status;
	return xe_gt_idle_disable_c6(gt);
}


int
xe_guc_rc_enable(struct xe_guc* guc)
{
	if (r5_xe_is_safe_way(guc_to_xe(guc)))
		return stay_awake(guc);
	return linux_xe_guc_rc_enable(guc);
}
