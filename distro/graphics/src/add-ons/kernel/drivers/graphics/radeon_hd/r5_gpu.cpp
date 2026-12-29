/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * AMD backend for the render node /dev/gpu/radeon_hd/<n>. The graphics
 * node is unchanged. This file fills r5_gpu_backend_ops and keeps the
 * calls into r5_gfx9_*. The core does not name AMD register types, and
 * since step I2a of the Intel GPU plan includes no radeon_hd header: the
 * VMIDs, the VA layout, the PM4 job-buffer rules, the file page tables
 * and the log prefix are decided here.
 */

#include "radeon_hd_private.h"
#include "gfx9_start.h"
#include "r5_gpu_internal.h"
#include "r5_cs.h"
#include "r5_log.h"
#include "r5_vm.h"
#include "r5_vmid.h"
#include "r5_sched.h"
#include "r5_wait.h"
#include "r5_hang.h"
#include "r5_hang_ib.h"
#include "r5_stage_p.h"
#include "r5_stage_r1.h"
#include "r5_passport.h"

#include <KernelExport.h>
#include <kernel.h>
/* radeon_hd has its own lock.h (guard LOCK_H); the VM headers need the
 * kernel's (mutex, rw_lock), so it is named by its path. */
#include <kernel/lock.h>
#include <r5_sleep.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMArea.h>
#include <vm/VMCache.h>
#include <vm/vm.h>

#include <driver_settings.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


area_id r5_gfx9_map_vram(uint64 offset, uint64 bytes, void** address);


extern radeon_info* gDeviceInfo[];
extern mutex gLock;
static bool sAmdDetached = false;
extern "C" bool r5_gfx9_started(void);


static const uint32 kGcSegment = 0x2000;
static const uint32 kNbioSegment = 0x0D20;
static const uint32 kStrapIndex = 0x000f;
static const uint32 kStrapMask = 0x0F000000u;
static const uint32 kStrapShift = 24;
static const uint32 kShaderArrayConfig = 0x026f;
static const uint32 kUserShaderArrayConfig = 0x0270;
static const uint32 kGbAddrConfig = 0x063e;
static const uint32 kRbBackendDisable = 0x063d;
static const uint32 kUserRbBackendDisable = 0x06df;
static const uint32 kRbDisableShift = 16;
static const uint32 kRbDisableMask = 0x00ff0000u;
/* gfx_v9_0 for IP 9.3.0: one shader engine, one array, two backends. */
static const uint32 kMaxBackendsPerSe = 2;
static const uint32 kInactiveShift = 16;
static const uint32 kInactiveMask = 0xffff0000u;

/* Kernel jobs (mark, stage P, the copies) use fence context 0. */
static int32 sKernelPreamble;

/* GPU performance round 1 (docs/design/GPU-PERF-ROUND-1.md). Off unless
 * the radeon_hd settings say true. gfx9_vram_cached (K1): a user VRAM page
 * is MTYPE_NC, cached in the GPU L2, as Linux gmc_v9_0_get_coherence_flags
 * maps it; the job's end-of-pipe RELEASE_MEM (kR5CsEvent) writes the L2
 * back. gfx9_flush_on_change (K3): amd_as_bind follows r5_vmid_reserve's
 * flush answer, as amdgpu_vmid_grab does. */
static int sVramCached = 0;
static int sFlushOnChange = 0;
static int sVramPteLogged = 0;


static void gpu_ib_words(const char* why, uint64 ownVa = 0);
static void gpu_dump_priv();


void
gpu_cache_log_settings()
{
	bool debugOn = false;
	bool selftestOn = false;
	bool submitLogOn = false;
	bool traceOn = false;
	bool renderOn = false;
	uint32 hangTest = 0;
	void* settings = load_driver_settings("radeon_hd");
	r5_gpu_core_settings(settings);
	if (settings != NULL) {
		/* gpu_hang_test <n>: a test switch, off by default. */
		const char* hang = get_driver_parameter(settings, "gpu_hang_test",
			"0", "0");
		if (hang != NULL)
			hangTest = (uint32)strtoul(hang, NULL, 10);
		debugOn = get_driver_boolean_parameter(settings, "gpu_debug",
			false, true);
		traceOn = get_driver_boolean_parameter(settings, "gpu_trace",
			false, true);
		selftestOn = get_driver_boolean_parameter(settings, "gpu_selftest",
			false, true);
		submitLogOn = get_driver_boolean_parameter(settings, "gpu_submit_log",
			false, true);
		renderOn = r5_gpu_switch_named(settings, "gpu_render") != 0;
		r5_gfx9_set_flush_fence(get_driver_boolean_parameter(settings,
			"gfx9_flush_fence", false, true) ? 1 : 0);
		r5_gfx9_set_pasid_map(r5_gpu_switch_named(settings,
			"gfx9_pasid_map"));
		r5_gfx9_set_ce_meta(get_driver_boolean_parameter(settings,
			"gfx9_ce_meta", false, true) ? 1 : 0);
		r5_gfx9_set_cond_exec(get_driver_boolean_parameter(settings,
			"gfx9_cond_exec", false, true) ? 1 : 0);
		r5_gfx9_set_gds_switch(get_driver_boolean_parameter(settings,
			"gfx9_gds_switch", false, true) ? 1 : 0);
		sDeferred = get_driver_boolean_parameter(settings,
			"gfx9_deferred_free", false, true) ? 1 : 0;
		/* GPU performance round 1 (K1, K3, K4): default on for a
		 * release-supported GPU since stick 1 (15 Dec 2026); "false"
		 * turns one off. */
		sVramCached = r5_gpu_switch_named(settings, "gfx9_vram_cached");
		sFlushOnChange = r5_gpu_switch_named(settings,
			"gfx9_flush_on_change");
		r5_gfx9_set_lean_submit(r5_gpu_switch_named(settings,
			"gfx9_lean_submit"));
		unload_driver_settings(settings);
	} else {
		renderOn = r5_gpu_switch_named(NULL, "gpu_render") != 0;
		r5_gfx9_set_flush_fence(0);
		r5_gfx9_set_pasid_map(r5_gpu_switch_named(NULL, "gfx9_pasid_map"));
		r5_gfx9_set_ce_meta(0);
		r5_gfx9_set_cond_exec(0);
		r5_gfx9_set_gds_switch(0);
		sDeferred = 0;
		sVramCached = r5_gpu_switch_named(NULL, "gfx9_vram_cached");
		sFlushOnChange = r5_gpu_switch_named(NULL, "gfx9_flush_on_change");
		r5_gfx9_set_lean_submit(r5_gpu_switch_named(NULL,
			"gfx9_lean_submit"));
	}
	r5_gfx9_set_flush_on_change(sFlushOnChange);
	r5_gfx9_set_perf_log(debugOn ? 1 : 0);
	if (sVramCached || sFlushOnChange) {
		dprintf("radeon_hd: perf round 1 vram mtype %s, vm flush %s\n",
			sVramCached ? "nc" : "uc",
			sFlushOnChange ? "on change" : "every job");
	}
	r5_gfx9_set_defer_stamp(sDeferred ? gpu_defer_stamp : 0);
	sDebugOn = debugOn ? 1 : 0;
	sTraceOn = traceOn ? 1 : 0;
	sSelftestOn = selftestOn ? 1 : 0;
	sSubmitLogOn = submitLogOn ? 1 : 0;
	sRenderOn = renderOn ? 1 : 0;
	sHangTest = hangTest;
}


static uint32
gpu_mmio(radeon_info* info, uint32 segment, uint32 index)
{
	uint32 byte = (segment + index) * 4u;
	if (info == NULL || info->open_count <= 0 || info->init_status != B_OK
		|| info->registers_area < 0 || info->registers == 0)
		return 0xffffffffu;
	return *(volatile uint32*)(info->registers + byte);
}


static uint32
gpu_strap_rev(radeon_info* info)
{
	/* nbio_v7_0_get_rev_id: mmRCC_DEV0_EPF0_STRAP0 in NBIO segment 2. */
	uint32 strap = gpu_mmio(info, kNbioSegment, kStrapIndex);
	return (strap & kStrapMask) >> kStrapShift;
}


static uint32
gpu_active_cus(radeon_info* info, uint32 cuPerSh, uint32* _bitmap)
{
	if (cuPerSh == 0 || cuPerSh > 16)
		return 0;
	uint32 cc = gpu_mmio(info, kGcSegment, kShaderArrayConfig);
	uint32 user = gpu_mmio(info, kGcSegment, kUserShaderArrayConfig);
	uint32 inactive = ((cc | user) & kInactiveMask) >> kInactiveShift;
	uint32 mask = (1u << cuPerSh) - 1u;
	uint32 bitmap = (~inactive) & mask;
	uint32 count = 0;
	for (uint32 bit = bitmap; bit != 0; bit >>= 1)
		count += bit & 1u;
	if (_bitmap != NULL)
		*_bitmap = bitmap;
	gpu_log_cu(cc, user, count, bitmap);
	return count;
}


/* gfx_v9_0_get_rb_active_bitmap and gfx_v9_0_setup_rb. One SE and one
 * SH, so this does not write GRBM_GFX_INDEX. num is the pipe count
 * Linux puts in num_rb_pipes (max backends times shader engines).
 * mask is backend_enable_mask. */
static void
gpu_rb(radeon_info* info, uint32 rbPerSe, uint32* num, uint32* mask)
{
	if (rbPerSe == 0 || rbPerSe > 8)
		rbPerSe = kMaxBackendsPerSe;
	uint32 cc = gpu_mmio(info, kGcSegment, kRbBackendDisable);
	uint32 user = gpu_mmio(info, kGcSegment, kUserRbBackendDisable);
	uint32 disabled = ((cc | user) & kRbDisableMask) >> kRbDisableShift;
	uint32 bits = (1u << rbPerSe) - 1u;
	uint32 active = (~disabled) & bits;
	if (num != NULL)
		*num = kMaxBackendsPerSe;
	if (mask != NULL)
		*mask = active;
	if (r5_log_allow(0, 0, R5_LOG_ONCE, &sErrorLines, &sOnceBits, R5_ONCE_RB))
	dprintf("radeon_hd: rb num %lu mask %lx cc %08lx user %08lx\n",
		(unsigned long)kMaxBackendsPerSe, (unsigned long)active,
		(unsigned long)cc, (unsigned long)user);
}








static status_t
gpu_get_info(gpu_client* client, void* buffer, size_t length)
{
	radeon_info* info = client != NULL ? (radeon_info*)client->info : NULL;
	if (info == NULL || info->pci == NULL || buffer == NULL || length < 8)
		return B_BAD_VALUE;
	if (!is_user_address_range(buffer, length))
		return B_BAD_ADDRESS;
	uint32 claimed = 0;
	if (user_memcpy(&claimed, buffer, sizeof(claimed)) != B_OK)
		return B_BAD_ADDRESS;
	if (claimed > length)
		return B_BAD_VALUE;

	r5_gpu_info out;
	memset(&out, 0, sizeof(out));
	out.size = (uint32)sizeof(out);
	out.version = 1;
	out.api_major = R5_GPU_API_MAJOR;
	out.api_minor = R5_GPU_API_MINOR;
	out.vendor = 0x1002;
	out.device = info->pci->device_id;
	out.revision = info->pci->revision;
	/* The settings file is read before the lock. */
	bool render = gpu_render_enabled();
	gpu_lock();
	/* Off until reboot: no render, and lost for every file. */
	if (render && !sGpuOff)
		out.capabilities = R5_GPU_CAP_RENDER;
	if (gpu_gone(client))
		out.capabilities |= R5_GPU_CAP_LOST;
	if (gpu_gone(client) && client != NULL
		&& (client == sGuilty || client->guilty || client->faulted))
		out.capabilities |= R5_GPU_CAP_GUILTY;
	if (sAvailable && !sGpuOff)
		out.capabilities |= R5_GPU_CAP_AVAILABLE;
	/* NULL settings: the default of a switch, on only on a
	 * release-supported GPU without "gpu false" (r5_gpu_checks.h). */
	if (sAvailable && !sGpuOff
		&& r5_gpu_switch_named(NULL, "gpu_release") != 0)
		out.capabilities |= R5_GPU_CAP_RELEASE;
	out.va_offset = R5_GPU_VA_OFFSET;
	out.va_max = R5_GPU_VA_MAX;
	/* amdgpu_kms.c for this VM: the hole ends at AMDGPU_GMC_HOLE_END
	 * and the high manager runs up to the byte size minus the reserved
	 * top. The page tables are the existing 4-level tables. */
	out.high_va_offset = R5_GPU_HIGH_VA_OFFSET;
	out.high_va_max = R5_GPU_HIGH_VA_MAX;
	out.vendor_block_size = (uint32)sizeof(r5_gpu_amd_info);
	out.vendor_block_version = 1;
	out.bus = info->pci->bus;
	out.dev = info->pci->device;
	out.func = info->pci->function;
	out.subsystem_vendor = info->pci->u.h0.subsystem_vendor_id;
	out.subsystem_device = info->pci->u.h0.subsystem_id;
	if (info->shared_info != NULL) {
		out.vram_bytes = (uint64)info->shared_info->frame_buffer_size * 1024ull;
		// Review of the VRAM fallback (16 Nov 2026): this was the VRAM
		// size again, which is the PCI frame buffer window and no GTT
		// measure. GTT is what BO_CREATE allows a file: the limit below.
		// RADV sizes its heaps from it, app_server its window memory.
		out.gtt_bytes = gpu_gtt_limit();
		if (out.gtt_bytes == 0)
			out.gtt_bytes = out.vram_bytes;
	}
	/* M11 step 3b: the memory, not the handles. A shared buffer has a
	 * slot in each file that holds it and is counted once. */
	for (uint32 i = 0; i < sMaxBo; i++) {
		if (!sBacking[i].live)
			continue;
		if (sBacking[i].domain == R5_GPU_DOMAIN_VRAM)
			out.vram_usage += sBacking[i].bytes;
		else if (sBacking[i].domain == R5_GPU_DOMAIN_GTT)
			out.gtt_usage += sBacking[i].bytes;
	}
	/* The whole BAR is CPU-visible on this APU. There is no invisible heap. */
	out.visible_vram_usage = out.vram_usage;
	gpu_unlock();
	size_t copy = sizeof(out);
	if (length < copy)
		copy = length;
	if (user_memcpy(buffer, &out, copy) != B_OK)
		return B_BAD_ADDRESS;
	if (length < sizeof(out) + sizeof(r5_gpu_amd_info))
		return B_OK;

	r5_gpu_amd_info amd;
	memset(&amd, 0, sizeof(amd));
	amd.size = (uint32)sizeof(amd);
	amd.version = 1;
	mutex_lock(&gLock);
	bool ready = info->open_count > 0 && info->init_status == B_OK
		&& info->registers_area >= 0 && info->registers != 0;
	if (!ready) {
		mutex_unlock(&gLock);
		return B_NO_INIT;
	}
	uint32 strap = gpu_strap_rev(info);
	uint32 bitmap = 0;
	amd.device.device_id = info->pci->device_id;
	amd.device.chip_rev = strap;
	amd.device.external_rev = r5_amd_external_rev(info->pci->device_id, strap);
	amd.device.pci_rev = info->pci->revision;
	uint32 cuPerSh = 0;
	uint32 rbPerSe = 0;
	r5_passport_apply(info, &amd, &cuPerSh, &rbPerSe);
	amd.device.cu_active_number = gpu_active_cus(info, cuPerSh, &bitmap);
	amd.device.cu_bitmap[0][0] = bitmap;
	{
		uint32 rbNum = 0;
		uint32 rbMask = 0;
		gpu_rb(info, rbPerSe, &rbNum, &rbMask);
		amd.device.num_rb_pipes = rbNum;
		amd.device.enabled_rb_pipes_mask = rbMask;
	}
	for (uint32 i = 0; i < R5_AMDGPU_FW_COUNT && i < 32; i++) {
		amd.firmware[i].ver = info->fw_version[i];
		amd.firmware[i].feature = info->fw_feature[i];
	}
	mutex_unlock(&gLock);
	/* Default VM fragment size 9. (1 << 9) * 4096. */
	amd.device.pte_fragment_size = 2097152;
	amd.device.virtual_address_offset = R5_GPU_VA_OFFSET;
	amd.device.virtual_address_max = R5_GPU_VA_MAX;
	amd.device.virtual_address_alignment = 4096;
	amd.device.gart_page_size = 4096;
	amd.device.high_va_offset = R5_GPU_HIGH_VA_OFFSET;
	amd.device.high_va_max = R5_GPU_HIGH_VA_MAX;
	if (amd.hw_ip[R5_AMDGPU_HW_IP_GFX].hw_ip_version_major == 0) {
		amd.hw_ip[R5_AMDGPU_HW_IP_GFX].hw_ip_version_major = 9;
		amd.hw_ip[R5_AMDGPU_HW_IP_GFX].hw_ip_version_minor = 3;
	}
	amd.hw_ip[R5_AMDGPU_HW_IP_GFX].ib_start_alignment = 32;
	amd.hw_ip[R5_AMDGPU_HW_IP_GFX].ib_size_alignment = 4;
	amd.hw_ip[R5_AMDGPU_HW_IP_GFX].available_rings = 1;
	amd.hw_ip[R5_AMDGPU_HW_IP_COMPUTE] = amd.hw_ip[R5_AMDGPU_HW_IP_GFX];
	amd.hw_ip[R5_AMDGPU_HW_IP_COMPUTE].available_rings = 0;
	if (user_memcpy((uint8*)buffer + sizeof(out), &amd, sizeof(amd)) != B_OK)
		return B_BAD_ADDRESS;
	return gpu_engine_info_out(buffer, length, sizeof(out) + sizeof(amd));
}






