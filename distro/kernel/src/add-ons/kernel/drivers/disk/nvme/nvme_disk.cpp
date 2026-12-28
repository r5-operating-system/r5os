/*
 * Copyright 2019-2022, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 */


#include <stdio.h>
#include <stdlib.h>

#include <algorithm>
#include <condition_variable.h>
#include <AutoDeleter.h>
#include <kernel.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ACPI.h>
#include <r5_sleep.h>
#include <r5_sleep_gate.h>
#include "r5_nvme_sleep.h"
// SPDX-SnippetEnd
#include <smp.h>
#include <thread.h>
#include <util/AutoLock.h>

#include <fs/devfs.h>
#include <bus/PCI.h>
#include <vm/vm.h>

#include "IORequest.h"
#include "IOScheduler.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DMA.h>
// SPDX-SnippetEnd

extern "C" {
#include <libnvme/nvme.h>
#include <libnvme/nvme_internal.h>
}


//#define TRACE_NVME_DISK
#ifdef TRACE_NVME_DISK
#	define TRACE(x...) dprintf("nvme_disk: " x)
#else
#	define TRACE(x...) ;
#endif
#define TRACE_ALWAYS(x...)	dprintf("nvme_disk: " x)
#define TRACE_ERROR(x...)	dprintf("\33[33mnvme_disk:\33[0m " x)
#define CALLED() 			TRACE("CALLED %s\n", __PRETTY_FUNCTION__)


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*
 * The R5 changes in this file are the SPDX snippets, copyright 2026 R5
 * Operating System Contributors, MIT. The Haiku copyright and the license
 * above still cover the original work. The interrupt handler wakes only the
 * threads that wait on a queue with a new completion (docs/KERNEL.md,
 * "NVMe completions").
 */
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The NVMe drive icon (owner, 20 Dec 2026): an M.2 drive under a heat
// spreader, in place of Haiku's hard disk.
// Written by scripts/generate-nvme-icon.py; do not edit the bytes by
// hand.
static const uint8 kDriveIcon[] = {
	0x6e, 0x63, 0x69, 0x66, 0x09, 0x01, 0x00, 0x00, 0x00, 0x68, 0x03, 0x00,
	0x00, 0x00, 0x03, 0x10, 0x46, 0x26, 0x02, 0x00, 0x06, 0x02, 0x00, 0x00,
	0x00, 0x3c, 0x80, 0xe9, 0xbc, 0x80, 0xe9, 0x00, 0x00, 0x00, 0x4a, 0x00,
	0x00, 0x4a, 0x49, 0x24, 0x00, 0x3c, 0x96, 0x5a, 0xff, 0x18, 0x60, 0x36,
	0x03, 0xde, 0xb0, 0x3c, 0x03, 0xc8, 0xce, 0xd8, 0x03, 0x76, 0x7e, 0x8c,
	0x02, 0x00, 0x06, 0x02, 0x00, 0x00, 0x00, 0x3c, 0x04, 0x53, 0xbc, 0x04,
	0x53, 0x00, 0x00, 0x00, 0x4a, 0x00, 0x00, 0x4a, 0x0a, 0xa1, 0x00, 0xec,
	0xf0, 0xf6, 0xff, 0x96, 0xa0, 0xae, 0x03, 0x82, 0x8c, 0x9c, 0x1d, 0x0a,
	0x05, 0xb5, 0x03, 0xc7, 0x5e, 0xb5, 0x6f, 0xc6, 0xf2, 0xc2, 0x40, 0xba,
	0x1f, 0xc9, 0xea, 0xbd, 0xf5, 0xbc, 0xac, 0xcb, 0x32, 0x0a, 0x06, 0xb4,
	0xa3, 0xc5, 0xa8, 0xc1, 0xac, 0xb8, 0x9f, 0xc9, 0xc1, 0xbc, 0xa9, 0xc9,
	0xc1, 0xbe, 0x71, 0xbc, 0xb7, 0xcb, 0x79, 0xb4, 0xa3, 0xc7, 0x6f, 0x0a,
	0x04, 0x38, 0x5b, 0xb5, 0x6f, 0xc6, 0xf2, 0xb5, 0x6f, 0xc5, 0xfd, 0x38,
	0xc9, 0x8d, 0x0a, 0x04, 0x38, 0x5b, 0xc8, 0xf5, 0xbe, 0x1c, 0xc8, 0xf5,
	0xbd, 0x27, 0x38, 0xc9, 0x8d, 0x0a, 0x04, 0x38, 0xc9, 0x8d, 0xb5, 0x6f,
	0xc5, 0xfd, 0xc1, 0xd4, 0xb9, 0x97, 0xc8, 0xf5, 0xbd, 0x27, 0x0a, 0x04,
	0xbc, 0x67, 0xc9, 0x63, 0xbc, 0x22, 0xc9, 0x40, 0xbd, 0x35, 0xc8, 0x2f,
	0xbd, 0x79, 0xc8, 0x51, 0x0a, 0x04, 0xbb, 0xf0, 0xc9, 0x28, 0xbb, 0xac,
	0xc9, 0x05, 0xbc, 0xbe, 0xc7, 0xf4, 0xbd, 0x03, 0xc8, 0x15, 0x0a, 0x04,
	0xbb, 0x7a, 0xc8, 0xed, 0xbb, 0x36, 0xc8, 0xca, 0xbc, 0x48, 0xc7, 0xb9,
	0xbc, 0x8c, 0xc7, 0xda, 0x0a, 0x04, 0xbb, 0x04, 0xc8, 0xb1, 0xba, 0xbf,
	0xc8, 0x8f, 0xbb, 0xd1, 0xc7, 0x7c, 0xbc, 0x15, 0xc7, 0x9f, 0x0a, 0x04,
	0xba, 0x16, 0xc8, 0x3a, 0xb9, 0xd2, 0xc8, 0x18, 0xba, 0xe4, 0xc7, 0x06,
	0xbb, 0x28, 0xc7, 0x29, 0x0a, 0x04, 0xb9, 0xa0, 0xc7, 0xff, 0xb9, 0x5b,
	0xc7, 0xdd, 0xba, 0x6d, 0xc6, 0xcb, 0xba, 0xb2, 0xc6, 0xed, 0x0a, 0x04,
	0xb9, 0x29, 0xc7, 0xc4, 0xb8, 0xe4, 0xc7, 0xa2, 0xb9, 0xf6, 0xc6, 0x90,
	0xba, 0x3b, 0xc6, 0xb1, 0x0a, 0x04, 0xb8, 0xb2, 0xc7, 0x89, 0xb8, 0x6e,
	0xc7, 0x66, 0xb9, 0x80, 0xc6, 0x55, 0xb9, 0xc4, 0xc6, 0x76, 0x0a, 0x04,
	0xb8, 0x3c, 0xc7, 0x4d, 0xb7, 0xf7, 0xc7, 0x2b, 0xb9, 0x0a, 0xc6, 0x19,
	0xb9, 0x4e, 0xc6, 0x3b, 0x0a, 0x04, 0xb7, 0xc5, 0xc7, 0x12, 0xb7, 0x81,
	0xc6, 0xf0, 0xb8, 0x92, 0xc5, 0xdd, 0xb8, 0xd7, 0xc6, 0x00, 0x0a, 0x04,
	0xb7, 0x4e, 0xc6, 0xd7, 0xb7, 0x0a, 0xc6, 0xb4, 0xb8, 0x1c, 0xc5, 0xa2,
	0xb8, 0x61, 0xc5, 0xc5, 0x0a, 0x04, 0xb6, 0xd8, 0xc6, 0x9b, 0xb6, 0x93,
	0xc6, 0x79, 0xb7, 0xa6, 0xc5, 0x67, 0xb7, 0xea, 0xc5, 0x8a, 0x0a, 0x04,
	0xb6, 0x61, 0xc6, 0x60, 0xb6, 0x1d, 0xc6, 0x3e, 0xb7, 0x30, 0xc5, 0x2c,
	0xb7, 0x74, 0xc5, 0x4e, 0x0a, 0x04, 0xb5, 0xeb, 0xc6, 0x25, 0xb5, 0xa7,
	0xc6, 0x03, 0xb6, 0xb8, 0xc4, 0xf1, 0xb6, 0xfd, 0xc5, 0x12, 0x0a, 0x04,
	0xba, 0xc8, 0xc8, 0xa8, 0xba, 0x48, 0xc8, 0x69, 0xbb, 0x2f, 0xc7, 0x82,
	0xbb, 0xae, 0xc7, 0xc2, 0x0a, 0x0d, 0xc4, 0x9c, 0xba, 0xfb, 0xc4, 0x7a,
	0xbb, 0x27, 0xc4, 0x68, 0xbb, 0x57, 0xc4, 0x67, 0xbb, 0x88, 0xc4, 0x77,
	0xbb, 0xb6, 0xc4, 0x98, 0xbb, 0xde, 0xc4, 0xc6, 0xbb, 0xfe, 0xc5, 0x00,
	0xbc, 0x12, 0xc5, 0x40, 0xbc, 0x1a, 0xc5, 0x82, 0xbc, 0x16, 0xc5, 0xc3,
	0xbc, 0x06, 0xc5, 0xfe, 0xbb, 0xe9, 0xc6, 0x2e, 0x36, 0x0a, 0x06, 0xb7,
	0x03, 0xc3, 0x00, 0xc0, 0xe8, 0xb9, 0x19, 0xc7, 0xf2, 0xbc, 0x9e, 0xc7,
	0xf2, 0xbe, 0x4d, 0xbe, 0x0b, 0xc8, 0x34, 0xb7, 0x03, 0xc4, 0xaf, 0x0a,
	0x04, 0xbd, 0xf8, 0x54, 0xb7, 0x69, 0xc4, 0x70, 0xb7, 0x69, 0xc3, 0x2a,
	0xbd, 0xf8, 0xc6, 0x71, 0x0a, 0x04, 0xbd, 0xf8, 0x54, 0xc7, 0x8c, 0xbe,
	0x23, 0xc7, 0x8c, 0xbc, 0xdd, 0xbd, 0xf8, 0xc6, 0x71, 0x0a, 0x04, 0xbd,
	0xf8, 0xc6, 0x71, 0xb7, 0x69, 0xc3, 0x2a, 0xc0, 0xfd, 0xb9, 0x96, 0xc7,
	0x8c, 0xbc, 0xdd, 0x0a, 0x04, 0xbd, 0x10, 0xc5, 0x91, 0xbc, 0xd0, 0xc5,
	0x71, 0xc5, 0xd4, 0xbc, 0x6d, 0xc6, 0x13, 0xbc, 0x8d, 0x0a, 0x04, 0xbb,
	0xbf, 0xc4, 0xe9, 0xbb, 0x80, 0xc4, 0xc9, 0xc4, 0x84, 0xbb, 0xc6, 0xc4,
	0xc4, 0xbb, 0xe5, 0x0a, 0x04, 0xba, 0x70, 0xc4, 0x41, 0xba, 0x31, 0x4b,
	0xc3, 0x34, 0xbb, 0x1d, 0xc3, 0x74, 0xbb, 0x3d, 0x0a, 0x04, 0xb9, 0x20,
	0xc3, 0x9a, 0xb8, 0xe1, 0xc3, 0x79, 0xc1, 0xe4, 0xba, 0x76, 0xc2, 0x25,
	0xba, 0x96, 0x1d, 0x0a, 0x00, 0x01, 0x00, 0x00, 0x0a, 0x01, 0x01, 0x01,
	0x00, 0x0a, 0x02, 0x01, 0x02, 0x00, 0x0a, 0x02, 0x01, 0x03, 0x00, 0x0a,
	0x03, 0x01, 0x04, 0x00, 0x0a, 0x04, 0x01, 0x05, 0x00, 0x0a, 0x04, 0x01,
	0x06, 0x00, 0x0a, 0x04, 0x01, 0x07, 0x00, 0x0a, 0x04, 0x01, 0x08, 0x00,
	0x0a, 0x04, 0x01, 0x09, 0x00, 0x0a, 0x04, 0x01, 0x0a, 0x00, 0x0a, 0x04,
	0x01, 0x0b, 0x00, 0x0a, 0x04, 0x01, 0x0c, 0x00, 0x0a, 0x04, 0x01, 0x0d,
	0x00, 0x0a, 0x04, 0x01, 0x0e, 0x00, 0x0a, 0x04, 0x01, 0x0f, 0x00, 0x0a,
	0x04, 0x01, 0x10, 0x00, 0x0a, 0x04, 0x01, 0x11, 0x00, 0x0a, 0x04, 0x01,
	0x12, 0x00, 0x0a, 0x02, 0x01, 0x13, 0x00, 0x0a, 0x02, 0x01, 0x14, 0x00,
	0x0a, 0x01, 0x01, 0x15, 0x00, 0x0a, 0x05, 0x01, 0x16, 0x00, 0x0a, 0x06,
	0x01, 0x17, 0x00, 0x0a, 0x07, 0x01, 0x18, 0x00, 0x0a, 0x08, 0x01, 0x19,
	0x00, 0x0a, 0x08, 0x01, 0x1a, 0x00, 0x0a, 0x08, 0x01, 0x1b, 0x00, 0x0a,
	0x08, 0x01, 0x1c, 0x00
};
// SPDX-SnippetEnd


