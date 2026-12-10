/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The interface between the DMA mapping layer (generic/dma/v1, <DMA.h>)
 * and one IOMMU vendor module (AMD-Vi now; Intel VT-d, the ARM SMMU and
 * the RISC-V IOMMU later). Private to the kernel: drivers use <DMA.h>.
 * docs/KERNEL.md, "DMA mapping and the IOMMU".
 */
#ifndef _KERNEL_R5_IOMMU_H
#define _KERNEL_R5_IOMMU_H


#include <module.h>


/* The kernel settings line that turns the IOMMU on while it is opt-in
 * (/boot/system/settings/kernel/drivers/kernel: "iommu true"; the boot
 * loader reads that file before the boot volume is mounted). The boot
 * menu item "Disable IOMMU" (B_SAFEMODE_DISABLE_IOMMU) always wins. */
#define R5_IOMMU_KERNEL_SETTING		"iommu"

/* Round 2 (opt-in): the drivers whose devices are translated, by driver
 * name, on top of "iommu true": "iommu_translate mt7922wifi". Only a DMA
 * path that maps every address through <DMA.h> asks for it
 * (request_translation()); today that is the FreeBSD compat bus_dma. */
#define R5_IOMMU_TRANSLATE_SETTING	"iommu_translate"

#define R5_IOMMU_AMD_VI_MODULE_NAME	"iommu/amd_vi/v1"


typedef struct r5_iommu_module_info {
	module_info	info;

	// Short name for the log and dma_device_info::iommu.
	const char*	name;

	// Finds the units in the firmware tables and turns them on, every
	// device in pass-through. B_ENTRY_NOT_FOUND if this vendor's IOMMU is
	// not there. On any other error every unit is off again.
	status_t	(*start)(void);
	// Turns every unit off (also done at shutdown by the module itself).
	void		(*stop)(void);
	// B_DMA_NO_IOMMU, B_DMA_PASS_THROUGH or B_DMA_TRANSLATED for one
	// requester.
	uint32		(*device_mode)(uint32 domain, uint8 bus, uint8 device,
					uint8 function);

	// Round 2, added at the end.

	// Moves one requester from pass-through to a domain of its own with an
	// empty I/O page table (plus the IVMD ranges the firmware gives it).
	// B_OK also when it already is translated. On an error it stays in
	// pass-through.
	status_t	(*translate_device)(uint32 domain, uint8 bus, uint8 device,
					uint8 function);
	// Maps physical memory for a translated requester; strict: the I/O TLB
	// is invalidated before the call returns. The device address keeps
	// the offset into the page, and the run is aligned to its size rounded
	// up to a power of two pages, so it crosses no boundary the physical
	// run did not cross. B_NOT_ALLOWED for a requester that is not
	// translated. Must not be called with interrupts disabled.
	status_t	(*map)(uint32 domain, uint8 bus, uint8 device, uint8 function,
					phys_addr_t physicalAddress, size_t size, uint32 flags,
					generic_addr_t* _deviceAddress);
	// Unmaps, invalidates and waits for the completion, then frees the
	// device address range.
	status_t	(*unmap)(uint32 domain, uint8 bus, uint8 device,
					uint8 function, generic_addr_t deviceAddress, size_t size);
} r5_iommu_module_info;


#endif	/* _KERNEL_R5_IOMMU_H */