static uint64
gpu_pte_flags(uint32 flags)
{
	uint64 bits = (uint64)R5_GFX9_PTE_VALID | (uint64)R5_GFX9_PTE_READABLE;
	if ((flags & R5_GPU_VA_WRITE) != 0)
		bits |= (uint64)R5_GFX9_PTE_WRITEABLE;
	if ((flags & R5_GPU_VA_EXEC) != 0)
		bits |= (uint64)R5_GFX9_PTE_EXECUTABLE;
	return bits;
}


static void
gpu_mark(uint64 va)
{
	uint32 word = 0;
	uint32 got = 0;
	uint64 pte = 0;
	if (va != 0) {
		got = r5_gfx9_vmid1_copy(va, &word, 1);
		r5_gfx9_vmid1_pte(va, &pte);
	}
	/* The page number sits above the flag bits. */
	uint64 pa = pte & ~0xfffull;
	if (got == 1) {
		dprintf("radeon_hd: mark 0x%llx = %08lx pte %016llx pa %016llx\n",
			(unsigned long long)va, (unsigned long)word,
			(unsigned long long)pte, (unsigned long long)pa);
	} else {
		dprintf("radeon_hd: mark 0x%llx unmapped pte %016llx pa %016llx\n",
			(unsigned long long)va, (unsigned long long)pte,
			(unsigned long long)pa);
	}
}


static void gpu_dump_one(const char* why, const char* which, uint64 base,
	uint32 hint, uint32 cpOffset, int depth);


static void
gpu_pm4_walk(const char* why, const uint32* words, uint32 count, int depth)
{
	uint32 i = 0;
	while (i < count) {
		uint32 header = words[i];
		uint32 type = header >> 30;
		if (type == 2) {
			i++;
			continue;
		}
		if (type != 3 || i + 1 >= count) {
			i++;
			continue;
		}
		uint32 opcode = (header >> 8) & 0xffu;
		uint32 body = ((header >> 16) & 0x3fffu) + 1u;
		if (i + 1u + body > count)
			break;
		const char* name = NULL;
		uint32 reg = 0;
		uint32 values = 0;
		if (opcode == 0x68 || opcode == 0x69 || opcode == 0x76
			|| opcode == 0x79 || opcode == 0x7a) {
			uint32 base = 0x8000;
			if (opcode == 0x69)
				base = 0x28000;
			else if (opcode == 0x76)
				base = 0xb000;
			else if (opcode == 0x79 || opcode == 0x7a)
				base = 0x30000;
			reg = base + ((words[i + 1] & 0xffffu) << 2);
			values = body > 0 ? body - 1u : 0;
			if (opcode == 0x68)
				name = "SET_CONFIG_REG";
			else if (opcode == 0x69)
				name = "SET_CONTEXT_REG";
			else if (opcode == 0x76)
				name = "SET_SH_REG";
			else if (opcode == 0x79)
				name = "SET_UCONFIG_REG";
			else
				name = "SET_UCONFIG_REG_INDEX";
		} else if (opcode == 0x37 && body >= 1) {
			uint32 dst = (words[i + 1] >> 8) & 0xfu;
			if (dst == 5 && body >= 3) {
				gpu_mark((uint64)words[i + 2]
					| ((uint64)words[i + 3] << 32));
			} else if (dst == 0 && body >= 3) {
				name = "WRITE_DATA";
				reg = words[i + 2];
				values = 1;
			}
		} else if (opcode == 0x49 && body >= 4) {
			gpu_mark((uint64)words[i + 3] | ((uint64)words[i + 4] << 32));
		} else if (opcode == 0x40 && body >= 4) {
			uint32 dst = (words[i + 1] >> 8) & 0xfu;
			if (dst == 0 || dst == 4) {
				name = "COPY_DATA";
				reg = words[i + 4] << 2;
				values = 1;
			}
		} else if (opcode == 0x3c && body >= 2) {
			if ((words[i + 1] & (3u << 4)) == 0) {
				name = "WAIT_REG_MEM";
				reg = words[i + 2];
				values = 1;
			}
		} else if (opcode == 0x3f && body >= 3 && depth == 0) {
			uint64 child = (uint64)words[i + 1]
				| ((uint64)words[i + 2] << 32);
			uint32 childDw = words[i + 3] & 0xfffffu;
			if (gpu_dump_line())
				dprintf("radeon_hd: pm4 +%04lx INDIRECT_BUFFER va %016llx dw %lu\n",
					(unsigned long)i, (unsigned long long)child,
					(unsigned long)childDw);
			gpu_dump_one(why, "nested", child, childDw, 0, 1);
		}
		if (name != NULL && gpu_dump_line()) {
			if (opcode == 0x68 || opcode == 0x69 || opcode == 0x76
				|| opcode == 0x79 || opcode == 0x7a) {
				dprintf("radeon_hd: pm4 +%04lx %s reg 0x%lx idx %lu count %lu\n",
					(unsigned long)i, name, (unsigned long)reg,
					(unsigned long)(words[i + 1] >> 28),
					(unsigned long)values);
			} else {
				dprintf("radeon_hd: pm4 +%04lx %s reg 0x%lx count %lu\n",
					(unsigned long)i, name, (unsigned long)reg,
					(unsigned long)values);
			}
		}
		i += 1u + body;
	}
}


static void
gpu_dump_one(const char* why, const char* which, uint64 base, uint32 hint,
	uint32 cpOffset, int depth)
{
	uint32 words[1024];
	uint32 want = hint;
	memset(words, 0, sizeof(words));
	if (want == 0 || want > 1024)
		want = 1024;
	uint32 got = 0;
	if (base != 0)
		got = r5_gfx9_vmid1_copy(base, words, want);
	if (depth == 0 && !gpu_dump_begin())
		return;
	if (!gpu_dump_line())
		return;
	dprintf("radeon_hd: %s %s va %016llx dw %lu got %lu cp_off %lu\n",
		why == NULL ? "ib" : why, which == NULL ? "ib" : which,
		(unsigned long long)base, (unsigned long)want,
		(unsigned long)got, (unsigned long)cpOffset);
	for (uint32 i = 0; i < got; i += 8) {
		uint32 line[8];
		uint32 n = got - i;
		memset(line, 0, sizeof(line));
		if (n > 8)
			n = 8;
		memcpy(line, words + i, n * 4);
		if (!gpu_dump_line())
			break;
		dprintf("radeon_hd: ib +%04lx %08lx %08lx %08lx %08lx "
			"%08lx %08lx %08lx %08lx\n",
			(unsigned long)i,
			(unsigned long)line[0], (unsigned long)line[1],
			(unsigned long)line[2], (unsigned long)line[3],
			(unsigned long)line[4], (unsigned long)line[5],
			(unsigned long)line[6], (unsigned long)line[7]);
	}
	gpu_pm4_walk(why, words, got, depth);
}


static void
gpu_dump_regs(const char* why, const r5_gfx9_ib_now* ib, const char* which)
{
	if (ib == NULL || ib->base == 0)
		return;
	uint32 known = gpu_known_dw(ib->base);
	uint32 hint = known != 0 ? known : 1024;
	gpu_dump_one(why, which, ib->base, hint, ib->offset, 0);
}


/* ownVa is the caller's own indirect buffer. A self-test step passes
 * it, because sLastIbVa may meanwhile name another client's buffer
 * (AFTER-M8 item 4). 0 falls back to sLastIbVa. */
static void
gpu_ib_words(const char* why, uint64 ownVa)
{
	r5_gfx9_ib_now ib1;
	r5_gfx9_ib_now ib2;
	memset(&ib1, 0, sizeof(ib1));
	memset(&ib2, 0, sizeof(ib2));
	r5_gfx9_ib_regs(&ib1, &ib2);
	gpu_dump_regs(why, &ib1, "ib1");
	if (ib2.base != ib1.base)
		gpu_dump_regs(why, &ib2, "ib2");
	if (ib1.base == 0 && ib2.base == 0 && !gpu_dump_begin())
		return;
	if (gpu_dump_line())
	dprintf("radeon_hd: %s roq ib1 %08lx\n",
		why == NULL ? "ib" : why, (unsigned long)r5_gfx9_roq_ib1());
	if (ownVa != 0 && gpu_dump_line()) {
		dprintf("radeon_hd: %s own ib %016llx\n", why == NULL ? "ib" : why,
			(unsigned long long)ownVa);
	}
	if (sInfo != NULL) {
		uint64 pte = 0;
		uint64 va = ib1.base != 0 ? ib1.base
			: (ownVa != 0 ? ownVa : sLastIbVa);
		if (va != 0)
			r5_gfx9_vmid1_pte(va, &pte);
		r5_gfx9_cp_dump(why == NULL ? "ib" : why, pte);
	}
}


static void
gpu_dump_priv()
{
	r5_gfx9_ib_now ib1;
	r5_gfx9_ib_now ib2;
	if (!r5_gfx9_take_priv(&ib1, &ib2))
		return;
	gpu_dump_regs("ih", &ib1, "ib1");
	if (ib2.base != ib1.base)
		gpu_dump_regs("ih", &ib2, "ib2");
	dprintf("radeon_hd: ih roq ib1 %08lx\n",
		(unsigned long)r5_gfx9_roq_ib1());
	r5_gfx9_pipe_log("ih");
}


static void
gpu_stage_words(const char* name, uint64 ibVa, uint8* cpu, uint64 phys)
{
	uint32 words[8];
	memset(words, 0, sizeof(words));
	if (cpu != NULL)
		memcpy(words, cpu, sizeof(words));
	dprintf("radeon_hd: %s ib %016llx phys %016llx "
		"%08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n",
		name,
		(unsigned long long)ibVa,
		(unsigned long long)phys,
		(unsigned long)words[0], (unsigned long)words[1],
		(unsigned long)words[2], (unsigned long)words[3],
		(unsigned long)words[4], (unsigned long)words[5],
		(unsigned long)words[6], (unsigned long)words[7]);
}


static void
gpu_stage_dump(const char* name, uint64 ibVa, uint8* cpu, uint64 phys)
{
	uint64 pte = 0;
	if (ibVa != 0)
		r5_gfx9_vmid1_pte(ibVa, &pte);
	r5_gfx9_cp_dump(name, pte);
	gpu_stage_words(name, ibVa, cpu, phys);
}


/* Just below the advertised limits, so a program that grows upward from
 * va_offset or high_va_offset does not land on a stage page. */
static const uint64 kStageLowVram = R5_GPU_VA_MAX - 0x3000ull;
static const uint64 kStageLowGtt = R5_GPU_VA_MAX - 0x2000ull;
static const uint64 kStageHighGtt = R5_GPU_HIGH_VA_MAX - 0x3000ull;
static const uint64 kStageHighVram = R5_GPU_HIGH_VA_MAX - 0x2000ull;
static_assert(kStageLowVram < kStageLowGtt, "stage pages");
static_assert(kStageHighGtt < kStageHighVram, "stage pages");

/* One page per step, above the pages stage P already released. */
static uint64 sStageFresh = 0;


static uint64
gpu_stage_fresh()
{
	if (sStageFresh == 0 || sStageFresh >= R5_GPU_VA_MAX - 0x10000ull)
		sStageFresh = R5_GPU_VA_MAX - 0x50000ull;
	uint64 va = sStageFresh;
	sStageFresh += 0x1000ull;
	return va;
}


struct gpu_stage_page {
	uint64		va;
	uint64		phys;
	uint64		vramOffset;
	uint8*		cpu;
	area_id		area;
	bool		vram;
	bool		gtt;
};


static void
gpu_stage_unbind(gpu_stage_page* page)
{
	if (page == NULL || page->va == 0)
		return;
	r5_gfx9_vmid1_map(page->va, 0);
	r5_gfx9_vmid1_flush();
	page->va = 0;
}


static bool
gpu_stage_bind(gpu_stage_page* page, uint64 va)
{
	uint64 flags = gpu_pte_flags(R5_GPU_VA_READ | R5_GPU_VA_WRITE
		| R5_GPU_VA_EXEC);
	uint64 pte = r5_gfx9_user_pte(page->phys, flags, page->gtt ? 1 : 0, 0,
		&kR5Gfx93Mtype);
	page->va = va;
	if (!r5_gfx9_vmid1_map(va, pte) || !r5_gfx9_vmid1_flush()) {
		page->va = 0;
		return false;
	}
	return true;
}


