/*
 * Copyright 2006-2010, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 *		Clemens Zeidler, haiku@clemens-zeidler.de
 */
#ifndef RADEON_RD_PRIVATE_H
#define RADEON_RD_PRIVATE_H


#include <AGP.h>
#include <KernelExport.h>
#include <PCI.h>


#include "radeon_hd.h"
#include "lock.h"


// PCI Base Address Registers
#define PCI_BAR_FB      0

#define RADEON_BIOS8(adr, v) 	(adr[v])
#define RADEON_BIOS16(adr, v) 	((adr[v]) | (adr[(v) + 1] << 8))
#define RADEON_BIOS32(adr, v)	\
	((RADEON_BIOS16(adr, v) | RADEON_BIOS16(adr, v + 2) << 16))


struct radeon_info {
	int32			open_count;
	status_t		init_status;
	int32			id;
	pci_info*		pci;
	addr_t			registers;

	uint8*			atom_buffer;	// buffer for atombios

	area_id			registers_area;
	area_id			framebuffer_area;
	area_id			rom_area;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	area_id			doorbell_area;
	uint8*			doorbell;
	// Kernel view of the VRAM pool only. r5_gfx9_kernel_start creates it
	// when gfx9_ring and gfx9_kernel are on, and r5_gfx9_kernel_stop
	// deletes it. The cloneable framebuffer keeps the user bit.
	area_id			kernel_window_area;
	uint8*			kernel_window;
	/* Second window: the carveout at MC_VM_FB_OFFSET << 24.
	 * VMID 1 and later use it. The K sequence keeps kernel_window. */
	area_id			carveout_area;
	uint8*			carveout;
	uint64			carveout_base;
	uint64			carveout_bytes;
// SPDX-SnippetEnd

	struct radeon_shared_info* shared_info;
	area_id			shared_area;

	uint32			pciID;
	const char*		deviceName;
	uint16			chipsetID;
	const char*		chipsetName;
	uint32			chipsetFlags;
	uint8			dceMajor;
	uint8			dceMinor;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	uint8			displayClass;
	uint8			displayMajor;
	uint8			displayMinor;
	uint8			displayStepping;
	/* Filled once, when the PSP load reads the ucode headers. */
	uint32			fw_version[32];
	uint32			fw_feature[32];
	/* gfxhub aperture high + 1. From kSupportedDevices. */
	uint8			aperturePlus;
	/* R5 support level of the table row (r5_gpu_checks.h). */
	uint8			r5Level;
	/* MC_VM_FB_OFFSET of this device, read on first use (GPU performance
	 * round 1, K13); 0 until then. */
	uint32			r5FbOffset;
// SPDX-SnippetEnd
};


extern status_t radeon_hd_init(radeon_info& info);
extern void radeon_hd_uninit(radeon_info& info);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kVramPoolClaim = 1u << 0;
static const uint32 kVramPoolKeepTables = 1u << 1;
static const uint32 kVramPoolKernel = 1u << 2;

extern void radeon_vram_pool_init();
extern void radeon_vram_pool_uninit();
extern status_t radeon_vram_pool_alloc(radeon_info& info, uint64 bytes,
	uint64 alignment, uint32 flags, uint64* _offset);
extern "C" void r5_gpu_amd_detach();
extern "C" void r5_gpu_amd_attach(radeon_info& info);
// SPDX-SnippetEnd


#endif  /* RADEON_RD_PRIVATE_H */
