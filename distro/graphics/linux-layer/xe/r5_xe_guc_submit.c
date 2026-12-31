/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_guc_submit.c as it is, with one thing for Lunar Lake and Arc B
 * (r5_xe_safe.h). R5 asks GuC not to reset one engine (r5_xe_guc_ads.c), but the name
 * of that request speaks only of a job that does not stop. When GuC says that it did
 * reset one, for instance after a wrong address of a program, the whole half of the
 * card is reset right after it. So a second reset of one engine does not follow the
 * first.
 */


#include "xe_guc_submit.h"


#define xe_guc_exec_queue_reset_handler linux_xe_guc_exec_queue_reset_handler

#include "xe_guc_submit.c"

#undef xe_guc_exec_queue_reset_handler

#include "r5_xe_safe.h"


int
xe_guc_exec_queue_reset_handler(struct xe_guc* guc, u32* message, u32 length)
{
	int status = linux_xe_guc_exec_queue_reset_handler(guc, message, length);

	/* also when the message was no good: an engine was reset */
	if (r5_xe_is_safe_way(guc_to_xe(guc)))
		xe_gt_reset_async(guc_to_gt(guc));
	return status;
}