static void
gpu_stage_release(gpu_stage_page* page)
{
	if (page == NULL || page->va == 0)
		return;
	r5_gfx9_vmid1_map(page->va, 0);
	r5_gfx9_vmid1_flush();
	if (page->vram)
		r5_gfx9_free_user_vram(page->vramOffset);
	if (page->gtt && page->area >= 0)
		delete_area(page->area);
	memset(page, 0, sizeof(*page));
	page->area = -1;
}


static bool
gpu_stage_map(radeon_info* info, gpu_stage_page* page, uint64 va, bool gtt,
	bool wc = false)
{
	memset(page, 0, sizeof(*page));
	page->area = -1;
	page->va = va;
	uint64 phys = 0;
	uint64 flags = gpu_pte_flags(R5_GPU_VA_READ | R5_GPU_VA_WRITE | R5_GPU_VA_EXEC);
	if (!gtt) {
		if (r5_gfx9_alloc_user_vram(4096, &page->vramOffset) != B_OK)
			return false;
		page->cpu = r5_gfx9_vram_cpu(page->vramOffset);
		if (page->cpu == NULL) {
			r5_gfx9_free_user_vram(page->vramOffset);
			return false;
		}
		page->vram = true;
		uint32 fb = gpu_mmio(info, kGcSegment, 0x096b);
		phys = r5_gpu_carveout_base(fb) + page->vramOffset;
	} else {
		void* system = NULL;
		page->area = create_area("r5 gfx9 stage", &system,
			B_ANY_KERNEL_ADDRESS, 4096, B_FULL_LOCK,
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if (page->area < 0 || system == NULL)
			return false;
		/* wc is accepted and ignored. A stage GTT page stays cached. */
		(void)wc;
		page->cpu = (uint8*)system;
		page->gtt = true;
		physical_entry entry;
		memset(&entry, 0, sizeof(entry));
		uint32 count = 1;
		status_t mapped = get_memory_map_etc(B_CURRENT_TEAM, system, 4096,
			&entry, &count);
		if (mapped != B_OK || count == 0 || entry.size < 4096) {
			delete_area(page->area);
			page->area = -1;
			return false;
		}
		phys = entry.address;
	}
	page->phys = phys;
	uint64 pte = r5_gfx9_user_pte(phys, flags, gtt ? 1 : 0, 0,
		&kR5Gfx93Mtype);
	if (!r5_gfx9_vmid1_map(va, pte) || !r5_gfx9_vmid1_flush()) {
		gpu_stage_release(page);
		return false;
	}
	return true;
}


struct gpu_stage_pace {
	bool		hang;
	int32		ms;
	uint64		seen;
	uint32		word;
	uint32		cp;
};


/* The stage submit is a job with no sync object, so the retire thread's
 * five-second watchdog is what marks the device lost. */
static int
gpu_stage_slot(uint64 sequence)
{
	for (uint32 i = 0; i < kMaxJob; i++) {
		if (sJobs[i].live)
			continue;
		memset(&sJobs[i], 0, sizeof(sJobs[i]));
		sJobs[i].live = true;
		sJobs[i].written = true;
		sJobs[i].sequence = sequence;
		sJobs[i].submitted = system_time();
		return (int)i;
	}
	return -1;
}


static uint32
gpu_stage_word(uint8* destCpu, bool flush)
{
	if (destCpu == NULL)
		return 0;
	if (flush) {
		uintptr_t line = ((uintptr_t)destCpu + 64) & ~(uintptr_t)63;
		asm volatile("clflush (%0)" :: "r"((void*)line) : "memory");
		asm volatile("mfence" ::: "memory");
	}
	return *(volatile uint32*)(destCpu + 64);
}


/* Architectural PAT index: PAT is bit 7, PCD bit 4, PWT bit 3.
 * Write-back is 0. Haiku's write-combining PTE sets only the PAT bit
 * when PAT is on, which is index 4. */
static uint32
gpu_stage_pat(void* cpu)
{
	if (cpu == NULL)
		return 0xffffffffu;
	uint64 va = (uint64)(uintptr_t)cpu;
	uint64 table = 0;
	asm volatile("mov %%cr3, %0" : "=r"(table));
	table &= ~0xfffull;
	static const int shifts[4] = { 39, 30, 21, 12 };
	for (int level = 0; level < 4; level++) {
		void* mapped = NULL;
		area_id id = map_physical_memory("r5 pat", (phys_addr_t)table,
			4096, B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA, &mapped);
		if (id < B_OK || mapped == NULL)
			return 0xffffffffu;
		uint32 slot = (uint32)((va >> shifts[level]) & 0x1ffu);
		uint64 entry = ((volatile uint64*)mapped)[slot];
		delete_area(id);
		if ((entry & 1ull) == 0)
			return 0xffffffffu;
		bool leaf = level == 3 || (entry & (1ull << 7)) != 0;
		if (leaf) {
			uint32 pat = (uint32)((entry >> 7) & 1ull);
			uint32 pcd = (uint32)((entry >> 4) & 1ull);
			uint32 pwt = (uint32)((entry >> 3) & 1ull);
			return (pat << 2) | (pcd << 1) | pwt;
		}
		table = entry & 0x000ffffffffff000ull;
	}
	return 0xffffffffu;
}


/* Caller holds the lock and drops it while polling. A miss is a landed
 * fence, or an idle CP, with the word absent: the series continues.
 * A hang is a busy CP at 5s, or the device already lost. */
static gpu_stage_pace
gpu_stage_pace_wait(radeon_info* info, int slot, uint64 sequence,
	bool expectWord, uint8* destCpu, bool flush, bool requireFence)
{
	bigtime_t start = slot >= 0 ? sJobs[slot].submitted : system_time();
	gpu_stage_pace pace;
	memset(&pace, 0, sizeof(pace));
	gpu_unlock();
	while (true) {
		pace.seen = r5_gfx9_user_seen();
		/* At or past: another client's later job may already have
		 * landed (AFTER-M8 item 4). */
		bool fence = r5_fence_reached(pace.seen, sequence) != 0;
		pace.word = expectWord ? gpu_stage_word(destCpu, flush) : 0xDEADBEEF;
		pace.cp = gpu_mmio(info, kGcSegment, 0x01a0);
		bigtime_t elapsed = system_time() - start;
		bool got = pace.word == 0xDEADBEEF;
		if (fence && got) {
			pace.hang = false;
			break;
		}
		if (!requireFence && fence && !got && pace.cp == 0) {
			pace.hang = false;
			break;
		}
		if (sLost || elapsed >= 5000000) {
			if (requireFence)
				pace.hang = sLost || !fence || !got;
			else
				pace.hang = sLost || pace.cp != 0;
			break;
		}
		snooze(1000);
	}
	pace.ms = (int32)((system_time() - start) / 1000);
	gpu_lock();
	if (!pace.hang) {
		/* M11 stick 50, boot 4: while this wait ran unlocked, the EOP
		 * retire may have freed this slot and a client's job (app_server's
		 * compose) taken it. Clearing it then dropped that job: its sync
		 * points were never signaled and the compositor waited for good.
		 * Only this job itself is cleared; another ring's job can have
		 * the same sequence. */
		if (slot >= 0 && slot < (int)kMaxJob
			&& r5_sched_kernel_job(sJobs[slot], sequence))
			sJobs[slot].live = false;
	} else if (slot >= 0) {
		bigtime_t deadline = system_time() + 2000000;
		while (!sLost && system_time() < deadline) {
			gpu_unlock();
			snooze(1000);
			gpu_lock();
		}
	}
	return pace;
}


static const char*
gpu_stage_how(const gpu_stage_pace& pace, bool expectWord)
{
	if (pace.hang)
		return "hang";
	if (expectWord && pace.word != 0xDEADBEEF)
		return "miss";
	return "ok";
}


/* One VMID 1 IB. The WRITE_DATA destination is destVa. A miss keeps
 * the series going. A hang stops it. linuxWords is the five-dword
 * wb test; the other steps keep the eight-dword packet. */
static bool
gpu_stage_step(radeon_info* info, const char* name, gpu_stage_page* ibPage,
	uint8* destCpu, uint64 destVa, uint64 destPhys, bool expectWord,
	bool ibFlush, bool readFlush, uint32 fill, uint32 dwords, bool linuxWords)
{
	if (ibPage == NULL || ibPage->cpu == NULL)
		return true;
	if (expectWord && destCpu != NULL) {
		*(volatile uint32*)(destCpu + 64) = fill;
		asm volatile("sfence" ::: "memory");
	}
	bool stored = false;
	if (linuxWords)
		stored = r5_gfx9_stage_wb(ibPage->cpu, destVa);
	else if (ibFlush)
		stored = r5_gfx9_stage_ib(ibPage->cpu, destVa);
	else
		stored = r5_gfx9_stage_ib_store(ibPage->cpu, destVa);
	if (!ibFlush)
		asm volatile("sfence" ::: "memory");
	if (!stored) {
		dprintf("radeon_hd: %s ib\n", name);
		return true;
	}
	r5_gfx9_user_ib ib;
	memset(&ib, 0, sizeof(ib));
	ib.va = ibPage->va;
	ib.dwords = dwords;
	ib.vmid = 1;
	sLastIbVa = ibPage->va;
	gpu_stage_words(name, ibPage->va, ibPage->cpu, ibPage->phys);
	uint64 sequence = 0;
	r5_gfx9_set_debug(gpu_submit_log_enabled() ? 1 : 0);
	r5_gfx9_set_job_pasid(0, 0);
	if (!r5_gfx9_user_submit(&ib, 1, 0, &sKernelPreamble, &sequence)) {
		dprintf("radeon_hd: %s submit\n", name);
		gpu_stage_dump(name, ibPage->va, ibPage->cpu, ibPage->phys);
		return !sLost;
	}
	int slot = gpu_stage_slot(sequence);
	gpu_stage_pace pace = gpu_stage_pace_wait(info, slot, sequence, expectWord,
		expectWord ? destCpu : NULL, readFlush, false);
	uint32 pat = destCpu != NULL ? gpu_stage_pat(destCpu + 64) : 0;
	dprintf("radeon_hd: %s %s %ld ms seq %llu seen %llu word %08lx "
		"cp %08lx phys %016llx pat %lu\n",
		name, gpu_stage_how(pace, expectWord), (long)pace.ms,
		(unsigned long long)sequence, (unsigned long long)pace.seen,
		(unsigned long)pace.word, (unsigned long)pace.cp,
		(unsigned long long)destPhys, (unsigned long)pat);
	if (pace.hang) {
		gpu_stage_dump(name, ibPage->va, ibPage->cpu, ibPage->phys);
		gpu_ib_words(name, ibPage->va);
	}
	return !pace.hang;
}


static uint64
gpu_stage_rdmsr(uint32 index)
{
	uint32 lo = 0;
	uint32 hi = 0;
	asm volatile("rdmsr" : "=a"(lo), "=d"(hi) : "c"(index));
	return ((uint64)hi << 32) | lo;
}


static void
gpu_stage_mtrr(const char* when)
{
	uint64 cap = gpu_stage_rdmsr(0xfeu);
	uint32 count = (uint32)(cap & 0xffu);
	if (count > 16)
		count = 16;
	dprintf("radeon_hd: mtrr %s cap %016llx count %lu\n",
		when, (unsigned long long)cap, (unsigned long)count);
	for (uint32 i = 0; i < count; i++) {
		uint64 base = gpu_stage_rdmsr(0x200u + i * 2u);
		uint64 mask = gpu_stage_rdmsr(0x201u + i * 2u);
		dprintf("radeon_hd: mtrr %s %lu base %016llx mask %016llx\n",
			when, (unsigned long)i, (unsigned long long)base,
			(unsigned long long)mask);
	}
}


/* Eight words through the page's own pointer, then through a second
 * mapping of the same physical page. A mismatch stops the series. */
static bool
gpu_stage_visible(const char* name, gpu_stage_page* page)
{
	uint32 store[8];
	uint32 same[8];
	uint32 other[8];
	if (page == NULL || page->cpu == NULL)
		return false;
	for (uint32 i = 0; i < 8; i++)
		store[i] = 0x51550000u + i;
	memcpy(page->cpu, store, sizeof(store));
	asm volatile("sfence" ::: "memory");
	memcpy(same, page->cpu, sizeof(same));
	memset(other, 0, sizeof(other));
	void* alias = NULL;
	area_id id = map_physical_memory("r5 stage alias",
		(phys_addr_t)page->phys, 4096, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA, &alias);
	bool mapped = id >= B_OK && alias != NULL;
	if (mapped)
		memcpy(other, alias, sizeof(other));
	if (id >= B_OK)
		delete_area(id);
	dprintf("radeon_hd: %s cpu phys %016llx "
		"same %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx "
		"other %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx\n",
		name, (unsigned long long)page->phys,
		(unsigned long)same[0], (unsigned long)same[1],
		(unsigned long)same[2], (unsigned long)same[3],
		(unsigned long)same[4], (unsigned long)same[5],
		(unsigned long)same[6], (unsigned long)same[7],
		(unsigned long)other[0], (unsigned long)other[1],
		(unsigned long)other[2], (unsigned long)other[3],
		(unsigned long)other[4], (unsigned long)other[5],
		(unsigned long)other[6], (unsigned long)other[7]);
	bool equal = mapped;
	for (uint32 i = 0; i < 8; i++) {
		if (same[i] != store[i] || other[i] != store[i])
			equal = false;
	}
	if (!equal) {
		dprintf("radeon_hd: %s pat %lu\n", name,
			(unsigned long)gpu_stage_pat(page->cpu));
		gpu_stage_mtrr("mismatch");
	}
	return equal;
}


/* One indirect buffer and one WRITE_DATA page. ibFlush makes the
 * packet visible. readFlush is only the CPU read of the word. */
static bool
gpu_stage_pair(radeon_info* info, const char* name, uint64 ibVa, bool ibGtt,
	bool ibWc, uint64 destVa, bool destGtt, bool destWc, bool ibFlush,
	bool readFlush, uint32 fill, uint32 dwords, bool linuxWords)
{
	gpu_stage_page ib;
	gpu_stage_page dest;
	if (!gpu_stage_map(info, &ib, ibVa, ibGtt, ibWc)) {
		dprintf("radeon_hd: %s map\n", name);
		return true;
	}
	if (!gpu_stage_map(info, &dest, destVa, destGtt, destWc)) {
		dprintf("radeon_hd: %s map\n", name);
		gpu_stage_release(&ib);
		return true;
	}
	if (!gpu_stage_visible(name, &ib) || !gpu_stage_visible(name, &dest)) {
		gpu_stage_release(&dest);
		gpu_stage_release(&ib);
		return false;
	}
	r5_gfx9_vmid1_levels(name, ib.va);
	r5_gfx9_vmid1_levels(name, dest.va);
	bool go = gpu_stage_step(info, name, &ib, dest.cpu, dest.va + 64,
		dest.phys, true, ibFlush, readFlush, fill, dwords, linuxWords);
	gpu_stage_release(&dest);
	gpu_stage_release(&ib);
	return go;
}


/* DMA_DATA from a page in the high range into a fresh low VRAM page.
 * The indirect buffer stays at a fresh low VA. A miss continues. A
 * busy CP at 5s stops the series. */
static bool
gpu_stage_dma(radeon_info* info, const char* name, uint64 srcVa, bool srcGtt)
{
	gpu_stage_page ib;
	gpu_stage_page src;
	gpu_stage_page dest;
	if (!gpu_stage_map(info, &ib, gpu_stage_fresh(), false, false)) {
		dprintf("radeon_hd: %s map\n", name);
		return true;
	}
	if (!gpu_stage_map(info, &src, srcVa, srcGtt, false)) {
		dprintf("radeon_hd: %s map\n", name);
		gpu_stage_release(&ib);
		return true;
	}
	if (!gpu_stage_map(info, &dest, gpu_stage_fresh(), false, false)) {
		dprintf("radeon_hd: %s map\n", name);
		gpu_stage_release(&src);
		gpu_stage_release(&ib);
		return true;
	}
	*(volatile uint32*)(src.cpu + 64) = 0xDEADBEEF;
	asm volatile("sfence" ::: "memory");
	r5_gfx9_stage_bytes(src.cpu, 128);
	uint32* words = (uint32*)ib.cpu;
	/* DMA_DATA control 0x80000000: CP_SYNC, source select 0,
	 * destination select 0, engine 0. Stick 43 boot 1 used
	 * 0x60200000 (destination select 2). b5 logged miss and word
	 * 00000000, and the screen compare still read the white boot
	 * pixel. Select 0 is the select the K2 fill uses. */
	words[0] = 0xc0055000u;
	words[1] = 0x80000000u;
	words[2] = (uint32)src.va;
	words[3] = (uint32)(src.va >> 32);
	words[4] = (uint32)dest.va;
	words[5] = (uint32)(dest.va >> 32);
	words[6] = 0x80000080u;
	r5_gfx9_stage_bytes(ib.cpu, 28);
	r5_gfx9_vmid1_levels(name, src.va);
	r5_gfx9_vmid1_levels(name, dest.va);
	r5_gfx9_user_ib submit;
	memset(&submit, 0, sizeof(submit));
	submit.va = ib.va;
	submit.dwords = 7;
	submit.vmid = 1;
	sLastIbVa = ib.va;
	gpu_stage_words(name, ib.va, ib.cpu, ib.phys);
	uint64 sequence = 0;
	r5_gfx9_set_debug(gpu_submit_log_enabled() ? 1 : 0);
	r5_gfx9_set_job_pasid(0, 0);
	if (!r5_gfx9_user_submit(&submit, 1, 0, &sKernelPreamble, &sequence)) {
		dprintf("radeon_hd: %s submit\n", name);
		gpu_stage_dump(name, ib.va, ib.cpu, ib.phys);
		gpu_stage_release(&dest);
		gpu_stage_release(&src);
		gpu_stage_release(&ib);
		return !sLost;
	}
	int slot = gpu_stage_slot(sequence);
	gpu_stage_pace pace = gpu_stage_pace_wait(info, slot, sequence, true,
		dest.cpu, true, false);
	uint32 pat = gpu_stage_pat(dest.cpu + 64);
	dprintf("radeon_hd: %s %s %ld ms seq %llu seen %llu word %08lx "
		"cp %08lx phys %016llx pat %lu\n",
		name, gpu_stage_how(pace, true), (long)pace.ms,
		(unsigned long long)sequence, (unsigned long long)pace.seen,
		(unsigned long)pace.word, (unsigned long)pace.cp,
		(unsigned long long)dest.phys, (unsigned long)pat);
	if (pace.hang) {
		gpu_stage_dump(name, ib.va, ib.cpu, ib.phys);
		gpu_ib_words(name, ib.va);
	}
	gpu_stage_release(&dest);
	gpu_stage_release(&src);
	gpu_stage_release(&ib);
	return !pace.hang;
}


static const uint64 kStagePIb = R5_GPU_VA_MAX - 0x8000ull;
static const uint64 kStagePPage = R5_GPU_VA_MAX - 0x7000ull;
static const uint64 kStagePIb2 = R5_GPU_VA_MAX - 0x6000ull;


/* One VMID 1 indirect buffer, one fence. step 0 is the marker
 * self-test and is not a numbered stage P line. ROOM prints the
 * pointers and does not write the packet. */
static uint32
gpu_stage_submit(radeon_info* info, uint32 step, const char* name,
	uint64 va, uint32 n, uint64 extraVa, uint32 extraN)
{
	r5_gfx9_user_ib submit;
	memset(&submit, 0, sizeof(submit));
	submit.va = va;
	submit.dwords = n;
	submit.vmid = 1;
	sLastIbVa = va;
	sLastIbN = extraN != 0 ? 2 : 1;
	sLastIbList[0] = va;
	sLastIbDw[0] = n;
	if (extraN != 0) {
		sLastIbList[1] = extraVa;
		sLastIbDw[1] = extraN;
	}
	uint64 sequence = 0;
	int32 before = r5_gfx9_priv_count();
	uint32 need = r5_gfx9_user_commit_dwords(extraN != 0 ? 2 : 1);
	if (need == 0 || !r5_gfx9_user_room(need)) {
		uint64 wptr = 0;
		uint64 rptr = 0;
		r5_gfx9_ring_ptrs(&wptr, &rptr);
		if (step == 0) {
			dprintf("radeon_hd: mark selftest room wptr %llx rptr %llx\n",
				(unsigned long long)wptr, (unsigned long long)rptr);
		} else {
			dprintf("radeon_hd: p%lu %s room wptr %llx rptr %llx\n",
				(unsigned long)step, name,
				(unsigned long long)wptr, (unsigned long long)rptr);
		}
		if (!sLost)
			gpu_lost(info, "p");
		return R5_GPU_P_ROOM;
	}
	r5_gfx9_set_debug(gpu_submit_log_enabled() ? 1 : 0);
	r5_gfx9_set_job_pasid(0, 0);
	if (!r5_gfx9_user_submit(&submit, 1, 0, &sKernelPreamble, &sequence)) {
		if (step == 0)
			dprintf("radeon_hd: mark selftest submit\n");
		else {
			dprintf("radeon_hd: p%lu %s submit\n",
				(unsigned long)step, name);
		}
		gpu_lost(info, "p");
		return R5_GPU_P_TIMEOUT;
	}
	int slot = gpu_stage_slot(sequence);
	gpu_stage_pace pace = gpu_stage_pace_wait(info, slot, sequence, false,
		NULL, false, true);
	int32 after = r5_gfx9_priv_count();
	uint32 status = R5_GPU_P_OK;
	const char* how = gpu_stage_how(pace, false);
	if (after != before) {
		status = R5_GPU_P_PRIV;
		how = "priv";
		if (!sLost)
			gpu_lost(info, "p");
	} else if (pace.hang) {
		status = R5_GPU_P_TIMEOUT;
		how = "timeout";
		if (!sLost)
			gpu_ib_words(step == 0 ? "mark" : name, va);
	}
	if (step == 0) {
		dprintf("radeon_hd: mark selftest %s %ld ms\n", how,
			(long)pace.ms);
	} else {
		dprintf("radeon_hd: p%lu %s %s %ld ms\n",
			(unsigned long)step, name, how, (long)pace.ms);
	}
	return status;
}


static const char*
gpu_stage_status_word(uint32 status)
{
	if (status == R5_GPU_P_TIMEOUT)
		return "timeout";
	if (status == R5_GPU_P_PRIV)
		return "priv";
	if (status == R5_GPU_P_ROOM)
		return "room";
	return "failed";
}


/* Kernel mappings only. The IB and the test page are VRAM windows,
 * never a user pointer. One packet type per step. A privilege fault
 * marks the device lost. A fence that is still out at 5s is lost
 * through the watchdog. U4 and U2 run later, from stage U. */
static status_t
gpu_stage_p(radeon_info* info, r5_gpu_stage_p* out)
{
	memset(out, 0, sizeof(*out));
	out->size = (uint32)sizeof(*out);
	out->version = 1;
	out->count = R5_P_COUNT;
	for (uint32 i = 0; i < R5_P_COUNT && i < R5_GPU_P_STEPS; i++) {
		const char* name = r5_stage_p_name(i);
		out->status[i] = R5_GPU_P_SKIP;
		for (uint32 c = 0; c < 23 && name[c] != '\0'; c++)
			out->name[i][c] = name[c];
	}
	if (sLost) {
		dprintf("radeon_hd: skipped, gpu lost\n");
		return ECANCELED;
	}
	if (!gpu_render_enabled() || !gpu_selftest_enabled())
		return B_NOT_ALLOWED;
	if (!r5_gfx9_vmid1_setup()) {
		dprintf("radeon_hd: p skip vmid\n");
		return B_NO_INIT;
	}
	gpu_stage_page ib;
	gpu_stage_page ib2;
	gpu_stage_page page;
	memset(&ib, 0, sizeof(ib));
	memset(&ib2, 0, sizeof(ib2));
	memset(&page, 0, sizeof(page));
	if (!gpu_stage_map(info, &ib, kStagePIb, false)
		|| !gpu_stage_map(info, &ib2, kStagePIb2, false)
		|| !gpu_stage_map(info, &page, kStagePPage, false)) {
		dprintf("radeon_hd: p map\n");
		gpu_stage_release(&ib);
		gpu_stage_release(&ib2);
		gpu_stage_release(&page);
		return B_NO_MEMORY;
	}
	memset(page.cpu, 0, 4096);
	*(volatile uint32*)(page.cpu + R5_P_SHADER_OFF) = R5_P_SHADER;
	r5_gfx9_stage_bytes(page.cpu, 4096);
	bool stop = false;
	const char* stopName = "mark";
	const char* stopHow = "build";
	uint32 probe[8];
	memset(probe, 0, sizeof(probe));
	uint32 probeN = r5_stage_p_build(R5_P_WRITE_DATA, page.va, probe, 8, 0);
	if (probeN == 6)
		probe[4] = R5_P_MARK_VALUE;
	if (probeN != 6) {
		dprintf("radeon_hd: mark selftest bad\n");
		stop = true;
	} else {
		memcpy(ib.cpu, probe, probeN * 4);
		r5_gfx9_stage_bytes(ib.cpu, probeN * 4);
		uint32 probeStatus = gpu_stage_submit(info, 0, "mark", ib.va,
			probeN, 0, 0);
		if (probeStatus != R5_GPU_P_OK) {
			dprintf("radeon_hd: mark selftest bad\n");
			stop = true;
			stopHow = gpu_stage_status_word(probeStatus);
		} else {
			uint32 back = 0;
			uint32 got = r5_gfx9_vmid1_copy(page.va, &back, 1);
			dprintf("radeon_hd: mark selftest %s\n",
				got == 1 && back == R5_P_MARK_VALUE ? "ok" : "bad");
			gpu_mark(page.va);
		}
	}
	for (uint32 i = 0; i < R5_P_COUNT && i < R5_GPU_P_STEPS; i++) {
		if (stop)
			break;
		uint32 words[256];
		memset(words, 0, sizeof(words));
		uint64 extraVa = 0;
		uint32 extraN = 0;
		if (i == R5_P_IB2) {
			uint32 body[8];
			memset(body, 0, sizeof(body));
			extraN = r5_stage_p_ib2_body(page.va, body, 8);
			if (extraN != 0) {
				memcpy(ib2.cpu, body, extraN * 4);
				r5_gfx9_stage_bytes(ib2.cpu, extraN * 4);
				extraVa = ib2.va;
			}
		} else if (i == R5_P_IB24) {
			uint32 preambleN = 0;
			const uint32* preamble = r5_stage_p_preamble(&preambleN);
			memcpy(ib2.cpu, preamble, preambleN * 4);
			r5_gfx9_stage_bytes(ib2.cpu, preambleN * 4);
			extraVa = ib2.va;
			extraN = preambleN;
		}
		uint32 n = r5_stage_p_build(i, page.va, words, 256, ib2.va);
		if (n == 0 || (i == R5_P_IB2 && extraN == 0)) {
			out->status[i] = R5_GPU_P_TIMEOUT;
			out->first_fail = i + 1;
			stop = true;
			stopName = r5_stage_p_name(i);
			stopHow = "build";
			continue;
		}
		memcpy(ib.cpu, words, n * 4);
		r5_gfx9_stage_bytes(ib.cpu, n * 4);
		uint32 status = gpu_stage_submit(info, i + 1, r5_stage_p_name(i),
			ib.va, n, extraVa, extraN);
		out->status[i] = status;
		if (status != R5_GPU_P_OK) {
			out->first_fail = i + 1;
			stop = true;
			stopName = r5_stage_p_name(i);
			stopHow = gpu_stage_status_word(status);
		}
	}
	gpu_stage_release(&page);
	gpu_stage_release(&ib2);
	gpu_stage_release(&ib);
	if (stop && sLost)
		dprintf("radeon_hd: skipped, gpu lost\n");
	else if (stop)
		dprintf("radeon_hd: p skipped: %s %s\n", stopName, stopHow);
	return stop ? ECANCELED : B_OK;
}


/* Stick 25 does not call this. The CPU self-check stays for a later stick. */
__attribute__((unused))
static bool
gpu_stage_self(radeon_info* info, const char* name, bool gtt)
{
	gpu_stage_page page;
	if (!gpu_stage_map(info, &page, gpu_stage_fresh(), gtt, false)) {
		dprintf("radeon_hd: %s map\n", name);
		return false;
	}
	bool ok = gpu_stage_visible(name, &page);
	gpu_stage_release(&page);
	return ok;
}


/* CPU only. Eight words go out through the PCI BAR. The same offset
 * is read back through the carveout at once, then again after sfence.
 * No clflush: that would hide a write the HDP is still holding. */
static void
gpu_stage_hdp(radeon_info* info)
{
	(void)info;
	uint64 offset = 0;
	uint8* bar = NULL;
	if (r5_gfx9_alloc_vram(4096, 4096, &offset, &bar) != B_OK || bar == NULL) {
		dprintf("radeon_hd: hdp alloc fail\n");
		return;
	}
	uint8* alias = r5_gfx9_vram_cpu(offset);
	if (alias == NULL || alias == bar || r5_gfx9_vram_bar(offset) != bar) {
		dprintf("radeon_hd: hdp alias fail off %016llx\n",
			(unsigned long long)offset);
		return;
	}
	volatile uint32* src = (volatile uint32*)(bar + 64);
	volatile uint32* dst = (volatile uint32*)(alias + 64);
	for (uint32 i = 0; i < 8; i++)
		src[i] = 0xA1000000u + i;
	uint32 now[8];
	uint32 later[8];
	for (uint32 i = 0; i < 8; i++)
		now[i] = dst[i];
	asm volatile("sfence" ::: "memory");
	for (uint32 i = 0; i < 8; i++)
		later[i] = dst[i];
	dprintf("radeon_hd: hdp off %016llx now %08x %08x %08x %08x "
		"%08x %08x %08x %08x\n",
		(unsigned long long)offset,
		now[0], now[1], now[2], now[3], now[4], now[5], now[6], now[7]);
	dprintf("radeon_hd: hdp sfence %08x %08x %08x %08x %08x %08x %08x %08x\n",
		later[0], later[1], later[2], later[3],
		later[4], later[5], later[6], later[7]);
}


static uint32
gpu_stage_r1_word(gpu_stage_page* page)
{
	uint32 word = 0;
	if (page != NULL && page->cpu != NULL)
		memcpy(&word, page->cpu, sizeof(word));
	return word;
}


static uint32
gpu_stage_r1_job(radeon_info* info, const char* name, gpu_stage_page* ib,
	const uint32* words, uint32 n)
{
	memcpy(ib->cpu, words, n * 4);
	r5_gfx9_stage_bytes(ib->cpu, n * 4);
	return gpu_stage_submit(info, 1, name, ib->va, n, 0, 0);
}


static void
gpu_stage_r1_line(const char* what, uint64 x, uint64 y)
{
	dprintf("radeon_hd: t %lld %s x %016llx y %016llx "
		"inv %d hub %d vmids %d fence %d cond %d gds %d pasid %d ce %d\n",
		(long long)system_time(), what == NULL ? "" : what,
		(unsigned long long)x, (unsigned long long)y,
		r5_gfx9_inv_range_on(), r5_gfx9_hub_linux_on(),
		r5_gfx9_vmids_on(), r5_gfx9_flush_fence_on(),
		r5_gfx9_cond_exec_on(), r5_gfx9_gds_switch_on(),
		r5_gfx9_pasid_map_on(), r5_gfx9_ce_meta_on());
}


/* R1a WRITE_DATA and R1b RELEASE_MEM, or R1c the IB fetch.
 * Page A stays allocated until this returns, so a stale write still
 * has a page to land on. R1c is a separate call: a miss there can hang. */
static void
gpu_stage_r1(radeon_info* info, uint32 which, uint64 x, uint64 y,
	uint32_t* oldWord, uint32_t* newWord)
{
	gpu_stage_page a;
	gpu_stage_page b;
	gpu_stage_page cmd;
	gpu_stage_page dest;
	uint32 words[8];
	uint32 n;
	char what[80];
	memset(&a, 0, sizeof(a));
	memset(&b, 0, sizeof(b));
	memset(&cmd, 0, sizeof(cmd));
	memset(&dest, 0, sizeof(dest));
	if (oldWord != NULL)
		*oldWord = 0;
	if (newWord != NULL)
		*newWord = 0;
	if (!gpu_stage_map(info, &a, x, true)
		|| !gpu_stage_map(info, &cmd, gpu_stage_fresh(), false)
		|| !gpu_stage_map(info, &b, gpu_stage_fresh(), false)
		|| !gpu_stage_map(info, &dest, y, false)) {
		gpu_stage_r1_line("r1 map", x, y);
		gpu_stage_release(&dest);
		gpu_stage_release(&b);
		gpu_stage_release(&cmd);
		gpu_stage_release(&a);
		return;
	}
	gpu_stage_unbind(&b);
	memset(a.cpu, 0, 4096);
	memset(b.cpu, 0, 4096);
	memset(dest.cpu, 0, 4096);
	if (which != R5_GPU_R1_AB)
		goto r1c;
	n = r5_r1_write(words, 8, x, 0x11111111u);
	gpu_stage_r1_line("r1a gtt", x, y);
	if (n == 0 || gpu_stage_r1_job(info, "r1a-gtt", &cmd, words, n)
			!= R5_GPU_P_OK) {
		gpu_stage_r1_line("r1a gtt job", x, y);
		goto out;
	}
	gpu_stage_unbind(&a);
	if (!gpu_stage_bind(&b, x))
		goto out;
	n = r5_r1_write(words, 8, x, 0x22222222u);
	gpu_stage_r1_line("r1a vram", x, y);
	if (n == 0 || gpu_stage_r1_job(info, "r1a-vram", &cmd, words, n)
			!= R5_GPU_P_OK)
		goto out;
	snprintf(what, sizeof(what), "r1a gtt %08lx vram %08lx",
		(unsigned long)gpu_stage_r1_word(&a),
		(unsigned long)gpu_stage_r1_word(&b));
	gpu_stage_r1_line(what, x, y);
	if (oldWord != NULL)
		*oldWord = gpu_stage_r1_word(&a);
	if (newWord != NULL)
		*newWord = gpu_stage_r1_word(&b);

	gpu_stage_unbind(&b);
	if (!gpu_stage_bind(&a, x))
		goto out;
	memset(a.cpu, 0, 4);
	memset(b.cpu, 0, 4);
	n = r5_r1_release(words, 8, x, 0x11111111u);
	gpu_stage_r1_line("r1b gtt", x, y);
	if (n == 0 || gpu_stage_r1_job(info, "r1b-gtt", &cmd, words, n)
			!= R5_GPU_P_OK)
		goto out;
	gpu_stage_unbind(&a);
	if (!gpu_stage_bind(&b, x))
		goto out;
	n = r5_r1_release(words, 8, x, 0x22222222u);
	gpu_stage_r1_line("r1b vram", x, y);
	if (n == 0 || gpu_stage_r1_job(info, "r1b-vram", &cmd, words, n)
			!= R5_GPU_P_OK)
		goto out;
	snprintf(what, sizeof(what), "r1b gtt %08lx vram %08lx",
		(unsigned long)gpu_stage_r1_word(&a),
		(unsigned long)gpu_stage_r1_word(&b));
	gpu_stage_r1_line(what, x, y);
	goto out;

r1c:
	if (which != R5_GPU_R1_C)
		goto out;
	gpu_stage_r1_line("r1c before", x, y);
	gpu_stage_unbind(&b);
	if (!gpu_stage_bind(&a, x))
		goto out;
	n = r5_r1_write(words, 8, y, 0x33333333u);
	gpu_stage_r1_line("r1c gtt", x, y);
	if (n == 0 || gpu_stage_r1_job(info, "r1c-gtt", &a, words, n)
			!= R5_GPU_P_OK)
		goto out;
	gpu_stage_unbind(&a);
	if (!gpu_stage_bind(&b, x))
		goto out;
	n = r5_r1_write(words, 8, y, 0x44444444u);
	memcpy(b.cpu, words, n * 4);
	r5_gfx9_stage_bytes(b.cpu, n * 4);
	gpu_stage_r1_line("r1c vram", x, y);
	if (gpu_stage_r1_job(info, "r1c-vram", &b, words, n) != R5_GPU_P_OK)
		goto out;
	snprintf(what, sizeof(what), "r1c dest %08lx",
		(unsigned long)gpu_stage_r1_word(&dest));
	gpu_stage_r1_line(what, x, y);
out:
	gpu_stage_release(&dest);
	gpu_stage_release(&b);
	gpu_stage_release(&cmd);
	gpu_stage_r1_line("r1 free a", x, y);
	gpu_stage_release(&a);
}


static status_t
gpu_stage_u(radeon_info* info)
{
	if (!gpu_render_enabled() || !gpu_selftest_enabled())
		return B_NOT_ALLOWED;
	sStageFresh = 0;
	gpu_stage_mtrr("before");
	gpu_stage_hdp(info);
	if (!r5_gfx9_vmid1_setup()) {
		dprintf("radeon_hd: u1 skip vmid\n");
		return B_NO_INIT;
	}
	bool stop = false;
	/* The HDP probe ran first and does not use the GPU. Group B then
	 * writes only, with the indirect buffer at a fresh low address.
	 * Group A fetches a VRAM indirect buffer. C1 is last. */
	if (!stop && !gpu_stage_pair(info, "b1", gpu_stage_fresh(), false,
			false, 0xffff800000041000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "b2", gpu_stage_fresh(), false,
			false, 0xffff800000041000ull, true, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "b3", gpu_stage_fresh(), false,
			false, 0xffff800000001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_dma(info, "b5", 0xffff800000041000ull, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a2", 0xffff800100000000ull, false,
			false, 0xffff800100001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a1", R5_GPU_HIGH_VA_MAX - 0x1000ull, false,
			false, R5_GPU_HIGH_VA_MAX - 0x2000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a3", 0xffff808000000000ull, false,
			false, 0xffff808000001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a8", 0x01000000ull, false,
			false, 0x01001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a7", 0x00100000ull, false,
			false, 0x00101000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a4", 0xffff8000c0000000ull, false,
			false, 0xffff8000c0001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a5", 0xffff800040000000ull, false,
			false, 0xffff800040001000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "a6", 0xffff800000200000ull, false,
			false, 0xffff800000201000ull, false, false, true, true, 0, 8, false))
		stop = true;
	if (!stop && !gpu_stage_pair(info, "c1",
			R5_GPU_HIGH_VA_OFFSET + 0x1000ull, false, false,
			R5_GPU_HIGH_VA_OFFSET + 0x2000ull, false, false,
			true, true, 0, 8, false))
		stop = true;
	gpu_stage_mtrr("after");
	return B_OK;
}








static status_t
gpu_debug_switch(void* buffer, size_t length)
{
	r5_gpu_debug_switch in;
	status_t status = gpu_copy_in(buffer, length, &in, sizeof(in));
	if (status != B_OK)
		return status;
	if (!gpu_debug_enabled())
		return B_NOT_ALLOWED;
	if ((in.which & R5_GPU_SWITCH_VMID_PER_FILE) != 0)
		return B_NOT_ALLOWED;
	if ((in.which & R5_GPU_SWITCH_CE_META) != 0) {
		dprintf("radeon_hd: gfx9_ce_meta is a boot setting\n");
		return B_NOT_ALLOWED;
	}
	/* Idle first. The flush is after the registers move. */
	bigtime_t deadline = system_time() + 5000000;
	while (r5_gfx9_user_seen() < sHighestSequence) {
		if (system_time() > deadline)
			return B_TIMED_OUT;
		snooze(1000);
	}
	r5_gfx9_switch_registers(
		(in.which & R5_GPU_SWITCH_INV_RANGE) != 0 ? (in.on ? 1 : 0) : -1,
		(in.which & R5_GPU_SWITCH_HUB_LINUX) != 0 ? (in.on ? 1 : 0) : -1,
		(in.which & R5_GPU_SWITCH_VMIDS) != 0 ? (in.on ? 1 : 0) : -1);
	if ((in.which & R5_GPU_SWITCH_FLUSH_FENCE) != 0)
		r5_gfx9_set_flush_fence(in.on ? 1 : 0);
	if ((in.which & R5_GPU_SWITCH_COND_EXEC) != 0)
		r5_gfx9_set_cond_exec(in.on ? 1 : 0);
	if ((in.which & R5_GPU_SWITCH_GDS) != 0)
		r5_gfx9_set_gds_switch(in.on ? 1 : 0);
	if ((in.which & R5_GPU_SWITCH_DEFERRED) != 0) {
		sDeferred = in.on ? 1 : 0;
		r5_gfx9_set_defer_stamp(sDeferred ? gpu_defer_stamp : 0);
	}
	if (!r5_gfx9_vmid1_flush())
		return B_ERROR;
	dprintf("radeon_hd: t %lld switch which %lu on %lu "
		"inv %d hub %d vmids %d fence %d cond %d gds %d defer %d pasid %d\n",
		(long long)system_time(), (unsigned long)in.which,
		(unsigned long)in.on, r5_gfx9_inv_range_on(),
		r5_gfx9_hub_linux_on(), r5_gfx9_vmids_on(),
		r5_gfx9_flush_fence_on(), r5_gfx9_cond_exec_on(),
		r5_gfx9_gds_switch_on(), sDeferred, r5_gfx9_pasid_map_on());
	return B_OK;
}



static void*
amd_device(void)
{
	if (sAmdDetached)
		return NULL;
	return gDeviceInfo[0];
}


static int
amd_read_reg(void* info, uint32 offset, uint32* value)
{
	radeon_info* device = (radeon_info*)info;
	if (value == NULL)
		return B_BAD_VALUE;
	if (offset != kGbAddrConfig)
		return B_NOT_ALLOWED;
	if (sAmdDetached || device == NULL || device->open_count <= 0
		|| device->init_status != B_OK || device->registers_area < 0
		|| device->registers == 0)
		return B_NO_INIT;
	*value = gpu_mmio(device, kGcSegment, offset);
	return B_OK;
}


static int
amd_vram_bytes(void* info, uint64* bytes)
{
	radeon_info* device = (radeon_info*)info;
	if (sAmdDetached || bytes == NULL || device == NULL
		|| device->shared_info == NULL)
		return B_ERROR;
	*bytes = (uint64)device->shared_info->frame_buffer_size * 1024ull;
	return B_OK;
}


/* GPU performance round 1, K13: MC_VM_FB_OFFSET is set by the firmware
 * and not written by this driver, so it is read once per device instead of
 * once per mapped page. */
static int
amd_vram_phys(void* info, uint64 byteOffset, uint64* phys)
{
	radeon_info* device = (radeon_info*)info;
	if (sAmdDetached || phys == NULL || device == NULL)
		return B_BAD_VALUE;
	uint32 fb = device->r5FbOffset;
	if (fb == 0) {
		uint32 raw = gpu_mmio(device, kGcSegment, 0x096b);
		if (raw == 0xffffffffu)
			return B_NO_INIT;
		fb = raw & 0x00ffffffu;
		device->r5FbOffset = fb;
	}
	*phys = ((uint64)fb << 24) + byteOffset;
	return B_OK;
}


static int
amd_vram_alloc(uint64 bytes, uint64* offset)
{
	if (sAmdDetached)
		return B_NO_INIT;
	return r5_gfx9_alloc_user_vram(bytes, offset);
}


static void
amd_vram_free(uint64 offset)
{
	if (sAmdDetached)
		return;
	r5_gfx9_free_user_vram(offset);
}


static uint64
amd_encode_pte(uint64 physical, uint32 flags, int system)
{
	struct r5_gfx9_mtype_policy policy = kR5Gfx93Mtype;
	policy.vram_live = sVramCached;
	uint64 pte = r5_gfx9_user_pte(physical, gpu_pte_flags(flags), system, 0,
		&policy);
	if (!system && sVramCached && !sVramPteLogged) {
		sVramPteLogged = 1;
		dprintf("radeon_hd: k1 vram pte %016llx mtype %llu\n",
			(unsigned long long)pte,
			(unsigned long long)((pte >> 57) & 3u));
	}
	return pte;
}


static int
amd_vm_map(void* vm, uint64 va, uint64 pte)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_vm_map((r5_vm*)vm, va, pte) ? 1 : 0;
}


static void
amd_vm_map_batch(int on)
{
	if (sAmdDetached)
		return;
	r5_gfx9_vm_map_batch(on);
}


static int
amd_vm_lookup(void* vm, uint64 va)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_vm_lookup((r5_vm*)vm, va) ? 1 : 0;
}