#define NVME_DISK_DRIVER_MODULE_NAME 	"drivers/disk/nvme_disk/driver_v1"
#define NVME_DISK_DEVICE_MODULE_NAME 	"drivers/disk/nvme_disk/device_v1"
#define NVME_DISK_DEVICE_ID_GENERATOR	"nvme_disk/device_id"

#define NVME_MAX_QPAIRS					(16)


static device_manager_info* sDeviceManager;


struct NVMeRequestOwner : IORequestOwner {
	IORequestList requests_queue;
	NVMeRequestOwner* hash_link;

	void Dump() const {}
};

struct RequestOwnerHashDefinition {
	typedef thread_id KeyType;
	typedef NVMeRequestOwner ValueType;

	size_t HashKey(thread_id key) const			{ return key; }
	size_t Hash(const ValueType* value) const	{ return value->thread; }
	bool Compare(thread_id key, const ValueType* value) const
		{ return value->thread == key; }
	ValueType*& GetLink(ValueType* value) const
		{ return value->hash_link; }
};

typedef BOpenHashTable<RequestOwnerHashDefinition, false> RequestOwnerHashTable;


typedef struct {
	device_node*			node;
	pci_info				info;

	struct nvme_ctrlr*		ctrlr;

	struct nvme_ns*			ns;
	uint64					capacity;
	uint32					block_size;
	uint32					max_io_blocks;
	status_t				media_status;

	DMAResource				dma_resource;
	sem_id					dma_buffers_sem;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The DMA layer (DMA.h): the controller's device. Translated, every
	// address it gets is a device address: DMA memory of libnvme
	// (nvme_mem.h), mapped vecs here, DMABuffer::DeviceVecs().
	dma_module_info*		dma;
	dma_device				dmaDevice;
	bool					dma_translated;

	// 32 entries for the power states, which the controller reads. Kept: on
	// the wake after a sleep no memory can be allocated.
	uint64*					power_table;
	// SPDX-SnippetEnd

	RequestOwnerHashTable	request_owners;
	mutex					request_owners_lock;

	rw_lock					rounded_write_lock;

	int32					polling;

	struct qpair_info {
		struct nvme_qpair*	qpair;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: the threads waiting on this queue; was one variable for all
		ConditionVariable	interrupt;
		// SPDX-SnippetEnd
	}						qpairs[NVME_MAX_QPAIRS];
	uint32					qpair_count;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	R5SleepGate				sleep_gate;
		// around every command. No other lock is taken inside.
	// SPDX-SnippetEnd
} nvme_disk_driver_info;
typedef nvme_disk_driver_info::qpair_info qpair_info;


typedef struct {
	nvme_disk_driver_info*		info;
} nvme_disk_handle;


static status_t
get_geometry(nvme_disk_handle* handle, device_geometry* geometry)
{
	nvme_disk_driver_info* info = handle->info;

	devfs_compute_geometry_size(geometry, info->capacity, info->block_size);
	geometry->bytes_per_physical_sector = info->block_size;

	geometry->device_type = B_DISK;
	geometry->removable = false;

	geometry->read_only = false;
	geometry->write_once = false;

	TRACE("get_geometry(): %" B_PRId32 ", %" B_PRId32 ", %" B_PRId32 ", %" B_PRId32 ", %d, %d, %d, %d\n",
		geometry->bytes_per_sector, geometry->sectors_per_track,
		geometry->cylinder_count, geometry->head_count, geometry->device_type,
		geometry->removable, geometry->read_only, geometry->write_once);

	return B_OK;
}


static void
nvme_disk_set_capacity(nvme_disk_driver_info* info, uint64 capacity,
	uint32 blockSize)
{
	TRACE("set_capacity(device = %p, capacity = %" B_PRIu64 ", blockSize = %" B_PRIu32 ")\n",
		info, capacity, blockSize);

	info->capacity = capacity;
	info->block_size = blockSize;
}


//	#pragma mark - device module API


static int32 nvme_interrupt_handler(void* _info);


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The controller's device in the DMA layer, and translation if the kernel
	settings name nvme_disk on their "iommu_translate" line. Without the
	layer, or when the node names no PCI function, every address stays
	physical. An error from request_translation() leaves the controller in
	pass-through, still working.
