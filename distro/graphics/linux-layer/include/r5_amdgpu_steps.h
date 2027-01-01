/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Says each step of AMD's driver before it happens (lx_layer_step()), without a
 * change in the driver. Only its calls look like these macros: in a struct the
 * name is followed by a ")", and a macro does not expand in itself. For the files
 * that scripts/linux-layer-files.sh gives it to.
 */
#ifndef R5_AMDGPU_STEPS_H
#define R5_AMDGPU_STEPS_H


#include <r5_layer_haiku.h>

/* what declares a function of these comes first */
#include <linux/types.h>
#include "amdgpu_ring.h"


#define r5_step_of_block(what, block) \
	(lx_layer_step(what " %s\n", (block)->version->funcs->name), (block))

/* amdgpu_device.c */
#define early_init(block)	early_init(r5_step_of_block("look at", block))
#define sw_init(block)		sw_init(r5_step_of_block("prepare", block))
#define hw_init(block)		hw_init(r5_step_of_block("start", block))
#define late_init(block)	late_init(r5_step_of_block("finish", block))

/* gfx_v9_0.c, sdma_v4_0.c and those of other cards */
#define amdgpu_ring_test_helper(ring) \
	amdgpu_ring_test_helper((lx_layer_step("try ring %s\n", (ring)->name), (ring)))

/* amdgpu_psp.c: the security processor's next command is ready for it */
#define ring_set_wptr(psp, value) \
	ring_set_wptr((lx_layer_step("security processor: command %#x, file %u\n", \
		(psp)->cmd_buf_mem != NULL ? (psp)->cmd_buf_mem->cmd_id : 0, \
		(psp)->cmd_buf_mem != NULL \
			? (psp)->cmd_buf_mem->cmd.cmd_load_ip_fw.fw_type : 0), \
		(psp)), (value))

/* smu_cmn.c */
#define send_msg(control, message) \
	send_msg((lx_layer_step("power firmware: %s, %#x\n", \
		smu_get_message_name((control)->smu, (message)->msg), \
		(message)->args[0]), (control)), (message))


#endif	/* R5_AMDGPU_STEPS_H */