static int
amd_map_prt(void* vm, uint64 va)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_vm_map((r5_vm*)vm, va, kR5Gfx9PtePrt) ? 1 : 0;
}


static int
amd_vm_flush(void)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_vmid1_flush() ? 1 : 0;
}


static int
amd_vmid_prepare(void)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_vmid1_setup() ? 1 : 0;
}


static int
amd_vmid_per_file(void)
{
	return r5_gfx9_vmid_per_file() ? 1 : 0;
}


static void*
amd_shared_vm(void)
{
	if (sAmdDetached)
		return NULL;
	return r5_gfx9_shared_vm();
}


static int
amd_file_vm_init(void* vm, void* pages, uint32 pagesN)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_file_vm_init((r5_vm*)vm, (r5_vm_page*)pages, pagesN) ? 1 : 0;
}


static void
amd_file_vm_free(void* vm)
{
	if (sAmdDetached)
		return;
	r5_gfx9_file_vm_free((r5_vm*)vm);
}


static int
amd_vram_alloc_raw(uint64 bytes, uint64* offset, uint8** cpuOut)
{
	if (sAmdDetached)
		return B_NO_INIT;
	return r5_gfx9_alloc_user_vram_raw(bytes, offset, cpuOut);
}


static uint32
amd_commit_dwords(uint32 count, int fileTree, uint32 pasid)
{
	if (sAmdDetached)
		return 0;
	uint32 dwords = r5_gfx9_user_commit_dwords(count);
	/* The file's page-table base is written after the room wait, so the
	 * count includes one VM flush that touch() will make due. */
	if (fileTree && dwords != 0) {
		dwords += r5_cs_vm_switch_words();
		if (pasid != 0
			&& (r5_gfx9_pasid_map_on() || r5_gfx9_vmid_per_file()))
			dwords += 5u;
	}
	return dwords;
}


