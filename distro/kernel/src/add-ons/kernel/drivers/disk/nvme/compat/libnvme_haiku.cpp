/*
 * Copyright 2019-2022, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 // SPDX-SnippetBegin
 // SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
 // SPDX-License-Identifier: MIT
 *
 * R5 changes (DMA memory through the DMA layer, DMA.h) are marked with
 * SPDX-Snippet tags, copyright 2026 R5 Operating System Contributors, MIT.
 // SPDX-SnippetEnd
 */

#include <debug.h>
#include <kernel/vm/vm.h>
#include <PCI.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <bus/PCI.h>
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <new>

#include <DMA.h>
#include <lock.h>
#include <util/AutoLock.h>
// SPDX-SnippetEnd

extern "C" {
#include "nvme.h"
#include "nvme_log.h"
#include "nvme_mem.h"
#include "nvme_pci.h"
}


// #pragma mark - memory


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	One area of DMA memory: the controller it is mapped for (NULL: none,
	physical addresses) and the device address of its first byte.
*/
struct nvme_dma_area {
	nvme_dma_area*	next;
	area_id			area;
	addr_t			base;
	size_t			size;
	dma_device		device;
	generic_addr_t	device_address;
};


static dma_module_info* sDMA = NULL;
static mutex sDMAAreasLock = MUTEX_INITIALIZER("nvme dma areas");
static nvme_dma_area* sDMAAreas = NULL;

// nvme_dma_begin() ... nvme_dma_end(): the controller libnvme allocates for.
static mutex sDMAWindowLock = MUTEX_INITIALIZER("nvme dma window");
static dma_device sDMAWindowDevice = NULL;
static thread_id sDMAWindowThread = -1;
// A controller was translated: memory that is not one of the areas here
// gets no physical address any more, it would fault.
static bool sDMATranslated = false;
// SPDX-SnippetEnd


int
nvme_mem_init()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Without the DMA layer every address stays physical, as before.
	if (sDMA == NULL
		&& get_module(B_DMA_MODULE_NAME, (module_info**)&sDMA) != B_OK) {
		sDMA = NULL;
	}
	// SPDX-SnippetEnd
	return 0;
}


void
nvme_mem_cleanup()
{
	/* nothing to do */
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
nvme_dma_begin(dma_device device)
{
	mutex_lock(&sDMAWindowLock);
	sDMAWindowDevice = device;
	sDMAWindowThread = find_thread(NULL);

	dma_device_info info;
	info.size = sizeof(info);
	if (device != NULL && sDMA != NULL
		&& sDMA->get_device_info(device, &info) == B_OK
		&& info.mode == B_DMA_TRANSLATED) {
		sDMATranslated = true;
	}
}


void
nvme_dma_end(void)
{
	sDMAWindowDevice = NULL;
	sDMAWindowThread = -1;
	mutex_unlock(&sDMAWindowLock);
}
// SPDX-SnippetEnd


void*
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
nvme_mem_alloc_dma(dma_device device, size_t size, size_t align,
// SPDX-SnippetEnd
	phys_addr_t* paddr)
{
	size = ROUNDUP(size, B_PAGE_SIZE);

	virtual_address_restrictions virtualRestrictions = {};

	physical_address_restrictions physicalRestrictions = {};
	physicalRestrictions.alignment = align;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	nvme_dma_area* dmaArea = new(std::nothrow) nvme_dma_area;
	if (dmaArea == NULL)
		return NULL;
	// SPDX-SnippetEnd

	void* address;
	area_id area = create_area_etc(B_SYSTEM_TEAM, "nvme physical buffer",
		size, B_CONTIGUOUS, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA,
		0, 0, &virtualRestrictions, &physicalRestrictions, &address);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (area < 0) {
		delete dmaArea;
		return NULL;
	}

	physical_entry entry;
	status_t status = get_memory_map(address, size, &entry, 1);
	generic_addr_t deviceAddress = entry.address;
	if (status == B_OK && device != NULL && sDMA != NULL) {
		// The controller reads and writes it: queues, completions, PRP
		// lists, identify data.
		status = sDMA->map_physical(device, entry.address, size,
			B_DMA_IO | B_READ_DEVICE, &deviceAddress);
	}
	if (status != B_OK) {
		dprintf("nvme: cannot map %" B_PRIuSIZE " bytes of DMA memory: %s\n",
			size, strerror(status));
		delete_area(area);
		delete dmaArea;
	// SPDX-SnippetEnd
		return NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	}

	dmaArea->area = area;
	dmaArea->base = (addr_t)address;
	dmaArea->size = size;
	dmaArea->device = sDMA != NULL ? device : NULL;
	dmaArea->device_address = deviceAddress;

	MutexLocker locker(sDMAAreasLock);
	dmaArea->next = sDMAAreas;
	sDMAAreas = dmaArea;
	locker.Unlock();
	// SPDX-SnippetEnd

	if (paddr != NULL)
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		*paddr = deviceAddress;
		// SPDX-SnippetEnd
	return address;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void*
nvme_mem_alloc_node(size_t size, size_t align, unsigned int node_id,
	phys_addr_t* paddr)
{
	// For the controller nvme_disk named, if this is its thread.
	dma_device device = NULL;
	if (sDMAWindowThread == find_thread(NULL))
		device = sDMAWindowDevice;
	else if (sDMATranslated) {
		dprintf("nvme: DMA memory allocated outside nvme_dma_begin(); "
			"physical addresses\n");
	}
	return nvme_mem_alloc_dma(device, size, align, paddr);
}
// SPDX-SnippetEnd


void*
nvme_malloc_node(size_t size, size_t align, unsigned int node_id)
{
	return nvme_mem_alloc_node(size, align, node_id, NULL);
}


void
nvme_free(void* addr)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Unmapped before the area goes: the controller is done with it.
	area_id area = area_for(addr);

	MutexLocker locker(sDMAAreasLock);
	nvme_dma_area* dmaArea = NULL;
	for (nvme_dma_area** link = &sDMAAreas; *link != NULL;
			link = &(*link)->next) {
		if ((*link)->area == area) {
			dmaArea = *link;
			*link = dmaArea->next;
			break;
		}
	}
	locker.Unlock();

	if (dmaArea != NULL) {
		if (dmaArea->device != NULL) {
			sDMA->unmap_physical(dmaArea->device, dmaArea->device_address,
				dmaArea->size);
		}
		delete dmaArea;
	}
	delete_area(area);
	// SPDX-SnippetEnd
}


phys_addr_t
nvme_mem_vtophys(void* vaddr)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// DMA memory: the device address of the controller it is mapped for.
	MutexLocker locker(sDMAAreasLock);
	for (nvme_dma_area* dmaArea = sDMAAreas; dmaArea != NULL;
			dmaArea = dmaArea->next) {
		if ((addr_t)vaddr >= dmaArea->base
			&& (addr_t)vaddr - dmaArea->base < dmaArea->size) {
			return dmaArea->device_address + ((addr_t)vaddr - dmaArea->base);
		}
	}
	locker.Unlock();

	if (sDMATranslated) {
		// Any other memory would reach the device by its physical address.
		dprintf("nvme: %p is not DMA memory; refused\n", vaddr);
		return NVME_VTOPHYS_ERROR;
	}
	// SPDX-SnippetEnd

	physical_entry entry;
	status_t status = get_memory_map((void*)vaddr, 1, &entry, 1);
	if (status != B_OK) {
		panic("nvme: get_memory_map failed for %p: %s\n",
			(void*)vaddr, strerror(status));
		return NVME_VTOPHYS_ERROR;
	}

	return entry.address;
}


