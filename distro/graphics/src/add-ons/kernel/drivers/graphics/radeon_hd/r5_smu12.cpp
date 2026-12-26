/*
 * Copyright 2019 Advanced Micro Devices, Inc.
 * Copyright 2020 Advanced Micro Devices, Inc.
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * The SMU 12 mode-2 reset, from the kernel, for the M10 hang policy.
 * Ported from Linux v6.12, all MIT files of AMD (headers checked):
 *  - drivers/gpu/drm/amd/pm/swsmu/smu12/smu_v12_0.c:208-211
 *    smu_v12_0_mode2_reset: one message, SMU_MSG_GfxDeviceDriverReset,
 *    parameter SMU_RESET_MODE_2 (Copyright 2019 AMD);
 *  - drivers/gpu/drm/amd/pm/swsmu/smu_cmn.c:109-123 __smu_cmn_poll_stat,
 *    227-236 __smu_cmn_send_msg, 407-468 smu_cmn_send_smc_msg_with_param
 *    (Copyright 2020 AMD): wait for a non-zero response, then write the
 *    response 0, the parameter, the message, and wait again. The wait is
 *    usec_timeout * 20 one-microsecond steps, 2 s at the default 100 ms.
 *    SMU_RESP_OK is 1 (smu_cmn.c:82);
 *  - drivers/gpu/drm/amd/pm/swsmu/smu12/renoir_ppt.c:44-51 and 1516-1518:
 *    message C2PMSG_66 (0x0282), parameter C2PMSG_82 (0x0292), response
 *    C2PMSG_90 (0x029a), MP1 segment 0;
 *  - drivers/gpu/drm/amd/pm/swsmu/inc/pmfw_if/smu_v12_0_ppsmc.h:63
 *    PPSMC_MSG_GfxDeviceDriverReset 0x1E (Copyright 2019 AMD);
 *  - drivers/gpu/drm/amd/pm/swsmu/inc/amdgpu_smu.h:443 SMU_RESET_MODE_2,
 *    the value 2 of enum smu_reset_mode;
 *  - drivers/gpu/drm/amd/include/renoir_ip_offset.h:156 MP1_BASE
 *    instance 0 segment 0 is 0x00016000 (Copyright (C) 2019 AMD).
 * No GPL code. This is not the accelerant's copy in gfx9_start.cpp,
 * which stays part of the fixed ring start.
 *
 * GPU sensors design (docs/design/GPU-SENSORS.md, 13 Dec 2026): the SMU 12
 * metrics table, from Linux v6.18, MIT files of AMD:
 *  - drivers/gpu/drm/amd/pm/swsmu/smu12/smu_v12_0.c:268-286
 *    smu_v12_0_set_driver_table_location: SetDriverDramAddrHigh, then
 *    SetDriverDramAddrLow, with the table's MC address;
 *  - drivers/gpu/drm/amd/pm/swsmu/smu_cmn.c:958-1000 smu_cmn_update_table:
 *    TransferTableSmu2Dram with table_id | (argument << 16), then
 *    amdgpu_asic_invalidate_hdp, then the copy;
 *  - drivers/gpu/drm/amd/pm/swsmu/inc/pmfw_if/smu_v12_0_ppsmc.h:59-61
 *    PPSMC_MSG_SetDriverDramAddrHigh 0x1A, ...Low 0x1B,
 *    PPSMC_MSG_TransferTableSmu2Dram 0x1C;
 *  - drivers/gpu/drm/amd/pm/swsmu/inc/pmfw_if/smu12_driver_if.h:228
 *    TABLE_SMU_METRICS 7, and SmuMetrics_t (r5_smu12_metrics below);
 *  - drivers/gpu/drm/amd/amdgpu/hdp_v4_0.c:39-54 hdp_v4_0_invalidate_hdp:
 *    write 1 to mmHDP_READ_CACHE_INVALIDATE and read it back;
 *  - drivers/gpu/drm/amd/include/asic_reg/hdp/hdp_4_0_offset.h:50
 *    mmHDP_READ_CACHE_INVALIDATE 0x00d1, base index 0, and
 *    renoir_ip_offset.h:114 HDP_BASE instance 0 segment 0 0x00000F20.
 * One lock covers every message of this file, the mode-2 reset included,
 * so a sensor read never sends between the reset's writes. The reset's
 * order and registers are unchanged.
 */

#include "radeon_hd_private.h"