static int
amd_user_room(uint32 dwords)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_user_room(dwords) ? 1 : 0;
}


static uint64
amd_user_seen(void)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_user_seen();
}


static void
amd_set_debug(int on)
{
	r5_gfx9_set_debug(on);
}


static void
amd_set_job_pasid(uint32 pasid, uint64 client)
{
	r5_gfx9_set_job_pasid(pasid, client);
}


static void
amd_set_file_root(uint64 physical)
{
	r5_gfx9_vmid1_set_root(physical | (uint64)R5_GFX9_PTE_VALID);
}


static void
amd_set_shared_root(void)
{
	r5_gfx9_vmid1_set_root(r5_gfx9_vmid1_shared_root());
}


static void
amd_touch_root(void)
{
	r5_gfx9_vmid1_touch();
}


static int
amd_user_submit(const uint64* va, const uint32* dwords, const uint32* vmid,
	const uint32* flags, uint32 count, uint64 fenceCtx, int32* preamble,
	uint64* sequence)
{
	r5_gfx9_user_ib ibs[kMaxList];
	uint32 i;
	if (sAmdDetached || count > kMaxList || va == NULL || dwords == NULL
		|| vmid == NULL || flags == NULL || preamble == NULL
		|| sequence == NULL)
		return 0;
	for (i = 0; i < count; i++) {
		ibs[i].va = va[i];
		ibs[i].dwords = dwords[i];
		ibs[i].vmid = vmid[i];
		ibs[i].flags = flags[i];
	}
	return r5_gfx9_user_submit(ibs, count, fenceCtx, preamble, sequence) ? 1 : 0;
}


