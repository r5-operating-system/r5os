/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _DMA_H
#define _DMA_H


/*!	DMA mapping for kernel drivers.

	A driver that lets a device read or write memory asks this module which
	address to give the device: "this memory, for this device". Without an
	IOMMU, or with the IOMMU in pass-through for that device, the answer is
	the physical address, exactly what get_memory_map() returns. With
	translation on for the device (request_translation(), opt-in by driver
	name), it is an address the IOMMU translates.
	When the transfer is done, the driver gives the address back.

	The calls are the same on every architecture and for every IOMMU vendor.
	get_memory_map() and get_memory_map_etc() stay as they are; map_buffer()
	is the same call with the device added, and a dma_segment has the same
	fields as a physical_entry. The flags are those of lock_memory():
	B_READ_DEVICE when the device writes the memory (a read from the
	device), none when it only reads it; B_DMA_IO may be passed along and
	changes nothing. The contract is in
	docs/KERNEL.md ("DMA mapping and the IOMMU") and the R5Book page
	"DMA for drivers". Calls are only ever added at the end of
	dma_module_info.
*/


#include <KernelExport.h>
#include <module.h>


#define B_DMA_MODULE_NAME	"generic/dma/v1"


struct device_node;

typedef struct dma_device_cookie* dma_device;


/* How the addresses of one device relate to physical addresses. */
enum {
	B_DMA_NO_IOMMU		= 0,	// no IOMMU in front of the device
	B_DMA_PASS_THROUGH	= 1,	// IOMMU on, device address = physical address
	B_DMA_TRANSLATED	= 2,	// the IOMMU translates the device's addresses
};

typedef struct dma_segment {
	generic_addr_t	address;	// the address to give the device
	generic_size_t	size;
} dma_segment;


typedef struct dma_device_info {
	uint32		size;			// sizeof(dma_device_info), set by the caller
	uint32		mode;			// B_DMA_NO_IOMMU, B_DMA_PASS_THROUGH, ...
	uint32		pci_domain;
	uint8		pci_bus;
	uint8		pci_device;
	uint8		pci_function;
	uint8		_reserved;
	char		iommu[B_OS_NAME_LENGTH];	// which IOMMU, "" without one
} dma_device_info;


typedef struct dma_module_info {
	module_info	info;

	// The DMA device for a PCI function. Put it with put_device().
	status_t	(*get_pci_device)(uint32 domain, uint8 bus, uint8 device,
					uint8 function, dma_device* _device);
	// The DMA device for a device manager node: the PCI function of the
	// node or of its nearest parent that is one. B_NAME_NOT_FOUND if there
	// is none.
	status_t	(*get_node_device)(struct device_node* node,
					dma_device* _device);
	void		(*put_device)(dma_device device);
	status_t	(*get_device_info)(dma_device device, dma_device_info* info);

	// get_memory_map_etc() for a device. The memory must be locked
	// (lock_memory_etc() with the same flags). On entry *_numEntries is the
	// number of entries in table, on return the number used. If they do
	// not fit, nothing stays mapped and the result is B_BUFFER_OVERFLOW.
	status_t	(*map_buffer)(dma_device device, team_id team,
					const void* address, size_t numBytes, uint32 flags,
					dma_segment* table, uint32* _numEntries);
	status_t	(*unmap_buffer)(dma_device device, const dma_segment* table,
					uint32 numEntries);

	// For memory whose physical address the driver already has (a
	// contiguous area, a page run, a bounce buffer).
	status_t	(*map_physical)(dma_device device, phys_addr_t physicalAddress,
					size_t size, uint32 flags, generic_addr_t* _deviceAddress);
	status_t	(*unmap_physical)(dma_device device,
					generic_addr_t deviceAddress, size_t size);

	// Added in round 2 (translation).

	// The caller promises that from now on every address this device gets
	// comes from map_buffer() or map_physical(), and is given back. Only
	// then may the IOMMU translate the device: if the kernel settings name
	// \a driverName on their "iommu_translate" line, the device moves from
	// pass-through to its own I/O page table. Call it before the first map
	// call. B_OK: the device is translated, or nothing asks for it and it
	// stays as it was (get_device_info() says which). An error: the
	// settings ask for translation and it could not be set up; the device
	// stays in pass-through and keeps working.
	// A translated device gets device addresses that keep the offset into
	// the page and are aligned to the size rounded up to a power of two
	// pages, below 2 GiB. The map and unmap calls then take a mutex and
	// wait for the IOMMU: not with interrupts disabled.
	status_t	(*request_translation)(dma_device device,
					const char* driverName);
} dma_module_info;


#endif	// _DMA_H