#include <KernelExport.h>
#include <OS.h>
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/* radeon_hd has its own lock.h (guard LOCK_H); this is the kernel's. */
#include <kernel/lock.h>
#include <string.h>
/* SPDX-SnippetEnd */


static const uint32 kMp1Seg0 = 0x00016000;
static const uint32 kSmnC2pMsg66 = 0x0282;
static const uint32 kSmnC2pMsg82 = 0x0292;
static const uint32 kSmnC2pMsg90 = 0x029a;
static const uint32 kMsgGfxDeviceDriverReset = 0x1E;
static const uint32 kResetMode2 = 2;
static const uint32 kRespNone = 0;
static const uint32 kRespOk = 1;
/* adev->usec_timeout (AMDGPU_MAX_USEC_TIMEOUT default 100000) * 20. */
static const int32 kPollSteps = 100000 * 20;
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static const uint32 kMsgSetDriverDramAddrHigh = 0x1A;
static const uint32 kMsgSetDriverDramAddrLow = 0x1B;
static const uint32 kMsgTransferTableSmu2Dram = 0x1C;
static const uint32 kTableSmuMetrics = 7;
static const uint32 kHdpSeg0 = 0x00000F20;
static const uint32 kHdpReadCacheInvalidate = 0x00d1;

static mutex sSmuLock = MUTEX_INITIALIZER("r5 smu12");
/* The SMU knows the table's address. Cleared by a mode-2 reset, after
 * which Linux sends it again (smu_v12_0_set_driver_table_location runs in
 * the SMU's resume). */
static bool sTableSent = false;
static uint64 sTableMc = 0;
/* SPDX-SnippetEnd */


static uint32
smu_byte(uint32 index)
{
	return (kMp1Seg0 + index) * 4u;
}


static bool
smu_fits(radeon_info* info, uint32 offset)
{
	area_info area;
	if (info == NULL || info->registers == 0 || info->registers_area < 0)
		return false;
	if (get_area_info(info->registers_area, &area) != B_OK)
		return false;
	return (uint64)offset + sizeof(uint32) <= area.size;
}


static uint32
smu_read(radeon_info* info, uint32 offset)
{
	return *(volatile uint32*)(info->registers + offset);
}


static void
smu_write(radeon_info* info, uint32 offset, uint32 value)
{
	*(volatile uint32*)(info->registers + offset) = value;
}


/* __smu_cmn_poll_stat: the response register, or 0 after the timeout.
 * Linux waits in udelay(1) steps. After the first millisecond this
 * sleeps between reads, so a slow SMU does not hold a CPU for 2 s; the
 * wait is at least as long as Linux's. */
static uint32
smu_poll(radeon_info* info)
{
	uint32 reg = kRespNone;
	for (int32 timeout = kPollSteps; timeout > 0; timeout--) {
		reg = smu_read(info, smu_byte(kSmnC2pMsg90));
		if (reg != kRespNone)
			break;
		if (kPollSteps - timeout < 1000)
			spin(1);
		else {
			snooze(10);
			timeout -= 9;
		}
	}
	return reg;
}


/* smu_v12_0_mode2_reset through smu_cmn_send_smc_msg_with_param. The
 * SMU has answered messages since boot (the ring start sent one), so
 * the first poll is not skipped. A busy SMU (still 0 after the wait)
 * gets no message. Returns true when the SMU answered SMU_RESP_OK. */
/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
static bool smu12_mode2_reset(radeon_info* info, uint32* before,
	uint32* after);


extern "C" bool
r5_smu12_mode2_reset(radeon_info* info, uint32* before, uint32* after)
{
	mutex_lock(&sSmuLock);
	bool ok = smu12_mode2_reset(info, before, after);
	sTableSent = false;
	mutex_unlock(&sSmuLock);
	return ok;
}


/* After a sleep the SMU hears again where its table goes, before the next
 * read. */
extern "C" void
r5_smu12_forget_table()
{
	mutex_lock(&sSmuLock);
	sTableSent = false;
	mutex_unlock(&sSmuLock);
}