static int
amd_fault_take(uint32* pasid, uint32* vmid, uint64* addr)
{
	if (sAmdDetached)
		return 0;
	return r5_gfx9_fault_take(pasid, vmid, addr);
}


static void
amd_ring_waited(void)
{
	r5_gfx9_ring_waited();
}


static void
amd_ring_fill(uint32* waits, uint32* maxFill, uint32* dwords)
{
	if (sAmdDetached) {
		if (waits != NULL)
			*waits = 0;
		if (maxFill != NULL)
			*maxFill = 0;
		if (dwords != NULL)
			*dwords = 0;
		return;
	}
	r5_gfx9_ring_fill(waits, maxFill, dwords);
}


static int
amd_map_vram(uint64 offset, uint64 bytes, void** address)
{
	if (sAmdDetached)
		return B_NO_INIT;
	return r5_gfx9_map_vram(offset, bytes, address);
}


static int
amd_get_info(void* client, void* buffer, size_t length)
{
	return gpu_get_info((gpu_client*)client, buffer, length);
}


static int
amd_debug_switch(void* buffer, size_t length)
{
	return gpu_debug_switch(buffer, length);
}


static int
amd_stage_p(void* info, void* out)
{
	if (sAmdDetached)
		return ECANCELED;
	return gpu_stage_p((radeon_info*)info, (r5_gpu_stage_p*)out);
}


static int
amd_stage_u(void* info)
{
	if (sAmdDetached)
		return ECANCELED;
	return gpu_stage_u((radeon_info*)info);
}


static int
amd_stage_r1(void* info, uint32 which, uint64 x, uint64 y, uint32* oldWord,
	uint32* newWord)
{
	if (sAmdDetached)
		return ECANCELED;
	gpu_stage_r1((radeon_info*)info, which, x, y, oldWord, newWord);
	return B_OK;
}


static int
amd_log_state(const char* why, char* line, uint32 bytes)
{
	if (sAmdDetached)
		return B_NO_INIT;
	r5_gfx9_log_state(why, line, bytes);
	return B_OK;
}


static int
amd_gtt_wc(void)
{
	return r5_gfx9_wc_gtt() ? 1 : 0;
}


static int
amd_dump(const char* why)
{
	if (sAmdDetached)
		return B_OK;
	if (why == NULL)
		gpu_dump_priv();
	else
		gpu_ib_words(why);
	return B_OK;
}


static void
amd_irq_counts(uint32* msi, uint32* eop)
{
	r5_gfx9_ih_counts(msi, NULL, eop);
}


/* Intel GPU plan, step I2a. Moved here unchanged from the GPU core,
 * which no longer includes r5_cs.h, r5_vm.h or r5_vmid.h. */


static const char*
amd_log_prefix(void)
{
	return "radeon_hd";
}


static int
amd_va_fits(uint64 va, uint64 bytes)
{
	return r5_vm_va_fits(va, bytes);
}


static int
amd_ib_span(uint64 va, uint32 dwords, uint64* first, uint64* last)
{
	return r5_ib_span(va, dwords, first, last);
}


/* One level. The dword after the header pair is the child size. A
 * buffer that does not start on a packet is walked a dword at a time
 * until a type-3 header is found. At most four children. */
static void
amd_ib_children(const uint32* words, uint32 dwords,
	int (*follow)(void*, uint64, uint32), void* cookie)
{
	if (words == NULL || follow == NULL || dwords < 4)
		return;
	uint32 i = 0;
	uint32 followed = 0;
	while (i + 3 < dwords && followed < 4) {
		uint32 header = words[i];
		if ((header >> 30) != 3u) {
			i++;
			continue;
		}
		uint32 count = (header >> 16) & 0x3fffu;
		uint32 step = count + 2u;
		if (step < 2u || i + step > dwords)
			break;
		if (((header >> 8) & 0xffu) == 0x3fu && count >= 2u) {
			uint64 child = r5_cs_ib_va(words[i + 1u], words[i + 2u]);
			uint32 childDw = words[i + 3u] & 0xfffffu;
			if (child != 0 && childDw != 0 && childDw <= 65536u) {
				if (follow(cookie, child, childDw))
					followed++;
			}
		}
		i += step;
	}
}


/* VMIDs 2-15 for file trees; VMID 1 is the shared tree (r5_vmid.h). */
static r5_vmid_mgr sFileVmids;
static bool sFileVmidsReady = false;

/* 5625U stick of 16 Nov 2026: app_server's Skia drawing needed about
 * 254 table pages, against 256 here. 1024 is the shared tree's size
 * (gfx9_k12.cpp sVm). Only pages in use take VRAM, from the reserve
 * R5_VM_RESERVED_VRAM. */
static const uint32 kFileVmPages = 1024;


static void*
amd_file_vm_create(uint32* pages)
{
	if (pages == NULL)
		return NULL;
	r5_vm* vm = (r5_vm*)malloc(sizeof(r5_vm));
	if (vm == NULL)
		return NULL;
	r5_vm_page* table = (r5_vm_page*)malloc(sizeof(r5_vm_page) * kFileVmPages);
	if (table == NULL) {
		free(vm);
		return NULL;
	}
	if (!amd_file_vm_init(vm, table, kFileVmPages)) {
		free(table);
		free(vm);
		return NULL;
	}
	if (!sFileVmidsReady) {
		r5_vmid_init_files(&sFileVmids);
		sFileVmidsReady = true;
	}
	*pages = kFileVmPages;
	return vm;
}


static void
amd_file_vm_destroy(void* vm)
{
	if (vm == NULL)
		return;
	r5_vm_page* table = ((r5_vm*)vm)->pages;
	amd_file_vm_free(vm);
	free(table);
	free(vm);
}


static uint32
amd_vm_pages(void* vm)
{
	return vm != NULL ? ((r5_vm*)vm)->used : 0;
}


static uint32
amd_vm_capacity(void* vm)
{
	return vm != NULL ? ((r5_vm*)vm)->capacity : 0;
}


static uint32
amd_as_shared_id(void)
{
	return 1;
}


static uint32
amd_as_bind(void* vm, uint32 owner, uint64 retired, uint64 tlbSeq)
{
	if (vm == NULL)
		return 0;
	int flush = 0;
	uint32 vmid = r5_vmid_reserve(&sFileVmids, owner, retired, tlbSeq,
		&flush);
	if (vmid == 0)
		return 0;
	/* The root is always this file's, so a flush another change asked
	 * for writes the right table into this VMID. */
	amd_set_file_root(((r5_vm*)vm)->pages[0].physical);
	if (!sFlushOnChange || flush)
		amd_touch_root();
	return vmid;
}


static void
amd_as_unbind(int submitted, uint64 sequence)
{
	if (submitted)
		r5_vmid_arm(&sFileVmids, sequence);
	else
		r5_vmid_cancel(&sFileVmids);
	amd_set_shared_root();
	/* File VMIDs start at 2 (r5_vmid_init_files), so a file job never
	 * changed VMID 1; with gfx9_flush_on_change it is not flushed again. */
	if (!sFlushOnChange)
		amd_touch_root();
}


static void
amd_as_release(uint32 owner, uint64 retired)
{
	r5_vmid_release(&sFileVmids, owner, retired);
}


static uint64
amd_as_busy_until(uint32 owner)
{
	return r5_vmid_last_fence(&sFileVmids, owner);
}


/* Owners stay, so a lost file that frees its tree later releases only
 * its own slots; every slot flushes on its next use. */
static void
amd_as_after_reset(void)
{
	if (sAmdDetached)
		return;
	if (sFileVmidsReady)
		r5_vmid_after_reset(&sFileVmids);
}


/* The writeback can sit still while the MMIO read pointer moves. The
 * room line tells those apart. The wait lines are once a boot: the
 * packet the PFP is polling, and the dword at that address. */
static void
amd_room_debug(void)
{
	uint32 ihRptr = 0;
	uint32 ihWptr = 0;
	uint32 eop = 0;
	r5_gfx9_debug_wait();
	r5_gfx9_debug_room();
	r5_gfx9_ih_ptrs(&ihRptr, &ihWptr);
	r5_gfx9_ih_counts(NULL, NULL, &eop);
	dprintf("radeon_hd: wait ih rptr %08lx wptr %08lx eop %lu\n",
		(unsigned long)ihRptr, (unsigned long)ihWptr,
		(unsigned long)eop);
}


static void
amd_ih_counts(uint32* msi, uint32* early, uint32* eop)
{
	r5_gfx9_ih_counts(msi, early, eop);
}


/* M10 hang policy. The mode-2 reset is r5_smu12.cpp, from the kernel. */
static int
amd_reset_mode2(void* info)
{
	(void)info;
	if (sAmdDetached)
		return B_ERROR;
	return r5_gfx9_kernel_reset() ? B_OK : B_ERROR;
}


/* The fixed sequences again, then the user fence and the kernel
 * context start over on the new ring. */
static int
amd_restart(void* info)
{
	(void)info;
	if (sAmdDetached)
		return B_ERROR;
	if (!r5_gfx9_kernel_restart())
		return B_ERROR;
	r5_gfx9_after_restart();
	sKernelPreamble = 0;
	return B_OK;
}


static gpu_stage_page sHangIb;
static gpu_stage_page sHangWord;


static void
gpu_hang_job_release()
{
	gpu_stage_release(&sHangIb);
	gpu_stage_release(&sHangWord);
}


/* GPU off. If the CP still runs the hang job, the word it waits for
 * lets it finish before the pages go. */
static void
amd_hang_release()
{
	if (sAmdDetached)
		return;
	if (sHangWord.cpu != NULL) {
		((volatile uint32*)sHangWord.cpu)[64 / 4] = 1;
		r5_gfx9_stage_bytes(sHangWord.cpu, 4096);
		snooze(1000);
	}
	gpu_hang_job_release();
}


/* The marker of stage P, on its own: one WRITE_DATA through VMID 1 to
 * a fresh page, its fence, and the word read back through the kernel
 * mapping. Run after a reset, before new contexts are allowed. */
static int
amd_selftest(void* info)
{
	radeon_info* device = (radeon_info*)info;
	if (sAmdDetached)
		return B_NO_INIT;
	if (!r5_gfx9_vmid1_setup()) {
		dprintf("radeon_hd: mark selftest vmid\n");
		return B_NO_INIT;
	}
	gpu_hang_job_release();
	gpu_stage_page ib;
	gpu_stage_page page;
	memset(&ib, 0, sizeof(ib));
	memset(&page, 0, sizeof(page));
	if (!gpu_stage_map(device, &ib, gpu_stage_fresh(), false)
		|| !gpu_stage_map(device, &page, gpu_stage_fresh(), false)) {
		dprintf("radeon_hd: mark selftest map\n");
		gpu_stage_release(&ib);
		gpu_stage_release(&page);
		return B_NO_MEMORY;
	}
	memset(page.cpu, 0, 4096);
	r5_gfx9_stage_bytes(page.cpu, 4096);
	uint32 probe[8];
	memset(probe, 0, sizeof(probe));
	uint32 n = r5_stage_p_build(R5_P_WRITE_DATA, page.va, probe, 8, 0);
	bool ok = false;
	if (n == 6) {
		probe[4] = R5_P_MARK_VALUE;
		memcpy(ib.cpu, probe, n * 4);
		r5_gfx9_stage_bytes(ib.cpu, n * 4);
		if (gpu_stage_submit(device, 0, "mark", ib.va, n, 0, 0)
				== R5_GPU_P_OK) {
			uint32 back = 0;
			ok = r5_gfx9_vmid1_copy(page.va, &back, 1) == 1
				&& back == R5_P_MARK_VALUE;
			if (!ok)
				dprintf("radeon_hd: mark selftest readback %08lx\n",
					(unsigned long)back);
		}
	}
	gpu_stage_release(&page);
	gpu_stage_release(&ib);
	return ok ? B_OK : B_ERROR;
}


