/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * xe's xe_gt_idle.c as it is, but the parts of a Lunar Lake and an Arc B do not go to
 * sleep one by one (r5_xe_safe.h). It is the only file of xe that writes the two
 * registers for sleep. Sleep of the whole is in r5_xe_guc_rc.c.
 */


#include "regs/xe_gt_regs.h"
#include "xe_device.h"
#include "xe_mmio.h"

#include "r5_xe_safe.h"


static void
write_without_sleep(struct xe_mmio* mmio, struct xe_reg place, u32 value)
{
	if (r5_xe_is_safe_way(mmio->tile->xe)
			&& (place.addr == POWERGATE_ENABLE.addr || place.addr == RC_CONTROL.addr))
		value = 0;
	xe_mmio_write32(mmio, place, value);
}


#define xe_mmio_write32 write_without_sleep

#include "xe_gt_idle.c"