static bool
smu12_mode2_reset(radeon_info* info, uint32* before, uint32* after)
/* SPDX-SnippetEnd */
{
	uint32 resp = smu_byte(kSmnC2pMsg90);
	if (before != NULL)
		*before = 0xffffffffu;
	if (after != NULL)
		*after = 0xffffffffu;
	if (!smu_fits(info, smu_byte(kSmnC2pMsg66))
		|| !smu_fits(info, smu_byte(kSmnC2pMsg82)) || !smu_fits(info, resp))
		return false;
	uint32 reg = smu_poll(info);
	if (before != NULL)
		*before = reg;
	if (reg == kRespNone)
		return false;
	smu_write(info, resp, 0);
	smu_write(info, smu_byte(kSmnC2pMsg82), kResetMode2);
	smu_write(info, smu_byte(kSmnC2pMsg66), kMsgGfxDeviceDriverReset);
	reg = smu_poll(info);
	if (after != NULL)
		*after = reg;
	return reg == kRespOk;
}


/* SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT */
/* smu_cmn_send_smc_msg_with_param for one sensor message: wait for the
 * previous answer, then response 0, parameter, message, and wait. With
 * sSmuLock. */
static bool
smu_send(radeon_info* info, uint32 message, uint32 parameter,
	const volatile bool* resetting)
{
	if (resetting != NULL && *resetting)
		return false;
	/* One syslog line per message and boot when it fails (the messages are
	 * 0x1A to 0x1C), so a failing step shows without a line per read. */
	static uint32 sLogged = 0;
	uint32 bit = 1u << (message & 31);
	uint32 resp = smu_byte(kSmnC2pMsg90);
	if (!smu_fits(info, smu_byte(kSmnC2pMsg66))
		|| !smu_fits(info, smu_byte(kSmnC2pMsg82)) || !smu_fits(info, resp)) {
		if ((sLogged & bit) == 0) {
			sLogged |= bit;
			dprintf("radeon_hd: sensors: SMU message 0x%" B_PRIx32 ": mailbox"
				" outside the register window\n", message);
		}
		return false;
	}
	uint32 before = smu_poll(info);
	if (before == kRespNone) {
		if ((sLogged & bit) == 0) {
			sLogged |= bit;
			dprintf("radeon_hd: sensors: SMU message 0x%" B_PRIx32 " not sent:"
				" the previous one has no answer\n", message);
		}
		return false;
	}
	smu_write(info, resp, 0);
	smu_write(info, smu_byte(kSmnC2pMsg82), parameter);
	smu_write(info, smu_byte(kSmnC2pMsg66), message);
	uint32 answer = smu_poll(info);
	if (answer != kRespOk && (sLogged & bit) == 0) {
		sLogged |= bit;
		dprintf("radeon_hd: sensors: SMU message 0x%" B_PRIx32 " parameter"
			" 0x%" B_PRIx32 " answered 0x%" B_PRIx32 "\n", message, parameter,
			answer);
	}
	return answer == kRespOk;
}


/* hdp_v4_0_invalidate_hdp: the CPU reads the table through the BAR. */
static void
hdp_invalidate(radeon_info* info)
{
	uint32 offset = (kHdpSeg0 + kHdpReadCacheInvalidate) * 4u;
	if (!smu_fits(info, offset))
		return;
	smu_write(info, offset, 1);
	(void)smu_read(info, offset);
}


/* The SMU 12 metrics table into out (at most bytes). tableMc is the MC
 * address of a 4 KiB driver table in VRAM and table its CPU view, both
 * from the GFX9 kernel start. Returns false when the SMU did not answer;
 * out is then unchanged. */
extern "C" bool
r5_smu12_read_metrics(radeon_info* info, uint64 tableMc,
	const volatile uint8* table, void* out, size_t bytes,
	const volatile bool* resetting)
{
	if (info == NULL || tableMc == 0 || table == NULL || out == NULL
		|| bytes > 4096)
		return false;
	mutex_lock(&sSmuLock);
	bool ok = resetting == NULL || !*resetting;
	if (ok && (!sTableSent || sTableMc != tableMc)) {
		ok = smu_send(info, kMsgSetDriverDramAddrHigh,
				(uint32)(tableMc >> 32), resetting)
			&& smu_send(info, kMsgSetDriverDramAddrLow, (uint32)tableMc,
				resetting);
		sTableSent = ok;
		sTableMc = ok ? tableMc : 0;
	}
	if (ok) {
		ok = smu_send(info, kMsgTransferTableSmu2Dram, kTableSmuMetrics,
			resetting);
	}
	if (ok) {
		hdp_invalidate(info);
		uint8* to = (uint8*)out;
		for (size_t i = 0; i < bytes; i++)
			to[i] = table[i];
	}
	mutex_unlock(&sSmuLock);
	return ok;
}
/* SPDX-SnippetEnd */