*/
static status_t
nvme_disk_start_dma(nvme_disk_driver_info* info)
{
	if (get_module(B_DMA_MODULE_NAME, (module_info**)&info->dma) != B_OK) {
		info->dma = NULL;
		return B_OK;
	}
	if (info->dma->get_node_device(info->node, &info->dmaDevice) != B_OK) {
		info->dmaDevice = NULL;
		put_module(B_DMA_MODULE_NAME);
		info->dma = NULL;
		return B_OK;
	}

	info->dma->request_translation(info->dmaDevice, "nvme_disk");

	dma_device_info dmaInfo;
	dmaInfo.size = sizeof(dmaInfo);
	if (info->dma->get_device_info(info->dmaDevice, &dmaInfo) == B_OK) {
		info->dma_translated = dmaInfo.mode == B_DMA_TRANSLATED;
		TRACE_ALWAYS("DMA device %02x:%02x.%x, %s\n", dmaInfo.pci_bus,
			dmaInfo.pci_device, dmaInfo.pci_function,
			dmaInfo.mode == B_DMA_TRANSLATED ? "translated"
				: dmaInfo.mode == B_DMA_PASS_THROUGH ? "pass-through"
				: "no IOMMU");
	}
	return B_OK;
}


//! After nvme_ctrlr_close(): every DMA area is given back.
static void
nvme_disk_stop_dma(nvme_disk_driver_info* info)
{
	if (info->dma == NULL)
		return;
	if (info->dmaDevice != NULL)
		info->dma->put_device(info->dmaDevice);
	info->dmaDevice = NULL;
	info->dma_translated = false;
	put_module(B_DMA_MODULE_NAME);
	info->dma = NULL;
}


/*!	While it exists, the DMA memory libnvme allocates in this thread is
	mapped for this controller (nvme_dma_begin(), nvme_mem.h).
*/
class NVMeDMAWindow {
public:
	NVMeDMAWindow(nvme_disk_driver_info* info)
		:
		fOpen(true)
	{
		nvme_dma_begin(info->dmaDevice);
	}

	~NVMeDMAWindow()
	{
		End();
	}

	void End()
	{
		if (fOpen)
			nvme_dma_end();
		fOpen = false;
	}

private:
	bool	fOpen;
};


/*!	A translated controller gets device addresses: maps \a count physical
	entries into \a deviceVecs. On an error nothing stays mapped.
*/
static status_t
nvme_disk_map_vecs(nvme_disk_driver_info* info, const physical_entry* vecs,
	int32 count, bool write, physical_entry* deviceVecs)
{
	// A write only lets the controller read the memory.
	uint32 flags = B_DMA_IO | (write ? 0 : B_READ_DEVICE);
	for (int32 i = 0; i < count; i++) {
		generic_addr_t address;
		status_t status = info->dma->map_physical(info->dmaDevice,
			vecs[i].address, vecs[i].size, flags, &address);
		if (status != B_OK) {
			for (int32 j = 0; j < i; j++) {
				info->dma->unmap_physical(info->dmaDevice,
					deviceVecs[j].address, deviceVecs[j].size);
			}
			return status;
		}
		deviceVecs[i].address = address;
		deviceVecs[i].size = vecs[i].size;
	}
	return B_OK;
}


