/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * As r5_amdgpu_steps.h, for dc_dmub_srv.c: every command for the firmware of the
 * screens, and each wait for it that is long or in vain. The first bytes are those
 * that scripts/hw-trace/dmub-commands.py gives of a recording of Linux.
 */
#ifndef R5_AMDGPU_DMUB_STEPS_H
#define R5_AMDGPU_DMUB_STEPS_H


#include <r5_layer_haiku.h>

/* what declares a function of these comes first */
#include <linux/ktime.h>
#include "dm_services_types.h"
#include "dmub/dmub_srv.h"

/* a wait that is worth a line, in microseconds */
#define R5_DMUB_LONG_WAIT	10000


static inline enum dmub_status
r5_dmub_queue(struct dmub_srv* service, const union dmub_rb_cmd* command)
{
	const u8* bytes = (const u8*)command;

	lx_layer_step("screen firmware: %02x %02x %02x %02x, %02x %02x %02x %02x "
		"%02x %02x %02x %02x %02x %02x %02x\n", bytes[0], bytes[1], bytes[2],
		bytes[3], bytes[4], bytes[5], bytes[6], bytes[7], bytes[8], bytes[9],
		bytes[10], bytes[11], bytes[12], bytes[13], bytes[14]);
	return dmub_srv_fb_cmd_queue(service, command);
}


static inline enum dmub_status
r5_dmub_wait(struct dmub_srv* service, u32 limit)
{
	ktime_t start = ktime_get();
	enum dmub_status status = dmub_srv_wait_for_idle(service, limit);
	s64 time = ktime_us_delta(ktime_get(), start);

	if (status != DMUB_STATUS_OK || time >= R5_DMUB_LONG_WAIT) {
		lx_layer_step("screen firmware: %s after %lld us\n",
			status == DMUB_STATUS_OK ? "done" : "NOT done", time);
	}
	return status;
}


#define dmub_srv_fb_cmd_queue(service, command) \
	r5_dmub_queue(service, command)
#define dmub_srv_wait_for_idle(service, limit)	r5_dmub_wait(service, limit)


#endif	/* R5_AMDGPU_DMUB_STEPS_H */