/* gpu_hang_test: one IB whose WAIT_REG_MEM waits for a GTT dword that
 * stays 0 (r5_hang_ib.h). It is a kernel job like a stage P step, so
 * the watchdog sees it. The pages stay until the self-test after the
 * reset releases them. */
static int
amd_hang_job(void* info, uint64* sequence)
{
	radeon_info* device = (radeon_info*)info;
	if (sequence == NULL)
		return B_BAD_VALUE;
	*sequence = 0;
	if (sAmdDetached || !r5_gfx9_vmid1_setup())
		return B_NO_INIT;
	gpu_hang_job_release();
	int slot = -1;
	for (uint32 i = 0; i < kMaxJob && slot < 0; i++) {
		if (!sJobs[i].live)
			slot = (int)i;
	}
	if (slot < 0)
		return B_BUSY;
	if (!gpu_stage_map(device, &sHangIb, gpu_stage_fresh(), false)
		|| !gpu_stage_map(device, &sHangWord, gpu_stage_fresh(), true)) {
		gpu_hang_job_release();
		return B_NO_MEMORY;
	}
	memset(sHangWord.cpu, 0, 4096);
	uint32 n = r5_hang_ib((uint32*)sHangIb.cpu, 4096 / 4, sHangWord.va + 64);
	if (n == 0) {
		gpu_hang_job_release();
		return B_ERROR;
	}
	r5_gfx9_stage_bytes(sHangIb.cpu, n * 4);
	uint32 need = r5_gfx9_user_commit_dwords(1);
	if (need == 0 || !r5_gfx9_user_room(need)) {
		gpu_hang_job_release();
		return B_BUSY;
	}
	r5_gfx9_user_ib submit;
	memset(&submit, 0, sizeof(submit));
	submit.va = sHangIb.va;
	submit.dwords = n;
	submit.vmid = 1;
	sLastIbVa = sHangIb.va;
	sLastIbN = 1;
	sLastIbList[0] = sHangIb.va;
	sLastIbDw[0] = n;
	r5_gfx9_set_debug(gpu_submit_log_enabled() ? 1 : 0);
	r5_gfx9_set_job_pasid(0, 0);
	uint64 seq = 0;
	if (!r5_gfx9_user_submit(&submit, 1, 0, &sKernelPreamble, &seq)) {
		gpu_hang_job_release();
		return B_ERROR;
	}
	memset(&sJobs[slot], 0, sizeof(sJobs[slot]));
	sJobs[slot].live = true;
	sJobs[slot].written = true;
	sJobs[slot].sequence = seq;
	sJobs[slot].submitted = system_time();
	*sequence = seq;
	return B_OK;
}


static int
amd_fault_status(uint32* status)
{
	if (sAmdDetached)
		return B_NO_INIT;
	return r5_gfx9_fault_status(status) ? B_OK : B_ERROR;
}


static int amd_scanout(void* info, uint32* width, uint32* height,
	uint32* bytesPerRow, uint32* format, uint64* vramOffset, uint64* bytes);


/* M11 third review: fork() copies every area of a team, a BO_MAP mapping
 * too (B_KERNEL_AREA does not stop that), onto the same cache. A child
 * that never calls exec would keep the VRAM after the buffer is freed and
 * given to another one. The last reference deletes those copies first;
 * the program's own clones are gone by then. The ids are taken under the
 * cache lock and deleted after it (vm_delete_area locks the cache). */
extern "C" bool team_is_valid(team_id id);


static int
amd_drop_copies(int32_t kernelArea)
{
	/* M11 fourth review: no small cap (a program could leave the VRAM out
	 * of the allocator with more copies than that), and one log line per
	 * call, not per copy. Each round deletes what it found, so the loop
	 * ends unless copies are made faster than they are deleted. */
	int32 deleted = 0;
	team_id lastTeam = -1;
	for (int round = 0; round < 4096; round++) {
		team_id teams[16];
		area_id areas[16];
		int32 count = 0;
		VMArea* source = VMAreas::Lookup(kernelArea);
		if (source == NULL) {
			/* Review after M11: the caller still holds the kernel area,
			 * so it cannot be gone; if it is, keeping the VRAM is the
			 * safe side (B_OK would give the page back). */
			return B_ERROR;
		}
		VMCache* cache = vm_area_get_locked_cache(source);
		for (VMArea* area = cache->areas.First(); area != NULL && count < 16;
				area = cache->areas.GetNext(area)) {
			if (area->id == kernelArea)
				continue;
			teams[count] = area->address_space->ID();
			areas[count] = area->id;
			count++;
		}
		vm_area_put_locked_cache(cache);
		if (count == 0) {
			if (deleted != 0) {
				dprintf("radeon_hd: %" B_PRId32 " vram mapping copies deleted,"
					" last of team %" B_PRId32 "\n", deleted, lastTeam);
			}
			return B_OK;
		}
		for (int32 i = 0; i < count; i++) {
			// External review: a copy whose team just ended is gone
			// with it, as in gpu_bo_release.
			if (team_is_valid(teams[i]))
				vm_delete_area(teams[i], areas[i], true);
			deleted++;
			lastTeam = teams[i];
		}
	}
	dprintf("radeon_hd: vram mapping copies left after %" B_PRId32
		" deleted\n", deleted);
	return B_BUSY;
}


// #pragma mark - GPU sensors design (docs/design/GPU-SENSORS.md)


extern int32 radeon_thermal_query(radeon_info& info);
extern "C" bool r5_gfx9_sensor_table(uint64* mc, const volatile uint8** cpu,
	const char** why);
extern "C" bool r5_smu12_read_metrics(radeon_info* info, uint64 tableMc,
	const volatile uint8* table, void* out, size_t bytes,
	const volatile bool* resetting);


/* SmuMetrics_t, Linux v6.18 drivers/gpu/drm/amd/pm/swsmu/inc/pmfw_if/
 * smu12_driver_if.h (MIT, Copyright 2019 AMD): every field is a uint16.
 * Clocks in MHz, activity in 1/100 %, temperatures in 1/100 degree C. */
struct amd_smu12_metrics {
	uint16	ClockFrequency[18];
	uint16	AverageGfxclkFrequency;
	uint16	AverageSocclkFrequency;
	uint16	AverageVclkFrequency;
	uint16	AverageFclkFrequency;
	uint16	AverageGfxActivity;
	uint16	AverageUvdActivity;
	uint16	Voltage[2];
	uint16	Current[2];
	uint16	Power[2];
	uint16	FanPwm;
	uint16	CurrentSocketPower;
	uint16	CoreFrequency[8];
	uint16	CorePower[8];
	uint16	CoreTemperature[8];
	uint16	L3Frequency[2];
	uint16	L3Temperature[2];
	uint16	GfxTemperature;
	uint16	SocTemperature;
	uint16	ThrottlerStatus;
	uint16	spare;
	uint16	StapmOriginalLimit;
	uint16	StapmCurrentLimit;
	uint16	ApuPower;
	uint16	dGpuPower;
	uint16	VddTdcValue;
	uint16	SocTdcValue;
	uint16	VddEdcValue;
	uint16	SocEdcValue;
	uint16	reserve[2];
};

static_assert(offsetof(amd_smu12_metrics, GfxTemperature) == 60 * 2,
	"SmuMetrics_t layout");

/* CLOCK_IDs_e of smu12_driver_if.h. */
static const uint32 kSmu12ClockFclk = 15;
static const uint32 kSmu12ClockGfxclk = 17;

/* Linux caches the table for 1 ms (smu_cmn_get_metrics_table); R5 reads
 * it at most every 250 ms (owner's choice 5). */
static const bigtime_t kSensorCacheUs = 250000;
static mutex sSensorLock = MUTEX_INITIALIZER("r5 gpu sensors");
static r5_gpu_sensors sSensorLast;
static bigtime_t sSensorAt = 0;
static int32 sGfxPercentX100 = -1;
static int32 sVideoPercentX100 = -1;


/* GPU performance round 1, open item H1: with gpu_debug, the GFX clock
 * the SMU reported over the last 10 s, from the sensor reads the power
 * server already makes. Without SMU DPM messages this shows whether the
 * firmware clocks the GPU up under load and whether it throttles. */
static uint32 sSmuPerfSamples = 0;
static uint32 sSmuPerfMin = 0;
static uint32 sSmuPerfMax = 0;
static uint64 sSmuPerfSum = 0;
static uint32 sSmuPerfLoadMax = 0;
static uint32 sSmuPerfTempMax = 0;
static uint32 sSmuPerfThrottle = 0;
static bigtime_t sSmuPerfSince = 0;


static void
amd_smu_perf_note(uint32 gfxMhz, uint32 temp, uint32 load, uint32 throttle)
{
	if (!sDebugOn)
		return;
	bigtime_t now = system_time();
	if (sSmuPerfSamples == 0 || gfxMhz < sSmuPerfMin)
		sSmuPerfMin = gfxMhz;
	if (gfxMhz > sSmuPerfMax)
		sSmuPerfMax = gfxMhz;
	if (load > sSmuPerfLoadMax)
		sSmuPerfLoadMax = load;
	if (temp > sSmuPerfTempMax)
		sSmuPerfTempMax = temp;
	sSmuPerfThrottle |= throttle;
	sSmuPerfSum += gfxMhz;
	sSmuPerfSamples++;
	if (sSmuPerfSince == 0)
		sSmuPerfSince = now;
	if (now - sSmuPerfSince < 10000000)
		return;
	dprintf("radeon_hd: 10 s smu gfxclk MHz min %u avg %u max %u load max"
		" %u.%02u%% temp max %u.%02u C throttle 0x%x samples %u\n",
		sSmuPerfMin, (uint32)(sSmuPerfSum / sSmuPerfSamples), sSmuPerfMax,
		sSmuPerfLoadMax / 100, sSmuPerfLoadMax % 100, sSmuPerfTempMax / 100,
		sSmuPerfTempMax % 100, sSmuPerfThrottle, sSmuPerfSamples);
	sSmuPerfSince = now;
	sSmuPerfSamples = 0;
	sSmuPerfMin = sSmuPerfMax = 0;
	sSmuPerfSum = 0;
	sSmuPerfLoadMax = sSmuPerfTempMax = 0;
	sSmuPerfThrottle = 0;
}


/* ThrottlerStatus bits (smu12_driver_if.h 157-169) in the groups of
 * smu_cmn_get_indep_throttler_status(): power SPL, FPPT, SPPT, SPPT_APU;
 * thermal THM_CORE, THM_GFX, THM_SOC, PROCHOT_CPU, PROCHOT_GFX; current
 * TDC_VDD, TDC_SOC, EDC_CPU, EDC_GFX. */
static uint32
amd_smu12_throttle(uint16 status)
{
	uint32 groups = 0;
	if ((status & 0x000f) != 0)
		groups |= R5_GPU_THROTTLE_POWER;
	if ((status & ((1u << 4) | (1u << 5) | (1u << 6) | (1u << 9)
			| (1u << 10))) != 0)
		groups |= R5_GPU_THROTTLE_THERMAL;
	if ((status & ((1u << 7) | (1u << 8) | (1u << 11) | (1u << 12))) != 0)
		groups |= R5_GPU_THROTTLE_CURRENT;
	if ((status & ~0x1fffu) != 0)
		groups |= R5_GPU_THROTTLE_OTHER;
	return groups;
}


static void
amd_sensor_add(r5_gpu_sensors* out, uint32 kind, int64 value)
{
	if (out->count >= R5_GPU_SENSOR_MAX)
		return;
	out->sensor[out->count].kind = kind;
	out->sensor[out->count].flags = 0;
	out->sensor[out->count].value = value;
	out->count++;
}


/* Haiku's own register read (sensors.cpp), only for the families whose
 * register it reads the way Linux radeon does: R700, Evergreen, Northern
 * and Southern Islands (rv770_get_temp, evergreen_get_temp, sumo_get_temp,
 * si_get_temp). Fusion PALM and Trinity (ARUBA) are read through the SMC
 * on Linux and are left out, as every later family. */
static bool
amd_legacy_temp(uint16 chip)
{
	if (chip < RADEON_RV770 || chip > RADEON_HAINAN)
		return false;
	return chip != RADEON_PALM && chip != RADEON_ARUBA;
}


/* GPU sensors design: why a reading has no SMU values, once per reason
 * and boot, so the syslog shows the failing step without a line per
 * read. */
static int32 sSensorLogged = 0;
static const int32 kSensorLogNotOpen = 1 << 0;
static const int32 kSensorLogReset = 1 << 1;
static const int32 kSensorLogTable = 1 << 2;
static const int32 kSensorLogSmu = 1 << 3;
static const int32 kSensorLogFirst = 1 << 4;
static const int32 kSensorLogLegacy = 1 << 5;


static bool
amd_sensor_log_once(int32 bit)
{
	return (atomic_or(&sSensorLogged, bit) & bit) == 0;
}


extern "C" void
r5_gpu_amd_detach()
{
	gpu_lock();
	gpu_wait_reset();
	sAmdDetached = true;
	gpu_detach_clients();
	gpu_unlock();
}


extern "C" void
r5_gpu_amd_attach(radeon_info& info)
{
	gpu_lock();
	if (r5_gfx9_started()
		&& (info.kernel_window == NULL || info.kernel_window_area < 0)) {
		sAmdDetached = true;
		sGpuOff = true;
		dprintf("radeon_hd: reopened after stop; GPU stays off until reboot"
			" (software path)\n");
	} else {
		sAmdDetached = false;
	}
	gpu_unlock();
}


