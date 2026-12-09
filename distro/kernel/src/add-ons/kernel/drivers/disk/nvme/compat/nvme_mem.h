/*
 * Copyright 2019, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 */
#ifndef __NVME_MEMORY_H_
#define __NVME_MEMORY_H_

#include <OS.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DMA.h>
// SPDX-SnippetEnd


int nvme_mem_init();
void nvme_mem_cleanup();

void* nvme_mem_alloc_node(size_t size, size_t align,
	unsigned int node_id, phys_addr_t* paddr);
void* nvme_malloc_node(size_t size, size_t align,
	unsigned int node_id);

phys_addr_t nvme_mem_vtophys(void* vaddr);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/* R5: DMA memory for one controller (DMA.h, docs/KERNEL.md "DMA mapping and
 * the IOMMU"). Every area nvme_mem_alloc_node() makes is mapped for a
 * controller, and *paddr and nvme_mem_vtophys() give its device address.
 * libnvme does not say which controller it allocates for, so nvme_disk
 * names it around the calls that allocate (opening the controller, its
 * queues): nvme_dma_begin() ... nvme_dma_end(), one controller at a time.
 * nvme_mem_alloc_dma() names the controller itself. nvme_free() unmaps. */
void nvme_dma_begin(dma_device device);
void nvme_dma_end(void);
void* nvme_mem_alloc_dma(dma_device device, size_t size, size_t align,
	phys_addr_t* paddr);
// SPDX-SnippetEnd


#define NVME_VTOPHYS_ERROR	(~0ULL)

#define nvme_node_max()		(1)
#define NVME_NODE_MAX		(1)
#define nvme_node_id()		(0)


#endif /* __NVME_MEMORY_H_ */
