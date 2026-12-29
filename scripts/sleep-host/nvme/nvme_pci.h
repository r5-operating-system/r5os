/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Stands in for libnvme/nvme_pci.h, which needs libpciaccess outside Haiku:
 * what nvme_ctrlr.c uses of it. nvme_wake_test.c has the functions.
 */
#ifndef __NVME_PCI_H__
#define __NVME_PCI_H__

#include "nvme_common.h"

#define NVME_PCI_VID_INTEL 0x8086

int nvme_pcicfg_read32(struct pci_device* device, uint32_t* value,
	uint32_t offset);
int nvme_pcicfg_write32(struct pci_device* device, uint32_t value,
	uint32_t offset);
int nvme_pcicfg_map_bar(void* device, unsigned int bar, bool readOnly,
	void** address);
int nvme_pcicfg_map_bar_write_combine(void* device, unsigned int bar,
	void** address);
int nvme_pcicfg_unmap_bar(void* device, unsigned int bar, void* address);
void nvme_pcicfg_get_bar_addr_len(void* device, unsigned int bar,
	uint64_t* address, uint64_t* size);

#endif	/* __NVME_PCI_H__ */