static int
amd_read_sensors(void* info, void* buffer)
{
	radeon_info* device = (radeon_info*)info;
	r5_gpu_sensors* out = (r5_gpu_sensors*)buffer;
	if (device == NULL || out == NULL)
		return B_BAD_VALUE;
	mutex_lock(&sSensorLock);
	bigtime_t now = system_time();
	if (sSensorAt != 0 && now - sSensorAt < kSensorCacheUs) {
		out->count = sSensorLast.count;
		out->throttle = sSensorLast.throttle;
		out->time = sSensorLast.time;
		memcpy(out->sensor, sSensorLast.sensor, sizeof(out->sensor));
		mutex_unlock(&sSensorLock);
		return B_OK;
	}
	r5_gpu_sensors fresh;
	memset(&fresh, 0, sizeof(fresh));
	int32 gfx = -1;
	int32 video = -1;
	/* Lock order: sSensorLock -> gLock -> r5_smu12.cpp sSmuLock (no sGpuLock
	 * held across SMU mailbox waits). Holding gLock keeps registers mapped
	 * across radeon_hd_uninit().
	 * sResetting is read without sGpuLock here so sensor reads never take or
	 * wait on sGpuLock; sResetting is a single bool updated under sGpuLock
	 * on reset start/end, and r5_smu12_read_metrics() re-checks it under its
	 * sensor SMU lock before each mailbox message. A read already inside a
	 * mailbox can still overlap the start of a reset, as on main (the reset
	 * path never waits for a sensor read). */
	mutex_lock(&gLock);
	bool resetting = sResetting || sSleeping;
	bool open = !sAmdDetached && device->open_count > 0
		&& device->init_status == B_OK && device->registers != 0
		&& device->registers_area >= 0;
	uint64 tableMc = 0;
	const volatile uint8* table = NULL;
	const char* why = NULL;
	amd_smu12_metrics metrics;
	bool haveTable = false;
	bool smuOk = false;
	if (!open) {
		if (amd_sensor_log_once(kSensorLogNotOpen)) {
			dprintf("radeon_hd: sensors: device not open (open %" B_PRId32
				" init %s)\n", device->open_count,
				strerror(device->init_status));
		}
	} else if (resetting) {
		if (amd_sensor_log_once(kSensorLogReset))
			dprintf("radeon_hd: sensors: skipped during a GPU reset\n");
	} else {
		haveTable = r5_gfx9_sensor_table(&tableMc, &table, &why);
		if (!haveTable && !amd_legacy_temp(device->chipsetID)
			&& amd_sensor_log_once(kSensorLogTable)) {
			dprintf("radeon_hd: sensors: no SMU table: %s\n",
				why != NULL ? why : "unknown");
		}
		if (haveTable) {
			smuOk = r5_smu12_read_metrics(device, tableMc, table, &metrics,
				sizeof(metrics), &sResetting);
			if (sResetting) {
				resetting = true;
				smuOk = false;
			} else if (!smuOk && amd_sensor_log_once(kSensorLogSmu)) {
				dprintf("radeon_hd: sensors: SMU metrics read failed (table"
					" mc 0x%" B_PRIx64 ")\n", tableMc);
			}
		}
	}
	if (smuOk) {
		if (amd_sensor_log_once(kSensorLogFirst)) {
			dprintf("radeon_hd: sensors: first SMU read: edge %u.%02u C, hot"
				" spot %u.%02u C, gfx %u MHz, fclk %u MHz, load %u.%02u%%,"
				" throttler 0x%x\n", metrics.GfxTemperature / 100,
				metrics.GfxTemperature % 100, metrics.SocTemperature / 100,
				metrics.SocTemperature % 100,
				metrics.ClockFrequency[kSmu12ClockGfxclk],
				metrics.ClockFrequency[kSmu12ClockFclk],
				metrics.AverageGfxActivity / 100,
				metrics.AverageGfxActivity % 100, metrics.ThrottlerStatus);
		}
		/* renoir_get_smu_metrics_data: edge is GfxTemperature, hot spot
		 * SocTemperature; SCLK ClockFrequency[GFXCLK], MCLK [FCLK]. */
		amd_sensor_add(&fresh, R5_GPU_SENSOR_TEMP_EDGE,
			(int64)metrics.GfxTemperature * 10);
		amd_sensor_add(&fresh, R5_GPU_SENSOR_TEMP_JUNCTION,
			(int64)metrics.SocTemperature * 10);
		amd_sensor_add(&fresh, R5_GPU_SENSOR_CLOCK_GFX,
			(int64)metrics.ClockFrequency[kSmu12ClockGfxclk] * 1000);
		amd_sensor_add(&fresh, R5_GPU_SENSOR_CLOCK_MEMORY,
			(int64)metrics.ClockFrequency[kSmu12ClockFclk] * 1000);
		amd_sensor_add(&fresh, R5_GPU_SENSOR_LOAD_GFX,
			(int64)metrics.AverageGfxActivity / 10);
		fresh.throttle = amd_smu12_throttle(metrics.ThrottlerStatus);
		amd_smu_perf_note(metrics.ClockFrequency[kSmu12ClockGfxclk],
			metrics.GfxTemperature, metrics.AverageGfxActivity,
			metrics.ThrottlerStatus);
		gfx = metrics.AverageGfxActivity;
		video = metrics.AverageUvdActivity;
	} else if (open && !resetting && amd_legacy_temp(device->chipsetID)) {
		int32 temp = radeon_thermal_query(*device);
		if (temp != -1)
			amd_sensor_add(&fresh, R5_GPU_SENSOR_TEMP_EDGE, temp);
		else if (amd_sensor_log_once(kSensorLogLegacy))
			dprintf("radeon_hd: sensors: legacy temperature read failed\n");
	}
	mutex_unlock(&gLock);
	if (resetting && sSensorAt != 0) {
		out->count = sSensorLast.count;
		out->throttle = sSensorLast.throttle;
		out->time = sSensorLast.time;
		memcpy(out->sensor, sSensorLast.sensor, sizeof(out->sensor));
		mutex_unlock(&sSensorLock);
		return B_OK;
	}
	fresh.time = (uint64)now;
	sSensorLast = fresh;
	sSensorAt = now;
	sGfxPercentX100 = gfx;
	sVideoPercentX100 = video;
	out->count = fresh.count;
	out->throttle = fresh.throttle;
	out->time = fresh.time;
	memcpy(out->sensor, fresh.sensor, sizeof(out->sensor));
	mutex_unlock(&sSensorLock);
	return B_OK;
}


/* The name and the PCI ids, and the SMU's own figures from the last
 * sensor reading: the 3D engine's, and the video engine's, which R5 does
 * not drive (owner's choice 12: R5's own measurement first, the firmware
 * figure only for an engine R5 does not drive). */
static int
amd_read_activity(void* info, void* buffer)
{
	radeon_info* device = (radeon_info*)info;
	r5_gpu_activity* out = (r5_gpu_activity*)buffer;
	if (device == NULL || out == NULL)
		return B_BAD_VALUE;
	out->vendor = 0x1002;
	if (device->pci != NULL)
		out->device = device->pci->device_id;
	if (device->deviceName != NULL)
		strlcpy(out->name, device->deviceName, sizeof(out->name));
	mutex_lock(&sSensorLock);
	int32 gfx = sGfxPercentX100;
	int32 video = sVideoPercentX100;
	mutex_unlock(&sSensorLock);
	for (uint32 i = 0; i < out->engine_count; i++) {
		if (out->engine[i].engine == R5_GPU_ENGINE_3D && gfx >= 0) {
			out->engine[i].percent_x100 = gfx;
			out->engine[i].flags |= R5_GPU_ACTIVITY_FIRMWARE;
		}
		/* The core lists the engine itself once it has a ring for it. */
		if (out->engine[i].engine == R5_GPU_ENGINE_VIDEO_DEC && video >= 0) {
			out->engine[i].percent_x100 = video;
			out->engine[i].flags |= R5_GPU_ACTIVITY_FIRMWARE;
			video = -1;
		}
	}
	if (video >= 0 && out->engine_count < R5_GPU_ENGINE_MAX) {
		r5_gpu_engine_activity* engine = &out->engine[out->engine_count++];
		engine->engine = R5_GPU_ENGINE_VIDEO_DEC;
		engine->flags = R5_GPU_ACTIVITY_FIRMWARE;
		engine->busy_ns = 0;
		engine->percent_x100 = video;
	}
	return B_OK;
}


/* The GPU around S0ix (docs/GRAPHICS.md, "The GPU around S0ix"). The programs
 * are stopped while the hook runs, the retire thread is not. */
extern "C" void r5_smu12_forget_table();
status_t r5_gfx9_sleep_off();
bool r5_gfx9_sleep_on(bool* _interrupts);
bool r5_gfx9_display_answers();

static bool sSleepRegistered = false;
static radeon_info* sSleepInfo = NULL;


/* From S3 nothing of the GPU comes back without its whole start. The words are
 * those of the PCI bus manager (PCI::_CheckSleep()), which SleepReason.h of
 * Deskbar knows. */
static status_t
amd_sleep_check(void* cookie, char* reason, size_t size)
{
	radeon_info* info = (radeon_info*)cookie;
	const char* why = NULL;
	if (!r5_sleep_uses_s0ix())
		why = " from S3";
	else if (sAmdDetached || !r5_gfx9_started())
		why = ": it is not started";
	else if (sGpuOff)
		why = ": it is off until the next start";
	if (why == NULL)
		return B_OK;
	r5_sleep_refuse(reason, size, "the graphics card %04x:%04x has no driver "
		"that can sleep%s", info->pci->vendor_id, info->pci->device_id, why);
	return B_NOT_SUPPORTED;
}


static status_t
amd_sleep_hook(void* cookie, bool resume)
{
	(void)cookie;
	if (!resume) {
		status_t status = r5_gpu_sleep();
		if (status != B_OK) {
			dprintf("radeon_hd: sleep: the GPU is not idle: %s\n",
				strerror(status));
			return status;
		}
		/* gLock: a sensor read that talks to the SMU is over, and the next
		 * one sees sSleeping. */
		mutex_lock(&gLock);
		status = r5_gfx9_sleep_off();
		mutex_unlock(&gLock);
		if (status != B_OK)
			r5_gpu_sleep_cancel();
		return status;
	}

	bool interrupts;
	mutex_lock(&gLock);
	bool answers = r5_gfx9_sleep_on(&interrupts);
	mutex_unlock(&gLock);
	r5_smu12_forget_table();
	status_t status = r5_gpu_wake(answers, interrupts);
	if (status != B_OK && !r5_gfx9_display_answers())
		r5_sleep_restart("the graphics card and the screens did not come back");
	return status;
}


/* Once, when the GPU has passed its checks. It stays registered when the
 * device is closed: the hook then says that it cannot sleep. */
extern "C" void
r5_gpu_sleep_register(radeon_info* info)
{
	if (sSleepRegistered)
		return;
	r5_sleep_pci_device device = { info->pci->bus, info->pci->device,
		info->pci->function };
	status_t status = r5_register_sleep_check(amd_sleep_check, info);
	if (status == B_OK) {
		status = r5_register_sleep_hook("radeon_hd", &device, amd_sleep_hook,
			info);
		if (status != B_OK)
			r5_unregister_sleep_check(amd_sleep_check, info);
	}
	if (status != B_OK)
		dprintf("radeon_hd: sleep: no hook: %s\n", strerror(status));
	sSleepRegistered = status == B_OK;
	sSleepInfo = info;
}


extern "C" void
r5_gpu_sleep_unregister()
{
	if (!sSleepRegistered)
		return;
	r5_unregister_sleep_hook(amd_sleep_hook, sSleepInfo);
	r5_unregister_sleep_check(amd_sleep_check, sSleepInfo);
	sSleepRegistered = false;
}


r5_gpu_backend_ops gR5GpuOps = {
	amd_device,
	amd_read_reg,
	amd_vram_bytes,
	amd_vram_phys,
	amd_vram_alloc,
	amd_vram_free,
	amd_encode_pte,
	amd_vm_map,
	amd_vm_lookup,
	amd_map_prt,
	amd_vm_flush,
	amd_vmid_prepare,
	amd_vmid_per_file,
	amd_shared_vm,
	amd_file_vm_init,
	amd_commit_dwords,
	amd_user_room,
	amd_user_seen,
	amd_set_debug,
	amd_set_job_pasid,
	amd_set_file_root,
	amd_set_shared_root,
	amd_touch_root,
	amd_user_submit,
	amd_get_info,
	amd_debug_switch,
	amd_stage_p,
	amd_stage_u,
	amd_stage_r1,
	amd_log_state,
	amd_dump,
	amd_gtt_wc,
	amd_fault_take,
	amd_map_vram,
	amd_ring_waited,
	amd_ring_fill,
	amd_scanout,
	amd_reset_mode2,
	amd_restart,
	amd_selftest,
	amd_hang_job,
	amd_fault_status,
	amd_hang_release,
	amd_drop_copies,
	amd_file_vm_free,
	amd_vram_alloc_raw,
	amd_irq_counts,
	amd_log_prefix,
	amd_va_fits,
	amd_ib_span,
	amd_ib_children,
	amd_file_vm_create,
	amd_file_vm_destroy,
	amd_vm_pages,
	amd_as_shared_id,
	amd_as_bind,
	amd_as_unbind,
	amd_as_release,
	amd_as_busy_until,
	amd_as_after_reset,
	amd_room_debug,
	amd_ih_counts,
	amd_vm_capacity,
	amd_read_sensors,
	amd_read_activity,
	NULL,	// buffer_limits: the defaults (r5_share.h) are AMD's
	NULL,	// wait_boost
	amd_vm_map_batch
};


static int
amd_scanout(void* info, uint32* width, uint32* height, uint32* bytesPerRow,
	uint32* format, uint64* vramOffset, uint64* bytes)
{
	radeon_info* device = (radeon_info*)info;
	if (sAmdDetached || device == NULL || device->shared_info == NULL
		|| width == NULL
		|| height == NULL || bytesPerRow == NULL || format == NULL
		|| vramOffset == NULL || bytes == NULL)
		return B_ERROR;
	radeon_shared_info* shared = device->shared_info;
	uint32 w = shared->current_mode.virtual_width;
	uint32 h = shared->current_mode.virtual_height;
	uint32 pitch = shared->bytes_per_row;
	if (w == 0 || h == 0 || pitch < w * 4u || (pitch & 3u) != 0) {
		dprintf("radeon_hd: scanout refused mode %lu x %lu pitch %lu\n",
			(unsigned long)w, (unsigned long)h, (unsigned long)pitch);
		return B_ERROR;
	}
	uint64 picture = (uint64)pitch * h;
	uint64 mapped = (picture + 4095ull) & ~4095ull;
	/* The CPU sees the firmware picture through the PCI BAR. The GPU
	 * page tables add MC_VM_FB_OFFSET << 24 to an offset in that BAR.
	 * On the 5625U the BAR is 0xfce0000000 and the carveout is
	 * 0x810000000. Subtracting those from each other is not an offset. */
	uint64 bar = shared->vram_bar_phys;
	uint64 window = shared->vram_bar_bytes;
	uint64 phys = (uint64)shared->frame_buffer_phys;
	if (bar == 0 || window == 0 || phys < bar || (phys & 4095ull) != 0
		|| phys - bar > window || mapped > window - (phys - bar)) {
		dprintf("radeon_hd: scanout refused phys 0x%llx bar 0x%llx"
			" size 0x%llx pitch %lu mode %lu x %lu\n",
			(unsigned long long)phys, (unsigned long long)bar,
			(unsigned long long)window, (unsigned long)pitch,
			(unsigned long)w, (unsigned long)h);
		return B_ERROR;
	}
	*width = w;
	*height = h;
	*bytesPerRow = pitch;
	*format = (uint32)shared->current_mode.space;
	*vramOffset = phys - bar;
	*bytes = mapped;
	dprintf("radeon_hd: scanout bar+0x%llx %lu x %lu pitch %lu\n",
		(unsigned long long)(phys - bar), (unsigned long)w,
		(unsigned long)h, (unsigned long)pitch);
	return B_OK;
}
