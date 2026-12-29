/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Pages with a number and no memory behind them, for test-intel-gart.cpp. */
#ifndef INTEL_HOST_VM_PAGE_H
#define INTEL_HOST_VM_PAGE_H

#include "../intel_host.h"

#define B_HAIKU_PHYSICAL_BITS 64
#define PAGE_SHIFT 12
#define PAGE_STATE_WIRED 1
#define VM_PAGE_ALLOC_CLEAR 2
#define VM_PRIORITY_SYSTEM 1
#define DEBUG_PAGE_ACCESS_TRANSFER(page, thread)

struct vm_page {
	uint64	physical_page_number;
	bool	used;
};

struct physical_address_restrictions {
	phys_addr_t	low_address, high_address, alignment, boundary;
};

vm_page* vm_page_allocate_page_run(uint32 flags, uint64 count,
	const physical_address_restrictions* restrictions, int priority);
void vm_page_free(void*, vm_page* page);

#endif