// #pragma mark - PCI


int
nvme_pci_init()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Nothing to get: nvme_disk hands over the module and the cookie of its
	// parent node (struct pci_device). A write through the old PCI module
	// counts as one of an old-style driver, and the computer then stays awake.
	return 0;
	// SPDX-SnippetEnd
}


int
nvme_pcicfg_read32(struct pci_device* dev, uint32_t* value, uint32_t offset)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	pci_device_module_info* pci = (pci_device_module_info*)dev->pci_module;
	*value = pci->read_pci_config((pci_device*)dev->pci_cookie, offset,
		sizeof(*value));
	// SPDX-SnippetEnd
	return 0;
}


int
nvme_pcicfg_write32(struct pci_device* dev, uint32_t value, uint32_t offset)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	pci_device_module_info* pci = (pci_device_module_info*)dev->pci_module;
	pci->write_pci_config((pci_device*)dev->pci_cookie, offset, sizeof(value),
		value);
	// SPDX-SnippetEnd
	return 0;
}


void
nvme_pcicfg_get_bar_addr_len(void* devhandle, unsigned int bar,
	uint64_t* _addr, uint64_t* _size)
{
	struct pci_device* dev = (struct pci_device*)devhandle;
	pci_info* info = (pci_info*)dev->pci_info;

	uint64 addr = info->u.h0.base_registers[bar];
	uint64 size = info->u.h0.base_register_sizes[bar];
	if ((info->u.h0.base_register_flags[bar] & PCI_address_type) == PCI_address_type_64) {
		addr |= (uint64)info->u.h0.base_registers[bar + 1] << 32;
		size |= (uint64)info->u.h0.base_register_sizes[bar + 1] << 32;
	}

	*_addr = addr;
	*_size = size;
}


int
nvme_pcicfg_map_bar(void* devhandle, unsigned int bar, bool read_only,
	void** mapped_addr)
{
	uint64 addr, size;
	nvme_pcicfg_get_bar_addr_len(devhandle, bar, &addr, &size);

	area_id area = map_physical_memory("nvme mapped bar", (phys_addr_t)addr, (size_t)size,
		B_ANY_KERNEL_ADDRESS, B_KERNEL_READ_AREA | (read_only ? 0 : B_KERNEL_WRITE_AREA),
		mapped_addr);
	if (area < B_OK)
		return area;

	return 0;
}


int
nvme_pcicfg_map_bar_write_combine(void* devhandle, unsigned int bar,
	void** mapped_addr)
{
	status_t status = nvme_pcicfg_map_bar(devhandle, bar, false, mapped_addr);
	if (status != 0)
		return status;

	// Turn on write combining for the area
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The physical address of the register BAR, not a DMA address.
	physical_entry entry;
	status = get_memory_map(*mapped_addr, 1, &entry, 1);
	if (status == B_OK) {
		status = vm_set_area_memory_type(area_for(*mapped_addr),
			entry.address, B_WRITE_COMBINING_MEMORY);
	}
	// SPDX-SnippetEnd
	if (status != 0)
		nvme_pcicfg_unmap_bar(devhandle, bar, *mapped_addr);
	return status;
}


int
nvme_pcicfg_unmap_bar(void* devhandle, unsigned int bar, void* addr)
{
	return delete_area(area_for(addr));
}


// #pragma mark - logging


void
nvme_log(enum nvme_log_level level, const char *format, ...)
{
	va_list ap;

	va_start(ap, format);
	nvme_vlog(level, format, ap);
	va_end(ap);
}


void
nvme_vlog(enum nvme_log_level level, const char *format, va_list ap)
{
	dvprintf(format, ap);
}
