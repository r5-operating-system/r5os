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
 * (/boot/system/settings/kernel/drivers/kernel: "iommu true"). The boot
 * menu item "Disable IOMMU" (B_SAFEMODE_DISABLE_IOMMU) always wins. */
#define R5_IOMMU_KERNEL_SETTING		"iommu"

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
} r5_iommu_module_info;


#endif	/* _KERNEL_R5_IOMMU_H */