//! Gives back what nvme_disk_map_vecs() mapped, once the I/O is done.
static void
nvme_disk_unmap_vecs(nvme_disk_driver_info* info,
	const physical_entry* deviceVecs, int32 count)
{
	for (int32 i = 0; i < count; i++) {
		info->dma->unmap_physical(info->dmaDevice, deviceVecs[i].address,
			deviceVecs[i].size);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
//!	Closes the controller, and then frees what it read.
static void
nvme_disk_close_controller(nvme_disk_driver_info* info)
{
	nvme_ctrlr_close(info->ctrlr);
	if (info->power_table != NULL)
		nvme_free(info->power_table);
	info->power_table = NULL;
}


/*!	Sets the features a controller forgets when it is reset: at the start and
	after a sleep. Was part of nvme_disk_init_device() in Haiku.
*/
static status_t
nvme_disk_configure_features(nvme_disk_driver_info* info)
{
	if (info->ctrlr->feature_supported[NVME_FEAT_INTERRUPT_COALESCING]) {
		uint32 microseconds = 16, threshold = 32;
		nvme_ctrlr_set_feature(info->ctrlr, false, NVME_FEAT_INTERRUPT_COALESCING,
			((microseconds / 100) << 8) | threshold, 0, 0, 0, 0, NULL, 0, NULL);
	}

	if (info->ctrlr->feature_supported[NVME_FEAT_AUTONOMOUS_POWER_STATE_TRANSITION]) {
		// dump power states
		struct nvme_ctrlr_data& cdata = info->ctrlr->cdata;
		if (cdata.npss > 0 && cdata.npss < 31) {
			TRACE_ALWAYS("\tpower states: %u\n", cdata.npss);
			for (uint8 i = 0; i <= cdata.npss; i++) {
				struct nvme_power_state	psd;
				memcpy(&psd, &cdata.psd[i], sizeof(struct nvme_power_state));
				TRACE_ALWAYS("\tps %u: mp:%fW %soperational enlat:%u exlat:%u rrt:%u rrl:%u\n",
					i, psd.mp / (psd.mxps == 0 ? 100.0 : 10000.0),
					psd.nops ? "non-" : "", psd.enlat, psd.exlat, psd.rrt, psd.rrl);
				TRACE_ALWAYS("\trwt:%u rwl:%u idlp:%fW actp:%fW apw:%u\n", psd.rwt, psd.rwl,
					psd.idlp / (psd.ips == 2 ? 100.0 : (psd.ips == 1 ? 10000.0 : 1.0)),
					psd.actp / (psd.aps == 2 ? 100.0 : (psd.aps == 1 ? 10000.0 : 1.0)),
					psd.apw);
			}

			uint32_t tableSize = 32 * sizeof(uint64);
			// R5: the controller reads the table: DMA memory, not the heap.
			if (info->power_table == NULL) {
				info->power_table = (uint64*)nvme_mem_alloc_dma(
					info->dmaDevice, tableSize, 0, NULL);
			}
			uint64* table = info->power_table;
			if (table == NULL)
				return B_NO_MEMORY;
			memset(table, 0, tableSize);

			// configure apst: the table is filled with two differents states which matches
			// the behavior of the Linux driver, itself inspired by Intel/Windows drivers.
			// a first state with a low latency power state and a second state with a higher
			// latency power state. the feature is activated if at least one state is found.
			uint64 target = 0;
			bool firstStateSet = false;
			bool secondStateSet = false;
			for (uint8 i = cdata.npss; i > 0; i--) {
				struct nvme_power_state	psd;
				memcpy(&psd, &cdata.psd[i], sizeof(struct nvme_power_state));
				if (psd.nops && psd.exlat <= 100000) {
					uint32 totalLatency = psd.enlat + psd.exlat;
					uint32 transitionTime = 0;
					if (totalLatency < 100000 && !secondStateSet) {
						secondStateSet = true;
						transitionTime = 2000;
					}
					if (totalLatency < 15000 && secondStateSet && !firstStateSet) {
						transitionTime = 100;
						firstStateSet = true;
					}
					if (transitionTime > 0)
						target = (i << 3) | (transitionTime << 8);
				}
				table[i - 1] = target;
			}
			TRACE_ALWAYS("\tautonomous power state transition table:\n");
			for (int i = 0; i < 8; i++) {
				// skip the rest if the four values are zero
				if (table[i * 4] == 0 && table[i * 4 + 1] == 0 && table[i * 4 + 2] == 0
					&& table[i * 4 + 3] == 0) {
					break;
				}
				TRACE_ALWAYS("\t%" B_PRIx64 " %" B_PRIx64" %" B_PRIx64" %" B_PRIx64 "\n",
					table[i * 4], table[i * 4 + 1], table[i * 4 + 2], table[i * 4 + 3]);
			}
			bool enableAPST = firstStateSet || secondStateSet;
			if ((info->ctrlr->quirks & NVME_QUIRK_NO_APST) != 0) {
				// the controller hangs with APST; make sure it is off
				TRACE_ALWAYS("\t=> apst disabled for this controller (quirk)\n");
				enableAPST = false;
			}
			int err = nvme_ctrlr_set_feature(info->ctrlr, false,
				NVME_FEAT_AUTONOMOUS_POWER_STATE_TRANSITION,
				enableAPST ? 1 : 0, 0, 0, 0, 0, table, tableSize, NULL);
			if (err != 0)
				TRACE_ERROR("failed to set apst table!\n");
			else
				TRACE_ALWAYS("\t=> feature apst table set\n");
		}
	}
	return B_OK;
}
// SPDX-SnippetEnd


static status_t
nvme_disk_init_device(void* _info, void** _cookie)
{
	CALLED();
	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_info;
	ASSERT(info->ctrlr == NULL);

	pci_device_module_info* pci;
	pci_device* pcidev;
	device_node* parent = sDeviceManager->get_parent_node(info->node);
	sDeviceManager->get_driver(parent, (driver_module_info**)&pci,
		(void**)&pcidev);
	pci->get_pci_info(pcidev, &info->info);
	sDeviceManager->put_node(parent);

	// construct the libnvme pci_device struct
	pci_device* device = new pci_device;
	device->vendor_id = info->info.vendor_id;
	device->device_id = info->info.device_id;
	device->subvendor_id = 0;
	device->subdevice_id = 0;

	device->domain = 0;
	device->bus = info->info.bus;
	device->dev = info->info.device;
	device->func = info->info.function;

	device->pci_info = &info->info;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	device->pci_module = pci;
	device->pci_cookie = pcidev;
	// SPDX-SnippetEnd

	// enable busmaster and memory mapped access
	uint16 command = pci->read_pci_config(pcidev, PCI_command, 2);
	command |= PCI_command_master | PCI_command_memory;
	pci->write_pci_config(pcidev, PCI_command, 2, command);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the controller's DMA device, translated if the kernel settings
	// say "iommu_translate nvme_disk"; before it gets its first address.
	// Every area libnvme allocates until the queues exist is mapped for
	// it (NVMeDMAWindow).
	if (nvme_disk_start_dma(info) != B_OK)
		return B_ERROR;
	NVMeDMAWindow dmaWindow(info);
	// SPDX-SnippetEnd

	// open the controller
	info->ctrlr = nvme_ctrlr_open(device, NULL);
	if (info->ctrlr == NULL) {
		TRACE_ERROR("failed to open the controller!\n");
		return B_ERROR;
	}

	struct nvme_ctrlr_stat* cstat = (struct nvme_ctrlr_stat*)malloc(sizeof(struct nvme_ctrlr_stat));
	if (cstat == NULL)
		return B_NO_MEMORY;
	MemoryDeleter cstatDeleter(cstat);

	int err = nvme_ctrlr_stat(info->ctrlr, cstat);
	if (err != 0) {
		TRACE_ERROR("failed to get controller information!\n");
		nvme_ctrlr_close(info->ctrlr);
		return err;
	}

	TRACE_ALWAYS("attached to NVMe device \"%s (%s)\"\n", cstat->mn, cstat->sn);
	TRACE_ALWAYS("\tmaximum transfer size: %" B_PRIuSIZE "\n", cstat->max_xfer_size);
	TRACE_ALWAYS("\tqpair count: %d\n", cstat->io_qpairs);

	// TODO: export more than just the first namespace!
	info->ns = nvme_ns_open(info->ctrlr, cstat->ns_ids[0]);
	if (info->ns == NULL) {
		TRACE_ERROR("failed to open namespace!\n");
		nvme_ctrlr_close(info->ctrlr);
		return B_ERROR;
	}
	TRACE_ALWAYS("namespace 0\n");

	struct nvme_ns_stat nsstat;
	err = nvme_ns_stat(info->ns, &nsstat);
	if (err != 0) {
		TRACE_ERROR("failed to get namespace information!\n");
		nvme_ctrlr_close(info->ctrlr);
		return err;
	}

	// store capacity information
	TRACE_ALWAYS("\tblock size: %" B_PRIuSIZE ", stripe size: %u\n",
		nsstat.sector_size, info->ns->stripe_size);
	nvme_disk_set_capacity(info, nsstat.sectors, nsstat.sector_size);

	command = pci->read_pci_config(pcidev, PCI_command, 2);
	command &= ~(PCI_command_int_disable);
	pci->write_pci_config(pcidev, PCI_command, 2, command);

	uint32 irq = info->info.u.h0.interrupt_line;
	if (irq == 0xFF)
		irq = 0;

	if (pci->get_msix_count(pcidev)) {
		uint32 msixVector = 0;
		if (pci->configure_msix(pcidev, 1, &msixVector) == B_OK
			&& pci->enable_msix(pcidev) == B_OK) {
			TRACE_ALWAYS("using MSI-X\n");
			irq = msixVector;
		}
	} else if (pci->get_msi_count(pcidev) >= 1) {
		uint32 msiVector = 0;
		if (pci->configure_msi(pcidev, 1, &msiVector) == B_OK
			&& pci->enable_msi(pcidev) == B_OK) {
			TRACE_ALWAYS("using message signaled interrupts\n");
			irq = msiVector;
		}
	}

	if (irq == 0) {
		TRACE_ERROR("device PCI:%d:%d:%d was assigned an invalid IRQ\n",
			info->info.bus, info->info.device, info->info.function);
		info->polling = 1;
	} else {
		info->polling = 0;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the handler only looks at queues that are published here.
	atomic_set((int32*)&info->qpair_count, 0);
	// SPDX-SnippetEnd
	install_io_interrupt_handler(irq, nvme_interrupt_handler, (void*)info, B_NO_HANDLED_INFO);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (nvme_disk_configure_features(info) != B_OK) {
		nvme_disk_close_controller(info);
		return B_NO_MEMORY;
	}
	// SPDX-SnippetEnd

	// allocate qpairs
	uint32 try_qpairs = cstat->io_qpairs;
	try_qpairs = min_c(try_qpairs, NVME_MAX_QPAIRS);
	if (try_qpairs >= (uint32)smp_get_num_cpus()) {
		try_qpairs = smp_get_num_cpus();
	} else {
		// Find the highest number of qpairs that evenly divides the number of CPUs.
		while ((smp_get_num_cpus() % try_qpairs) != 0)
			try_qpairs--;
	}
	info->qpair_count = 0;
	for (uint32 i = 0; i < try_qpairs; i++) {
		info->qpairs[i].qpair = nvme_ioqp_get(info->ctrlr,
			(enum nvme_qprio)0, 0);
		if (info->qpairs[i].qpair == NULL)
			break;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: set up the queue before the interrupt handler can see it.
		info->qpairs[i].interrupt.Init(info, "nvme_disk qpair");
		atomic_set((int32*)&info->qpair_count, i + 1);
		// SPDX-SnippetEnd
	}
	if (info->qpair_count == 0) {
		TRACE_ERROR("failed to allocate qpairs!\n");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		nvme_disk_close_controller(info);
		// SPDX-SnippetEnd
		return B_NO_MEMORY;
	}
	if (info->qpair_count != try_qpairs) {
		TRACE_ALWAYS("warning: did not get expected number of qpairs\n");
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The queues exist: libnvme allocates no more DMA memory on its own.
	dmaWindow.End();
	// SPDX-SnippetEnd

	// allocate DMA buffers
	int buffers = info->qpair_count * 2;

	dma_restrictions restrictions = {};
	restrictions.alignment = B_PAGE_SIZE;
		// Technically, the first and last segments in a transfer can be aligned
		// only on 32-bits, and the rest only need to have sizes that are a multiple
		// of the block size.
	restrictions.max_segment_count = (NVME_MAX_SGL_DESCRIPTORS / 2);
	restrictions.max_transfer_size = cstat->max_xfer_size;
	info->max_io_blocks = cstat->max_xfer_size / nsstat.sector_size;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: pass the node, so the DMA layer knows the PCI device
	err = info->dma_resource.Init(info->node, restrictions, B_PAGE_SIZE,
		buffers, buffers);
	// SPDX-SnippetEnd
	if (err != 0) {
		TRACE_ERROR("failed to initialize DMA resource!\n");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		nvme_disk_close_controller(info);
		// SPDX-SnippetEnd
		return err;
	}

	info->dma_buffers_sem = create_sem(buffers, "nvme buffers sem");
	if (info->dma_buffers_sem < 0) {
		TRACE_ERROR("failed to create DMA buffers semaphore!\n");
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		nvme_disk_close_controller(info);
		// SPDX-SnippetEnd
		return info->dma_buffers_sem;
	}

	if (info->request_owners.Init(buffers) != B_OK)
		return B_ERROR;

	mutex_init(&info->request_owners_lock, "nvme request owners");

	// set up rounded-write lock
	rw_lock_init(&info->rounded_write_lock, "nvme rounded writes");

	*_cookie = info;
	return B_OK;
}


static void
nvme_disk_uninit_device(void* _cookie)
{
	CALLED();
	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_cookie;

	remove_io_interrupt_handler(info->info.u.h0.interrupt_line,
		nvme_interrupt_handler, (void*)info);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: the handler stays installed when it was on an MSI(-X) vector
	// (the line above names the legacy line); it must not touch the queues
	// once they are closed.
	atomic_set((int32*)&info->qpair_count, 0);
	// SPDX-SnippetEnd

	rw_lock_destroy(&info->rounded_write_lock);

	nvme_ns_close(info->ns);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	nvme_disk_close_controller(info);
	// R5: the DMA memory is unmapped and freed; now the device goes.
	nvme_disk_stop_dma(info);
	// SPDX-SnippetEnd

	// TODO: Deallocate MSI(-X).
	// TODO: Deallocate PCI.
}


static status_t
nvme_disk_open(void* _info, const char* path, int openMode, void** _cookie)
{
	CALLED();

	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_info;
	nvme_disk_handle* handle = (nvme_disk_handle*)malloc(
		sizeof(nvme_disk_handle));
	if (handle == NULL)
		return B_NO_MEMORY;

	handle->info = info;

	*_cookie = handle;
	return B_OK;
}


static status_t
nvme_disk_close(void* cookie)
{
	CALLED();

	//nvme_disk_handle* handle = (nvme_disk_handle*)cookie;
	return B_OK;
}


static status_t
nvme_disk_free(void* cookie)
{
	CALLED();

	nvme_disk_handle* handle = (nvme_disk_handle*)cookie;
	free(handle);
	return B_OK;
}


// #pragma mark - I/O


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: true when the completion queue of \a qpair has an entry nobody took
	yet. Reads without the queue lock (a mutex, not allowed here): a torn
	read can only give a false true, which is a spare wake-up. A thread that
	takes completions of other requests wakes their threads itself
	(await_status()).
*/
static bool
qpair_has_completion(struct nvme_qpair* qpair)
{
	uint16 head = *(volatile uint16_t*)&qpair->cq_head;
	uint8 phase = *(volatile uint8_t*)&qpair->phase;
	if (head >= qpair->entries)
		return true;
	volatile struct nvme_cpl* cpl = &qpair->cpl[head];
	return cpl->status.p == phase;
}


/*!	R5: wakes only the threads that wait on a queue with a new completion,
	not all of them. One MSI-X vector still serves all queues.
*/
// SPDX-SnippetEnd
static int32
nvme_interrupt_handler(void* _info)
{
	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_info;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uint32 count = atomic_get((int32*)&info->qpair_count);
	for (uint32 i = 0; i < count && i < NVME_MAX_QPAIRS; i++) {
		qpair_info* qpinfo = &info->qpairs[i];
		if (qpair_has_completion(qpinfo->qpair))
			qpinfo->interrupt.NotifyAll();
	}
	// SPDX-SnippetEnd
	info->polling = -1;
	return 0;
}



static qpair_info*
get_qpair(nvme_disk_driver_info* info)
{
	return &info->qpairs[smp_get_current_cpu() % info->qpair_count];
}


static void
io_finished_callback(status_t* status, const struct nvme_cpl* cpl)
{
	*status = nvme_cpl_is_error(cpl) ? B_IO_ERROR : B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	R5: polls \a qpinfo. When that took a completion of another request
	(more than one completion, or one that was not ours), the other threads
	on this queue are woken: the interrupt handler may already have found
	the queue empty.
*/
// SPDX-SnippetEnd
static void
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
poll_qpair(qpair_info* qpinfo, const status_t& status)
{
	unsigned int completions = nvme_qpair_poll(qpinfo->qpair, 0);
	if (completions > 1 || (completions == 1 && status == EINPROGRESS))
		qpinfo->interrupt.NotifyAll();
}


static void
await_status(nvme_disk_driver_info* info, qpair_info* qpinfo, status_t& status)
// SPDX-SnippetEnd
{
	CALLED();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	struct nvme_qpair* qpair = qpinfo->qpair;
	// SPDX-SnippetEnd
	ConditionVariableEntry entry;
	int timeouts = 0;
	while (status == EINPROGRESS) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		qpinfo->interrupt.Add(&entry);

		poll_qpair(qpinfo, status);
		// SPDX-SnippetEnd

		if (status != EINPROGRESS)
			return;

		if (info->polling > 0) {
			entry.Wait(B_RELATIVE_TIMEOUT, min_c(5 * 1000 * 1000,
				(1 << timeouts) * 1000));
			timeouts++;
		} else if (entry.Wait(B_RELATIVE_TIMEOUT, 5 * 1000 * 1000) != B_OK) {
			// This should never happen, as we are woken up on every interrupt
			// no matter the qpair or transfer within; so if it does occur,
			// that probably means the controller stalled, or maybe cannot
			// generate interrupts at all.

			TRACE_ERROR("timed out waiting for interrupt!\n");
			if (timeouts++ >= 3) {
				nvme_qpair_fail(qpair);
				status = B_TIMED_OUT;
				return;
			}

			info->polling++;
			if (info->polling > 0) {
				TRACE_ALWAYS("switching to polling mode, performance will be affected!\n");
			}
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		poll_qpair(qpinfo, status);
		// SPDX-SnippetEnd
	}
}


struct nvme_io_request {
	status_t status;

	bool write;

	off_t lba_start;
	size_t lba_count;

	physical_entry* iovecs;
	int32 iovec_count;

	int32 iovec_i;
	uint32 iovec_offset;
};


static void
ior_reset_sgl(nvme_io_request* request, uint32_t offset)
{
	TRACE("IOR Reset: %" B_PRIu32 "\n", offset);

	int32 i = 0;
	while (offset > 0 && request->iovecs[i].size <= offset) {
		offset -= request->iovecs[i].size;
		i++;
	}
	request->iovec_i = i;
	request->iovec_offset = offset;
}


static int
ior_next_sge(nvme_io_request* request, uint64_t* address, uint32_t* length)
{
	int32 index = request->iovec_i;
	if (index < 0 || index > request->iovec_count)
		return -1;

	*address = request->iovecs[index].address + request->iovec_offset;
	*length = request->iovecs[index].size - request->iovec_offset;

	TRACE("IOV %d (+ %" B_PRIu32 "): 0x%" B_PRIx64 ", %" B_PRIu32 "\n",
		request->iovec_i, request->iovec_offset, *address, *length);

	request->iovec_i++;
	request->iovec_offset = 0;
	return 0;
}


static status_t
do_nvme_io_request(nvme_disk_driver_info* info, nvme_io_request* request)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	R5SleepGateLocker sleepLocker(info->sleep_gate);
	// SPDX-SnippetEnd
	request->status = EINPROGRESS;

	qpair_info* qpinfo = get_qpair(info);
	int ret = -1;
	if (request->write) {
		ret = nvme_ns_writev(info->ns, qpinfo->qpair, request->lba_start,
			request->lba_count, (nvme_cmd_cb)io_finished_callback, request,
			0, (nvme_req_reset_sgl_cb)ior_reset_sgl,
			(nvme_req_next_sge_cb)ior_next_sge);
	} else {
		ret = nvme_ns_readv(info->ns, qpinfo->qpair, request->lba_start,
			request->lba_count, (nvme_cmd_cb)io_finished_callback, request,
			0, (nvme_req_reset_sgl_cb)ior_reset_sgl,
			(nvme_req_next_sge_cb)ior_next_sge);
	}
	if (ret != 0) {
		TRACE_ERROR("attempt to queue %s I/O at LBA %" B_PRIdOFF " of %" B_PRIuSIZE
			" blocks failed!\n", request->write ? "write" : "read",
			request->lba_start, request->lba_count);

		request->lba_count = 0;
		return ret;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	await_status(info, qpinfo, request->status);
	// SPDX-SnippetEnd

	if (request->status != B_OK) {
		TRACE_ERROR("%s at LBA %" B_PRIdOFF " of %" B_PRIuSIZE
			" blocks failed!\n", request->write ? "write" : "read",
			request->lba_start, request->lba_count);

		request->lba_count = 0;
	}
	return request->status;
}


static status_t
nvme_disk_bounced_io(nvme_disk_handle* handle, io_request* request)
{
	CALLED();

	WriteLocker writeLocker;
	if (request->IsWrite())
		writeLocker.SetTo(handle->info->rounded_write_lock, false);

	status_t status = acquire_sem(handle->info->dma_buffers_sem);
	if (status != B_OK) {
		request->SetStatusAndNotify(status);
		return status;
	}

	const size_t block_size = handle->info->block_size;

	TRACE("%p: IOR Offset: %" B_PRIdOFF "; Length %" B_PRIuGENADDR
		"; Write %s\n", request, request->Offset(), request->Length(),
		request->IsWrite() ? "yes" : "no");

	nvme_io_request nvme_request;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A translated controller gets the device addresses DMAResource mapped
	// for its vecs (at most max_segment_count of them).
	physical_entry deviceVecs[NVME_MAX_SGL_DESCRIPTORS / 2];
	// SPDX-SnippetEnd
	while (request->RemainingBytes() > 0) {
		IOOperation operation;
		status = handle->info->dma_resource.TranslateNext(request, &operation, 0);
		if (status != B_OK)
			break;

		do {
			TRACE("%p: IOO offset: %" B_PRIdOFF ", length: %" B_PRIuGENADDR
				", write: %s\n", request, operation.Offset(),
				operation.Length(), operation.IsWrite() ? "yes" : "no");

			nvme_request.write = operation.IsWrite();
			nvme_request.lba_start = operation.Offset() / block_size;
			nvme_request.lba_count = operation.Length() / block_size;
			nvme_request.iovecs = (physical_entry*)operation.Vecs();
			nvme_request.iovec_count = operation.VecCount();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			if (handle->info->dma_translated) {
				status = B_BAD_VALUE;
				if (operation.VecCount() <= B_COUNT_OF(deviceVecs)) {
					status = operation.Buffer()->DeviceVecs(operation.Vecs(),
						operation.VecCount(), (generic_io_vec*)deviceVecs);
				}
				if (status != B_OK) {
					TRACE_ERROR("no device address for an I/O vec: %s\n",
						strerror(status));
					operation.SetStatus(status, 0);
					break;
				}
				nvme_request.iovecs = deviceVecs;
			}
			// SPDX-SnippetEnd

			status = do_nvme_io_request(handle->info, &nvme_request);

			operation.SetStatus(status,
				status == B_OK ? operation.Length() : 0);
		} while (status == B_OK && !operation.Finish());

		if (status == B_OK && operation.Status() != B_OK) {
			TRACE_ERROR("I/O succeeded but IOOperation failed!\n");
			status = operation.Status();
		}

		request->OperationFinished(&operation);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: Haiku, Inc. (Haiku commit 146e6de6d9, ported 2026)
		// SPDX-License-Identifier: MIT
		request->SetUnfinished();
		// SPDX-SnippetEnd

		handle->info->dma_resource.RecycleBuffer(operation.Buffer());

		TRACE("%p: status %s, remaining bytes %" B_PRIuGENADDR "\n", request,
			strerror(status), request->RemainingBytes());
		if (status != B_OK)
			break;
	}

	release_sem(handle->info->dma_buffers_sem);

	// Notify() also takes care of UnlockMemory().
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: Haiku, Inc. (Haiku commit 146e6de6d9, ported 2026)
	// SPDX-License-Identifier: MIT
	if (request->Status() >= B_OK)
		request->SetStatusAndNotify(status);
	else
		request->NotifyFinished();
	// SPDX-SnippetEnd
	return status;
}


static status_t
do_io(nvme_disk_handle* handle, io_request* request)
{
	CALLED();

	const off_t ns_end = (handle->info->capacity * handle->info->block_size);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: Haiku, Inc. (Haiku commit 146e6de6d9, ported 2026)
	// SPDX-License-Identifier: MIT
	if ((request->Offset() + (off_t)request->Length()) > ns_end) {
		request->SetStatusAndNotify(ERANGE);
		return ERANGE;
	}
	// SPDX-SnippetEnd

	nvme_io_request nvme_request;
	memset(&nvme_request, 0, sizeof(nvme_io_request));

	nvme_request.write = request->IsWrite();

	physical_entry* vtophys = NULL;
	MemoryDeleter vtophysDeleter;

	IOBuffer* buffer = request->Buffer();
	status_t status = B_OK;
	if (!buffer->IsPhysical()) {
		status = buffer->LockMemory(request->TeamID(), request->IsWrite());
		if (status != B_OK) {
			TRACE_ERROR("failed to lock memory: %s\n", strerror(status));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: Haiku, Inc. (Haiku commit 146e6de6d9, ported 2026)
			// SPDX-License-Identifier: MIT
			request->SetStatusAndNotify(status);
			// SPDX-SnippetEnd
			return status;
		}
		// SetStatusAndNotify() takes care of unlocking memory if necessary.

		const int32 vtophysLength = (request->Length() / B_PAGE_SIZE) + 2;
		if (vtophysLength <= 8) {
			vtophys = (physical_entry*)alloca(sizeof(physical_entry) * vtophysLength);
		} else {
			vtophys = (physical_entry*)malloc(sizeof(physical_entry) * vtophysLength);
			vtophysDeleter.SetTo(vtophys);
		}
		if (vtophys == NULL) {
			TRACE_ERROR("failed to allocate memory for iovecs\n");
			request->SetStatusAndNotify(B_NO_MEMORY);
			return B_NO_MEMORY;
		}

		for (size_t i = 0; i < buffer->VecCount(); i++) {
			generic_io_vec virt = buffer->VecAt(i);
			uint32 entries = vtophysLength - nvme_request.iovec_count;

			// Avoid copies by going straight into the vtophys array.
			status = get_memory_map_etc(request->TeamID(), (void*)virt.base,
				virt.length, vtophys + nvme_request.iovec_count, &entries);

			if (status == B_BAD_VALUE && entries == 0)
				status = B_BUFFER_OVERFLOW;
			if (status == B_BUFFER_OVERFLOW) {
				// Too many physical_entries to use unbounced I/O.
				vtophysDeleter.Delete();
				vtophys = NULL;
				break;
			}
			if (status != B_OK) {
				TRACE_ERROR("I/O get_memory_map failed: %s\n", strerror(status));
				request->SetStatusAndNotify(status);
				return status;
			}

			nvme_request.iovec_count += entries;
		}

		nvme_request.iovecs = vtophys;
	} else {
		nvme_request.iovecs = (physical_entry*)buffer->Vecs();
		nvme_request.iovec_count = buffer->VecCount();
	}

	// See if we need to bounce anything other than the first or last vec.
	const size_t block_size = handle->info->block_size;
	bool bounceAll = (nvme_request.iovecs == NULL);
	for (int32 i = 1; !bounceAll && i < (nvme_request.iovec_count - 1); i++) {
		if ((nvme_request.iovecs[i].address % B_PAGE_SIZE) != 0)
			bounceAll = true;
		if ((nvme_request.iovecs[i].size % B_PAGE_SIZE) != 0)
			bounceAll = true;
	}

	// See if we need to bounce due to the first or last vecs.
	if (nvme_request.iovec_count > 1) {
		// There are middle vecs, so the first and last vecs have different restrictions: they
		// need only be a multiple of the block size, and must end and start on a page boundary,
		// respectively, though the start address must always be 32-bit-aligned.
		physical_entry* entry = &nvme_request.iovecs[0];
		if (!bounceAll && (((entry->address + entry->size) % B_PAGE_SIZE) != 0
				|| (entry->address & 0x3) != 0 || (entry->size % block_size) != 0))
			bounceAll = true;

		entry = &nvme_request.iovecs[nvme_request.iovec_count - 1];
		if (!bounceAll && ((entry->address % B_PAGE_SIZE) != 0
				|| (entry->size % block_size) != 0))
			bounceAll = true;
	} else {
		// There is only one vec. Check that it is a multiple of the block size,
		// and that its address is 32-bit-aligned.
		physical_entry* entry = &nvme_request.iovecs[0];
		if (!bounceAll && ((entry->address & 0x3) != 0 || (entry->size % block_size) != 0))
			bounceAll = true;
	}

	// See if we need to bounce due to rounding.
	const off_t rounded_pos = ROUNDDOWN(request->Offset(), block_size);
	const phys_size_t rounded_len = ROUNDUP(request->Length() + (request->Offset()
		- rounded_pos), block_size);
	if (rounded_pos != request->Offset() || rounded_len != request->Length())
		bounceAll = true;

	if (bounceAll) {
		// Let the bounced I/O routine take care of everything from here.
		return nvme_disk_bounced_io(handle, request);
	}

	// No bouncing was required.
	ReadLocker readLocker;
	if (nvme_request.write)
		readLocker.SetTo(handle->info->rounded_write_lock, false);

	// Error check before actually doing I/O.
	if (status != B_OK) {
		TRACE_ERROR("I/O failed early: %s\n", strerror(status));
		request->SetStatusAndNotify(status);
		return status;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: a translated controller gets device addresses for the vecs; they
	// are given back below, once every command of this request is done.
	physical_entry* deviceVecs = NULL;
	MemoryDeleter deviceVecsDeleter;
	const int32 mappedCount = nvme_request.iovec_count;
	if (handle->info->dma_translated) {
		deviceVecs = (physical_entry*)malloc(
			sizeof(physical_entry) * mappedCount);
		deviceVecsDeleter.SetTo(deviceVecs);
		status = deviceVecs != NULL
			? nvme_disk_map_vecs(handle->info, nvme_request.iovecs,
				mappedCount, nvme_request.write, deviceVecs)
			: B_NO_MEMORY;
		if (status != B_OK) {
			TRACE_ERROR("I/O vecs not mapped: %s\n", strerror(status));
			request->SetStatusAndNotify(status);
			return status;
		}
		nvme_request.iovecs = deviceVecs;
	}
	// SPDX-SnippetEnd

	const uint32 max_io_blocks = handle->info->max_io_blocks;
	int32 remaining = nvme_request.iovec_count;
	nvme_request.lba_start = rounded_pos / block_size;
	while (remaining > 0) {
		nvme_request.iovec_count = min_c(remaining,
			NVME_MAX_SGL_DESCRIPTORS / 2);

		nvme_request.lba_count = 0;
		for (int i = 0; i < nvme_request.iovec_count; i++) {
			uint32 new_lba_count = nvme_request.lba_count
				+ (nvme_request.iovecs[i].size / block_size);
			if (nvme_request.lba_count > 0 && new_lba_count > max_io_blocks) {
				// We already have a nonzero length, and adding this vec would
				// make us go over (or we already are over.) Stop adding.
				nvme_request.iovec_count = i;
				break;
			}

			nvme_request.lba_count = new_lba_count;
		}

		status = do_nvme_io_request(handle->info, &nvme_request);
		if (status != B_OK)
			break;

		nvme_request.iovecs += nvme_request.iovec_count;
		remaining -= nvme_request.iovec_count;
		nvme_request.lba_start += nvme_request.lba_count;
	}

	if (status != B_OK)
		TRACE_ERROR("I/O failed: %s\n", strerror(status));

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (deviceVecs != NULL)
		nvme_disk_unmap_vecs(handle->info, deviceVecs, mappedCount);
	// SPDX-SnippetEnd

	readLocker.Unlock();

	request->SetTransferredBytes(status != B_OK,
		(nvme_request.lba_start * block_size) - rounded_pos);
	request->SetStatusAndNotify(status);
	return status;
}


static status_t
nvme_disk_io(void* cookie, io_request* request)
{
	CALLED();
	nvme_disk_handle* handle = (nvme_disk_handle*)cookie;

	MutexLocker requestOwnersLocker(handle->info->request_owners_lock);

	// Use a RequestOwner per-thread to avoid recursion due to
	// requests being queued inside other requests' notify callbacks.
	NVMeRequestOwner* existingOwner = handle->info->request_owners.Lookup(
		thread_get_current_thread_id());
	if (existingOwner != NULL) {
		existingOwner->requests_queue.Add(request);
		return B_OK;
	}

	NVMeRequestOwner owner;
	owner.team = thread_get_current_thread()->team->id;
	owner.thread = thread_get_current_thread_id();
	owner.priority = thread_get_io_priority(owner.thread);
	handle->info->request_owners.InsertUnchecked(&owner);
	requestOwnersLocker.Unlock();

	owner.requests_queue.Add(request);

	while (!owner.requests_queue.IsEmpty()) {
		request = owner.requests_queue.RemoveHead();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: Haiku, Inc. (Haiku commit 146e6de6d9, ported 2026)
		// SPDX-License-Identifier: MIT
		// do_io() has always notified the request when it returns, so the
		// request may be deleted already.
		do_io(handle, request);
		// SPDX-SnippetEnd
	}

	requestOwnersLocker.Lock();
	handle->info->request_owners.Remove(&owner);
	return B_OK;
}


static status_t
nvme_disk_read(void* cookie, off_t pos, void* buffer, size_t* length)
{
	CALLED();
	nvme_disk_handle* handle = (nvme_disk_handle*)cookie;

	const off_t ns_end = (handle->info->capacity * handle->info->block_size);
	if (pos >= ns_end)
		return B_BAD_VALUE;
	if ((pos + (off_t)*length) > ns_end)
		*length = ns_end - pos;

	IORequest request;
	status_t status = request.Init(pos, (addr_t)buffer, *length, false, 0);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// nvme_disk_io() always returns B_OK; the request has the result (#6342).
	nvme_disk_io(handle, &request);
	status = request.Wait(0, 0);
	*length = request.TransferredBytes();
	if (*length > 0)
		return B_OK;
	return status;
	// SPDX-SnippetEnd
}


static status_t
nvme_disk_write(void* cookie, off_t pos, const void* buffer, size_t* length)
{
	CALLED();
	nvme_disk_handle* handle = (nvme_disk_handle*)cookie;

	const off_t ns_end = (handle->info->capacity * handle->info->block_size);
	if (pos >= ns_end)
		return B_BAD_VALUE;
	if ((pos + (off_t)*length) > ns_end)
		*length = ns_end - pos;

	IORequest request;
	status_t status = request.Init(pos, (addr_t)buffer, *length, true, 0);
	if (status != B_OK)
		return status;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// nvme_disk_io() always returns B_OK; the request has the result (#6342).
	nvme_disk_io(handle, &request);
	status = request.Wait(0, 0);
	*length = request.TransferredBytes();
	if (*length > 0)
		return B_OK;
	return status;
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Not through the gate: the suspend hook calls this when it has closed that.
// SPDX-SnippetEnd
static status_t
nvme_disk_flush(nvme_disk_driver_info* info)
{
	CALLED();
	status_t status = EINPROGRESS;

	qpair_info* qpinfo = get_qpair(info);
	int ret = nvme_ns_flush(info->ns, qpinfo->qpair,
		(nvme_cmd_cb)io_finished_callback, &status);
	if (ret != 0)
		return ret;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	await_status(info, qpinfo, status);
	// SPDX-SnippetEnd
	return status;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
nvme_disk_gated_flush(nvme_disk_driver_info* info)
{
	R5SleepGateLocker sleepLocker(info->sleep_gate);
	return nvme_disk_flush(info);
}
// SPDX-SnippetEnd


static status_t
nvme_disk_trim(nvme_disk_driver_info* info, fs_trim_data* trimData)
{
	CALLED();
	trimData->trimmed_size = 0;

	const off_t deviceSize = info->capacity * info->block_size; // in bytes
	if (deviceSize < 0)
		return B_BAD_VALUE;

	STATIC_ASSERT(sizeof(deviceSize) <= sizeof(uint64));
	ASSERT(deviceSize >= 0);

	// Do not trim past device end.
	for (uint32 i = 0; i < trimData->range_count; i++) {
		uint64 offset = trimData->ranges[i].offset;
		uint64& size = trimData->ranges[i].size;

		if (offset >= (uint64)deviceSize)
			return B_BAD_VALUE;
		size = std::min(size, (uint64)deviceSize - offset);
	}

	// We need contiguous memory for the DSM ranges.
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// R5: mapped for this controller (nvme_mem.h).
	nvme_dsm_range* dsmRanges = (nvme_dsm_range*)nvme_mem_alloc_dma(
		info->dmaDevice, trimData->range_count * sizeof(nvme_dsm_range), 0,
		NULL);
	// SPDX-SnippetEnd
	if (dsmRanges == NULL)
		return B_NO_MEMORY;
	CObjectDeleter<void, void, nvme_free> dsmRangesDeleter(dsmRanges);

	uint64 trimmingSize = 0;
	for (uint32 i = 0; i < trimData->range_count; i++) {
		uint64 offset = trimData->ranges[i].offset;
		uint64 length = trimData->ranges[i].size;

		// Round up offset and length to the block size.
		// (Some space at the beginning and end may thus not be trimmed.)
		offset = ROUNDUP(offset, info->block_size);
		length -= offset - trimData->ranges[i].offset;
		length = ROUNDDOWN(length, info->block_size);

		if (length == 0)
			continue;
		if ((length / info->block_size) > UINT32_MAX)
			length = uint64(UINT32_MAX) * info->block_size;
			// TODO: Break into smaller trim ranges!

		TRACE("trim %" B_PRIu64 " bytes from %" B_PRIu64 "\n", length, offset);

		dsmRanges[i].attributes = 0;
		dsmRanges[i].length = length / info->block_size;
		dsmRanges[i].starting_lba = offset / info->block_size;

		trimmingSize += length;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	R5SleepGateLocker sleepLocker(info->sleep_gate);
	// SPDX-SnippetEnd
	status_t status = EINPROGRESS;
	qpair_info* qpair = get_qpair(info);
	if (nvme_ns_deallocate(info->ns, qpair->qpair, dsmRanges, trimData->range_count,
			(nvme_cmd_cb)io_finished_callback, &status) != 0)
		return B_IO_ERROR;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	await_status(info, qpair, status);
	// SPDX-SnippetEnd
	if (status != B_OK)
		return status;

	trimData->trimmed_size = trimmingSize;
	return B_OK;
}


static status_t
nvme_disk_ioctl(void* cookie, uint32 op, void* buffer, size_t length)
{
	CALLED();
	nvme_disk_handle* handle = (nvme_disk_handle*)cookie;
	nvme_disk_driver_info* info = handle->info;

	TRACE("ioctl(op = %" B_PRId32 ")\n", op);

	switch (op) {
		case B_GET_MEDIA_STATUS:
		{
			return user_memcpy(buffer, &info->media_status, sizeof(status_t));
		}

		case B_GET_DEVICE_SIZE:
		{
			size_t size = info->capacity * info->block_size;
			return user_memcpy(buffer, &size, sizeof(size_t));
		}

		case B_GET_GEOMETRY:
		{
			if (buffer == NULL || length > sizeof(device_geometry))
				return B_BAD_VALUE;

		 	device_geometry geometry;
			status_t status = get_geometry(handle, &geometry);
			if (status != B_OK)
				return status;

			return user_memcpy(buffer, &geometry, length);
		}

		case B_GET_DEVICE_NAME:
		{
			return user_strlcpy((char*)buffer, (char*)info->ctrlr->cdata.mn,
				MIN(length, NVME_MODEL_NUMBER_LENGTH - 1)) >= 0 ? B_OK : B_BAD_ADDRESS;
		}

		case B_GET_DEVICE_SERIAL_NUMBER:
		{
			return user_strlcpy((char*)buffer, (char*)info->ctrlr->cdata.sn,
				MIN(length, NVME_SERIAL_NUMBER_LENGTH - 1)) >= 0 ? B_OK : B_BAD_ADDRESS;
		}

		case B_GET_ICON_NAME:
			return user_strlcpy((char*)buffer, "devices/drive-harddisk",
				B_FILE_NAME_LENGTH);

		case B_GET_VECTOR_ICON:
		{
			device_icon iconData;
			if (length != sizeof(device_icon))
				return B_BAD_VALUE;
			if (user_memcpy(&iconData, buffer, sizeof(device_icon)) != B_OK)
				return B_BAD_ADDRESS;

			if (iconData.icon_size >= (int32)sizeof(kDriveIcon)) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// R5 (kernel audit, same as K1): icon_data is a pointer
				// inside the request; user_memcpy() does not check it.
				if (!is_user_address_range(iconData.icon_data,
						sizeof(kDriveIcon)))
					return B_BAD_ADDRESS;
				// SPDX-SnippetEnd
				if (user_memcpy(iconData.icon_data, kDriveIcon,
						sizeof(kDriveIcon)) != B_OK)
					return B_BAD_ADDRESS;
			}

			iconData.icon_size = sizeof(kDriveIcon);
			return user_memcpy(buffer, &iconData, sizeof(device_icon));
		}

		case B_FLUSH_DRIVE_CACHE:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			return nvme_disk_gated_flush(info);
			// SPDX-SnippetEnd

		case B_TRIM_DEVICE:
			ASSERT(IS_KERNEL_ADDRESS(buffer));
			return nvme_disk_trim(info, (fs_trim_data*)buffer);
	}

	return B_DEV_INVALID_IOCTL;
}


//	#pragma mark - driver module API


static float
nvme_disk_supports_device(device_node *parent)
{
	CALLED();

	const char* bus;
	uint16 baseClass, subClass;

	if (sDeviceManager->get_attr_string(parent, B_DEVICE_BUS, &bus, false) != B_OK
		|| sDeviceManager->get_attr_uint16(parent, B_DEVICE_TYPE, &baseClass, false) != B_OK
		|| sDeviceManager->get_attr_uint16(parent, B_DEVICE_SUB_TYPE, &subClass, false) != B_OK)
		return -1.0f;

	if (strcmp(bus, "pci") != 0 || baseClass != PCI_mass_storage)
		return 0.0f;

	if (subClass != PCI_nvm)
		return 0.0f;

	TRACE("NVMe device found!\n");
	return 1.0f;
}


static status_t
nvme_disk_register_device(device_node* parent)
{
	CALLED();

	device_attr attrs[] = {
		{ B_DEVICE_PRETTY_NAME, B_STRING_TYPE, { .string = "NVMe Disk" } },
		{ NULL }
	};

	return sDeviceManager->register_node(parent, NVME_DISK_DRIVER_MODULE_NAME,
		attrs, NULL, NULL);
}


static status_t
nvme_disk_init_driver(device_node* node, void** cookie)
{
	CALLED();

	int ret = nvme_lib_init((enum nvme_log_level)0, (enum nvme_log_facility)0, NULL);
	if (ret != 0) {
		TRACE_ERROR("libnvme initialization failed!\n");
		return ret;
	}

	nvme_disk_driver_info* info = new nvme_disk_driver_info;
	if (info == NULL)
		return B_NO_MEMORY;

	info->media_status = B_OK;
	info->node = node;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	info->sleep_gate.Init("nvme sleep");
	// SPDX-SnippetEnd
	info->ctrlr = NULL;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	info->dma = NULL;
	info->dmaDevice = NULL;
	info->dma_translated = false;
	info->power_table = NULL;
	// SPDX-SnippetEnd

	*cookie = info;
	return B_OK;
}


static void
nvme_disk_uninit_driver(void* _cookie)
{
	CALLED();

	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_cookie;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 jmgasper
	// SPDX-License-Identifier: MIT
	info->sleep_gate.Uninit();
	// SPDX-SnippetEnd
	free(info);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 jmgasper
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static status_t
nvme_disk_resume(void* _cookie)
{
	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_cookie;
	if (info->ctrlr == NULL)
		return B_OK;

	// The PCI configuration and the MSI-X table are back already.
	status_t status = B_OK;
	if (nvme_ctrlr_resume(info->ctrlr) != 0) {
		TRACE_ERROR("resuming the controller failed!\n");
		status = B_IO_ERROR;
	} else
		nvme_disk_configure_features(info);

	// (also after a failed resume: commands fail then, they do not hang)
	info->sleep_gate.Open();
	return status;
}


/*!	Whether the firmware wants the disk shut down in S0ix, because it takes the
	power away. Without that it saves power best by itself, in D0.
*/
static bool
nvme_disk_loses_power(nvme_disk_driver_info* info)
{
	acpi_module_info* acpi = r5_sleep_acpi();
	if (acpi == NULL)
		return true;
	const uint32 flags = acpi->get_pci_power_flags(info->info.bus,
		info->info.device, info->info.function, R5_ACPI_PCI_STORAGE_D3);
	return (flags & R5_ACPI_PCI_STORAGE_D3) != 0;
}


/*!	Puts the controller into its deepest power state, and keeps the function in
	D0. The gate is closed. False when it has to be shut down instead.
*/
static bool
nvme_disk_rest(nvme_disk_driver_info* info)
{
	const uint8 deepest = info->ctrlr->cdata.npss;
	if (deepest == 0 || deepest > 31
		|| nvme_ctrlr_set_feature(info->ctrlr, false,
			NVME_FEAT_POWER_MANAGEMENT, deepest, 0, 0, 0, 0, NULL, 0, NULL)
				!= 0) {
		return false;
	}
	TRACE_ALWAYS("rests in power state %u\n", deepest);
	const r5_sleep_pci_device device = { info->info.bus, info->info.device,
		info->info.function };
	r5_sleep_keep_power(&device);
	return true;
}


// for r5_nvme_put_to_sleep()
struct nvme_sleeping_disk {
	nvme_disk_driver_info* info;

	void CloseGate()
	{
		info->sleep_gate.Close();
	}

	bool Flush()
	{
		const status_t status = nvme_disk_flush(info);
		if (status != B_OK) {
			TRACE_ERROR("the cache is not written: %s, shutting down\n",
				strerror(status));
		}
		return status == B_OK;
	}

	bool Rest()
	{
		return nvme_disk_rest(info);
	}

	bool Shutdown()
	{
		return nvme_ctrlr_suspend(info->ctrlr) == 0;
	}
};


/*!	Before the computer sleeps. Waits for the commands that run; await_status()
	gives each of them at most 20 seconds. New ones wait at the gate until
	nvme_disk_resume(). The interrupt handler only reads the queues in memory,
	so it may still run.
*/
static status_t
nvme_disk_suspend(void* _cookie, int32 /*state*/)
{
	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_cookie;
	if (info->ctrlr == NULL)
		return B_OK;

	const bool losesPower = !r5_sleep_powers_down()
		|| nvme_disk_loses_power(info);
	nvme_sleeping_disk disk = { info };
	if (!r5_nvme_put_to_sleep(disk, losesPower)) {
		TRACE_ERROR("the controller does not shut down, not sleeping\n");
		nvme_disk_resume(info);
		return B_TIMED_OUT;
	}
	return B_OK;
}
// SPDX-SnippetEnd


static status_t
nvme_disk_register_child_devices(void* _cookie)
{
	CALLED();

	nvme_disk_driver_info* info = (nvme_disk_driver_info*)_cookie;
	status_t status;

	int32 id = sDeviceManager->create_id(NVME_DISK_DEVICE_ID_GENERATOR);
	if (id < 0)
		return id;

	char name[64];
	snprintf(name, sizeof(name), "disk/nvme/%" B_PRId32 "/raw",
		id);

	status = sDeviceManager->publish_device(info->node, name,
		NVME_DISK_DEVICE_MODULE_NAME);
	if (status != B_OK)
		sDeviceManager->free_id(NVME_DISK_DEVICE_ID_GENERATOR, id);
	return status;
}


//	#pragma mark -


module_dependency module_dependencies[] = {
	{ B_DEVICE_MANAGER_MODULE_NAME, (module_info**)&sDeviceManager },
	{ NULL }
};

struct device_module_info sNvmeDiskDevice = {
	{
		NVME_DISK_DEVICE_MODULE_NAME,
		0,
		NULL
	},

	nvme_disk_init_device,
	nvme_disk_uninit_device,
	NULL, // remove,

	nvme_disk_open,
	nvme_disk_close,
	nvme_disk_free,
	nvme_disk_read,
	nvme_disk_write,
	nvme_disk_io,
	nvme_disk_ioctl,

	NULL,	// select
	NULL,	// deselect
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
struct driver_module_info sNvmeDiskDriver = {
	{
		NVME_DISK_DRIVER_MODULE_NAME,
		0,
		NULL
	},

	nvme_disk_supports_device,
	nvme_disk_register_device,
	nvme_disk_init_driver,
	nvme_disk_uninit_driver,
	nvme_disk_register_child_devices,
	NULL,	// rescan
	NULL,	// removed
	nvme_disk_suspend,
	nvme_disk_resume,
};
// SPDX-SnippetEnd

module_info* modules[] = {
	(module_info*)&sNvmeDiskDriver,
	(module_info*)&sNvmeDiskDevice,
	NULL
};
