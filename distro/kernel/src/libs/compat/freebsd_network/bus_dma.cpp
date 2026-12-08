/*
 * Copyright 2019-2022, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Augustin Cavalier <waddlesplash>
 *
 * R5 changes are marked with SPDX-Snippet tags below.
 */

extern "C" {
#include <sys/malloc.h>
#include <sys/bus.h>
#include <sys/lock.h>
#include <sys/mutex.h>
#include <sys/mbuf.h>

#include <machine/bus.h>
#include <vm/vm_extern.h>

phys_addr_t vm_page_max_address();
	// declared in <vm/vm_page.h> which we can't include here.
}

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <DMA.h>
#include <util/AutoLock.h>

extern "C" {
#	include "device.h"
		// MAX_DEVICES
}
// SPDX-SnippetEnd


// #pragma mark - structures


struct bus_dma_tag {
	bus_dma_tag_t	parent;
	int32			ref_count;
	int32			map_count;

	int				flags;
#define BUS_DMA_COULD_BOUNCE	BUS_DMA_BUS1

	phys_size_t		alignment;
	phys_addr_t		boundary;
	phys_addr_t		lowaddr;
	phys_addr_t		highaddr;

	phys_size_t		maxsize;
	uint32			maxsegments;
	phys_size_t		maxsegsz;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The device behind this tag in the DMA layer (generic/dma/v1). Only
	// the root tag from bus_get_dma_tag() owns it; children borrow it, and
	// keep the root alive through their parent reference.
	dma_module_info* dma_module;
	dma_device		dma_dev;
	bool			owns_dma;
	// SPDX-SnippetEnd
};

struct bus_dmamap {
	bus_dma_tag_t		dmat;

	bus_dma_segment_t*	segments;
	int					nsegs;

	void*		bounce_buffer;
	bus_size_t	bounce_buffer_size;

	enum {
		BUFFER_NONE = 0,
		BUFFER_PROHIBITED,

		BUFFER_TYPE_SIMPLE,
		BUFFER_TYPE_MBUF,
	} buffer_type;
	union {
		struct {
			void*				buffer;
			bus_size_t			buffer_length;
		};
		struct mbuf*		mbuf;
	};

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// segments[0 .. mapped_nsegs) hold device addresses mapped through
	// dmat->dma_dev, to be unmapped on unload.
	int					mapped_nsegs;
	// SPDX-SnippetEnd
};


// #pragma mark - functions


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Gives back the device addresses of \a map to the DMA layer. */
static void
_unmap_segments(bus_dmamap_t map)
{
	bus_dma_tag_t dmat = map->dmat;
	if (dmat->dma_dev != NULL) {
		for (int i = 0; i < map->mapped_nsegs; i++) {
			dmat->dma_module->unmap_physical(dmat->dma_dev,
				map->segments[i].ds_addr, map->segments[i].ds_len);
		}
	}
	map->mapped_nsegs = 0;
}


/*!	True when a translated device address keeps the limits of \a dmat that
	the physical segment kept: below lowaddr (or above highaddr), aligned,
	and inside one boundary block. The layer keeps the page offset and
	aligns a run to its size rounded up to a power of two pages, so this
	only fails for an alignment above that size; then the load fails
	rather than hand the device an address it cannot use.
*/
static bool
_device_address_fits(bus_dma_tag_t dmat, bus_addr_t address, bus_size_t length)
{
	if (address > dmat->lowaddr && address <= dmat->highaddr)
		return false;
	if (dmat->alignment > 1 && (address & (dmat->alignment - 1)) != 0)
		return false;
	if (dmat->boundary > 0 && length > 0
		&& (address & ~(dmat->boundary - 1))
			!= ((address + length - 1) & ~(dmat->boundary - 1))) {
		return false;
	}
	return true;
}


/*!	Turns the physical addresses in \a segs into device addresses through
	the DMA layer, and keeps a copy in \a map for _unmap_segments().
	Without a DMA device (no IOMMU) the segments stay as they are.
*/
static int
_map_segments(bus_dmamap_t map, bus_dma_segment_t* segs, int nsegs)
{
	// The load already gave back what was mapped before (_unmap_segments()
	// needs the old device addresses, which the load overwrites).
	bus_dma_tag_t dmat = map->dmat;
	if (dmat->dma_dev == NULL)
		return 0;
	if (nsegs < 0 || (uint32)nsegs > dmat->maxsegments)
		return EFBIG;

	for (int i = 0; i < nsegs; i++) {
		// bus_dma does not say which way the data goes: let the device
		// read and write (the lock_memory() flags).
		generic_addr_t deviceAddress;
		status_t status = dmat->dma_module->map_physical(dmat->dma_dev,
			segs[i].ds_addr, segs[i].ds_len, B_DMA_IO | B_READ_DEVICE,
			&deviceAddress);
		if (status == B_OK && deviceAddress != segs[i].ds_addr
			&& !_device_address_fits(dmat, deviceAddress, segs[i].ds_len)) {
			// Round 2: a translated address outside the tag's limits.
			dprintf("[%s] bus_dma: device address %#" B_PRIxGENADDR " for %#"
				B_PRIxPHYSADDR " + %#" B_PRIxPHYSADDR " is outside the tag "
				"(alignment %#" B_PRIxPHYSADDR ", boundary %#" B_PRIxPHYSADDR
				")\n", gDriverName, deviceAddress,
				(phys_addr_t)segs[i].ds_addr, (phys_addr_t)segs[i].ds_len,
				(phys_addr_t)dmat->alignment, (phys_addr_t)dmat->boundary);
			dmat->dma_module->unmap_physical(dmat->dma_dev, deviceAddress,
				segs[i].ds_len);
			status = B_BAD_ADDRESS;
		}
		if (status != B_OK) {
			map->mapped_nsegs = i;
			_unmap_segments(map);
			// The load failed: a bounce buffer it set up is free again, or
			// the next load would find it "already in use".
			if (map->buffer_type > bus_dmamap::BUFFER_PROHIBITED) {
				map->buffer_type = bus_dmamap::BUFFER_NONE;
				map->buffer = NULL;
			}
			return EIO;
		}

		segs[i].ds_addr = deviceAddress;
		map->segments[i] = segs[i];
			// segs may be map->segments itself; then this is a no-op
		map->mapped_nsegs = i + 1;
	}

	return 0;
}


/*!	A new root tag for a PCI function behind an IOMMU, with one reference
	(the device's, see bus_dma_device_root_tag()). NULL when there is no
	DMA layer or no IOMMU for the function: drivers then use physical
	addresses, as before.
*/
static bus_dma_tag_t
_root_tag_create(uint32 domain, uint8 bus, uint8 device, uint8 function)
{
	dma_module_info* module;
	if (get_module(B_DMA_MODULE_NAME, (module_info**)&module) != B_OK)
		return NULL;

	dma_device dmaDevice;
	if (module->get_pci_device(domain, bus, device, function, &dmaDevice)
			!= B_OK) {
		put_module(B_DMA_MODULE_NAME);
		return NULL;
	}

	// Round 2: every address this tag hands out goes through the layer
	// (_map_segments()), so the device may be translated, if the kernel
	// settings name this driver ("iommu_translate").
	module->request_translation(dmaDevice, gDriverName);

	dma_device_info info;
	info.size = sizeof(info);
	if (module->get_device_info(dmaDevice, &info) != B_OK
		|| info.mode == B_DMA_NO_IOMMU) {
		module->put_device(dmaDevice);
		put_module(B_DMA_MODULE_NAME);
		return NULL;
	}

	bus_dma_tag_t root = (bus_dma_tag_t)kernel_malloc(sizeof(*root),
		M_DEVBUF, M_ZERO | M_NOWAIT);
	if (root == NULL) {
		module->put_device(dmaDevice);
		put_module(B_DMA_MODULE_NAME);
		return NULL;
	}

	// Neutral limits: a child keeps its own (see bus_dma_tag_create()).
	root->alignment = 1;
	root->boundary = 0;
	root->lowaddr = BUS_SPACE_MAXADDR;
	root->highaddr = 0;
	root->maxsize = BUS_SPACE_MAXSIZE;
	root->maxsegments = 1;
	root->maxsegsz = BUS_SPACE_MAXSIZE;
	root->ref_count = 1;
		// the device's reference; every child tag adds one
	root->dma_module = module;
	root->dma_dev = dmaDevice;
	root->owns_dma = true;
	return root;
}


// One root tag per root device (one PCI function each), as in FreeBSD where
// bus_get_dma_tag() returns a tag the bus owns. The device keeps it until
// device_delete_child() deletes the root device.
struct root_tag_entry {
	device_t		device;
	bus_dma_tag_t	tag;
};

static const int32 kMaxRootTags = MAX_DEVICES;
	// the devices one compat driver can have
static root_tag_entry sRootTags[kMaxRootTags];
static spinlock sRootTagsLock = B_SPINLOCK_INITIALIZER;


static bus_dma_tag_t
_lookup_root_tag(device_t device)
{
	for (int32 i = 0; i < kMaxRootTags; i++) {
		if (sRootTags[i].device == device)
			return sRootTags[i].tag;
	}
	return NULL;
}


/*!	bus_get_dma_tag() for a PCI root device: the same tag on every call,
	borrowed, never to be destroyed by the driver. On x86 the compat layer's
	bus number is the real one and the domain is 0.
*/
extern "C" bus_dma_tag_t
bus_dma_device_root_tag(device_t device, uint32 domain, uint8 bus,
	uint8 pciDevice, uint8 function)
{
	InterruptsSpinLocker locker(sRootTagsLock);
	bus_dma_tag_t tag = _lookup_root_tag(device);
	locker.Unlock();
	if (tag != NULL)
		return tag;

	// get_module() may block: make the tag outside the lock.
	bus_dma_tag_t created = _root_tag_create(domain, bus, pciDevice,
		function);
	if (created == NULL)
		return NULL;

	bool stored = false;
	locker.Lock();
	tag = _lookup_root_tag(device);
	if (tag == NULL) {
		for (int32 i = 0; i < kMaxRootTags; i++) {
			if (sRootTags[i].device == NULL) {
				sRootTags[i].device = device;
				sRootTags[i].tag = created;
				tag = created;
				stored = true;
				break;
			}
		}
	}
	locker.Unlock();

	if (!stored) {
		// Another thread was first, or every slot is taken.
		bus_dma_tag_destroy(created);
		if (tag == NULL) {
			dprintf("bus_dma: more than %d devices; %02x:%02x.%x uses "
				"physical addresses\n", (int)kMaxRootTags, bus, pciDevice,
				function);
		}
	}
	return tag;
}


/*!	Drops the device's root tag; device_delete_child() calls it for every
	device it deletes. A child tag the driver did not destroy keeps the
	root alive (and leaks with it), but is never left pointing at freed
	memory.
*/
extern "C" void
bus_dma_device_deleted(device_t device)
{
	InterruptsSpinLocker locker(sRootTagsLock);
	bus_dma_tag_t tag = NULL;
	for (int32 i = 0; i < kMaxRootTags; i++) {
		if (sRootTags[i].device == device) {
			tag = sRootTags[i].tag;
			sRootTags[i].device = NULL;
			sRootTags[i].tag = NULL;
			break;
		}
	}
	locker.Unlock();

	if (tag != NULL)
		bus_dma_tag_destroy(tag);
}
// SPDX-SnippetEnd



extern "C" void
busdma_lock_mutex(void* arg, bus_dma_lock_op_t op)
{
	struct mtx* dmtx = (struct mtx*)arg;
	switch (op) {
	case BUS_DMA_LOCK:
		mtx_lock(dmtx);
	break;
	case BUS_DMA_UNLOCK:
		mtx_unlock(dmtx);
	break;
	default:
		panic("busdma_lock_mutex: unknown operation 0x%x", op);
	}
}


extern "C" int
bus_dma_tag_create(bus_dma_tag_t parent, bus_size_t alignment, bus_addr_t boundary,
	bus_addr_t lowaddr, bus_addr_t highaddr, bus_dma_filter_t* filter,
	void* filterarg, bus_size_t maxsize, int nsegments, bus_size_t maxsegsz,
	int flags, bus_dma_lock_t* lockfunc, void* lockfuncarg, bus_dma_tag_t* dmat)
{
	if (maxsegsz == 0)
		return EINVAL;
	if (filter != NULL) {
		panic("bus_dma_tag_create: error: filters not supported!");
		return EOPNOTSUPP;
	}

	bus_dma_tag_t newtag = (bus_dma_tag_t)kernel_malloc(sizeof(*newtag),
		M_DEVBUF, M_ZERO | M_NOWAIT);
	if (newtag == NULL)
		return ENOMEM;

	if (boundary != 0 && boundary < maxsegsz)
		maxsegsz = boundary;

	newtag->alignment = alignment;
	newtag->boundary = boundary;
	newtag->lowaddr = lowaddr;
	newtag->highaddr = highaddr;
	newtag->maxsize = maxsize;
	newtag->maxsegments = nsegments;
	newtag->maxsegsz = maxsegsz;
	newtag->flags = flags;
	newtag->ref_count = 1;
	newtag->map_count = 0;

	// lockfunc is only needed if callbacks will be invoked asynchronously.

	if (parent != NULL) {
		newtag->parent = parent;
		atomic_add(&parent->ref_count, 1);

		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		newtag->dma_module = parent->dma_module;
		newtag->dma_dev = parent->dma_dev;
		newtag->owns_dma = false;
		// SPDX-SnippetEnd


		newtag->lowaddr = MIN(parent->lowaddr, newtag->lowaddr);
		newtag->highaddr = MAX(parent->highaddr, newtag->highaddr);
		newtag->alignment = MAX(parent->alignment, newtag->alignment);

		if (newtag->boundary == 0) {
			newtag->boundary = parent->boundary;
		} else if (parent->boundary != 0) {
			newtag->boundary = MIN(parent->boundary, newtag->boundary);
		}
	}

	if (newtag->lowaddr < vm_page_max_address())
		newtag->flags |= BUS_DMA_COULD_BOUNCE;
	if (newtag->alignment > 1)
		newtag->flags |= BUS_DMA_COULD_BOUNCE;

	*dmat = newtag;
	return 0;
}


extern "C" int
bus_dma_tag_destroy(bus_dma_tag_t dmat)
{
	if (dmat == NULL)
		return 0;
	if (dmat->map_count != 0)
		return EBUSY;

	while (dmat != NULL) {
		bus_dma_tag_t parent;

		parent = dmat->parent;
		atomic_add(&dmat->ref_count, -1);
		if (dmat->ref_count == 0) {
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			if (dmat->owns_dma) {
				dmat->dma_module->put_device(dmat->dma_dev);
				put_module(B_DMA_MODULE_NAME);
			}
			// SPDX-SnippetEnd
			kernel_free(dmat, M_DEVBUF);

			// Last reference released, so release our reference on our parent.
			dmat = parent;
		} else
			dmat = NULL;
	}
	return 0;
}


extern "C" int
bus_dmamap_create(bus_dma_tag_t dmat, int flags, bus_dmamap_t* mapp)
{
	*mapp = (bus_dmamap_t)calloc(sizeof(**mapp), 1);
	if (*mapp == NULL)
		return ENOMEM;

	(*mapp)->dmat = dmat;
	(*mapp)->nsegs = 0;
	(*mapp)->segments = (bus_dma_segment_t *)calloc(dmat->maxsegments,
		sizeof(bus_dma_segment_t));
	if ((*mapp)->segments == NULL) {
		free((*mapp));
		*mapp = NULL;
		return ENOMEM;
	}

	atomic_add(&dmat->map_count, 1);
	return 0;
}


extern "C" int
bus_dmamap_destroy(bus_dma_tag_t dmat, bus_dmamap_t map)
{
	if (map == NULL)
		return 0;
	if (map->buffer_type > bus_dmamap::BUFFER_PROHIBITED)
		return EBUSY;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	_unmap_segments(map);
	// SPDX-SnippetEnd
	atomic_add(&map->dmat->map_count, -1);
	kernel_contigfree(map->bounce_buffer, map->bounce_buffer_size, M_DEVBUF);
	free(map->segments);
	free(map);
	return 0;
}


static int
_allocate_dmamem(bus_dma_tag_t dmat, phys_size_t size, void** vaddr, int flags)
{
	int mflags;
	if (flags & BUS_DMA_NOWAIT)
		mflags = M_NOWAIT;
	else
		mflags = M_WAITOK;

	if (flags & BUS_DMA_ZERO)
		mflags |= M_ZERO;

	// FreeBSD uses standard malloc() for the case where size <= PAGE_SIZE,
	// but we want to keep DMA'd memory a bit more separate, so we always use
	// contigmalloc.

	// The range specified by lowaddr, highaddr is an *exclusion* range,
	// not an inclusion range. So we want to at least start with the low end,
	// if possible. (The most common exclusion range is 32-bit only, and
	// ones other than that are very rare, so typically this will succeed.)
	if (dmat->lowaddr > B_PAGE_SIZE) {
		*vaddr = kernel_contigmalloc(size, M_DEVBUF, mflags,
			0, dmat->lowaddr,
			dmat->alignment ? dmat->alignment : 1ul, dmat->boundary);
		if (*vaddr == NULL)
			dprintf("bus_dmamem_alloc: failed to allocate with lowaddr "
				"0x%" B_PRIxPHYSADDR "\n", dmat->lowaddr);
	}
	if (*vaddr == NULL && dmat->highaddr < BUS_SPACE_MAXADDR) {
		*vaddr = kernel_contigmalloc(size, M_DEVBUF, mflags,
			dmat->highaddr, BUS_SPACE_MAXADDR,
			dmat->alignment ? dmat->alignment : 1ul, dmat->boundary);
	}

	if (*vaddr == NULL) {
		dprintf("bus_dmamem_alloc: failed to allocate for tag (size %d, "
			"low 0x%" B_PRIxPHYSADDR ", high 0x%" B_PRIxPHYSADDR ", "
			"boundary 0x%" B_PRIxPHYSADDR ")\n",
			(int)size, dmat->lowaddr, dmat->highaddr, dmat->boundary);
		return ENOMEM;
	} else if (vtophys(*vaddr) & (dmat->alignment - 1)) {
		dprintf("bus_dmamem_alloc: failed to align memory: wanted %#x, got %#x\n",
			dmat->alignment, vtophys(vaddr));
		bus_dmamem_free_tagless(*vaddr, size);
		return ENOMEM;
	}

	return 0;
}


extern "C" int
bus_dmamem_alloc(bus_dma_tag_t dmat, void** vaddr, int flags,
	bus_dmamap_t* mapp)
{
	// FreeBSD does not permit the "mapp" argument to be NULL, but we do
	// (primarily for the OpenBSD shims.)
	if (mapp != NULL) {
		// SPDX-SnippetBegin
		// SPDX-License-Identifier: MIT
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A failed create left *mapp NULL, and the line below used it.
		int error = bus_dmamap_create(dmat, flags, mapp);
		if (error != 0)
			return error;
		// SPDX-SnippetEnd

		// Drivers assume dmamem will never be bounced, so ensure that.
		(*mapp)->buffer_type = bus_dmamap::BUFFER_PROHIBITED;
	}

	int status = _allocate_dmamem(dmat, dmat->maxsize, vaddr, flags);
	if (status != 0 && mapp != NULL)
		bus_dmamap_destroy(dmat, *mapp);
	return status;
}


extern "C" void
bus_dmamem_free_tagless(void* vaddr, size_t size)
{
	kernel_contigfree(vaddr, size, M_DEVBUF);
}


extern "C" void
bus_dmamem_free(bus_dma_tag_t dmat, void* vaddr, bus_dmamap_t map)
{
	bus_dmamem_free_tagless(vaddr, dmat->maxsize);
	bus_dmamap_destroy(dmat, map);
}


static int
_prepare_bounce_buffer(bus_dmamap_t map, bus_size_t reqsize, int flags)
{
	if (map->buffer_type == bus_dmamap::BUFFER_PROHIBITED) {
		panic("cannot bounce, direct DMA only!");
		return B_NOT_ALLOWED;
	}
	if (map->buffer_type != bus_dmamap::BUFFER_NONE) {
		panic("bounce buffer already in use! (type %d)", map->buffer_type);
		return EBUSY;
	}

	if (map->bounce_buffer_size >= reqsize)
		return 0;

	if (map->bounce_buffer != NULL) {
		kernel_contigfree(map->bounce_buffer, map->bounce_buffer_size, 0);
		map->bounce_buffer = NULL;
		map->bounce_buffer_size = 0;
	}

	// The contiguous allocator will round up anyway, so we might as well
	// do it first so that we know how large our buffer really is.
	reqsize = roundup(reqsize, B_PAGE_SIZE);

	int error = _allocate_dmamem(map->dmat, reqsize, &map->bounce_buffer, flags);
	if (error != 0)
		return error;
	map->bounce_buffer_size = reqsize;

	return 0;
}


static bool
_validate_address(bus_dma_tag_t dmat, bus_addr_t paddr, bool validate_alignment = true)
{
	if (paddr > dmat->lowaddr && paddr <= dmat->highaddr)
		return false;
	if (validate_alignment && !vm_addr_align_ok(paddr, dmat->alignment))
		return false;

	return true;
}


static int
_bus_load_buffer(bus_dma_tag_t dmat, void* buf, bus_size_t buflen,
	int flags, bus_addr_t& last_phys_addr, bus_dma_segment_t* segs,
	int& seg, bool first)
{
	vm_offset_t virtual_addr = (vm_offset_t)buf;
	const bus_addr_t boundary_mask = ~(dmat->boundary - 1);

	while (buflen > 0) {
		const bus_addr_t phys_addr = pmap_kextract(virtual_addr);

		bus_size_t segment_size = PAGESIZE - (phys_addr & PAGE_MASK);
		if (segment_size > buflen)
			segment_size = buflen;
		if (segment_size > dmat->maxsegsz)
			segment_size = dmat->maxsegsz;

		if (dmat->boundary > 0) {
			// Make sure we don't cross a boundary.
			bus_addr_t boundary_addr = (phys_addr + dmat->boundary) & boundary_mask;
			if (segment_size > (boundary_addr - phys_addr))
				segment_size = (boundary_addr - phys_addr);
		}

		// If possible, coalesce into the previous segment.
		if (!first && phys_addr == last_phys_addr
				&& (segs[seg].ds_len + segment_size) <= dmat->maxsegsz
				&& (dmat->boundary == 0
					|| (segs[seg].ds_addr & boundary_mask)
						== (phys_addr & boundary_mask))) {
			if (!_validate_address(dmat, phys_addr, false))
				return ERANGE;

			segs[seg].ds_len += segment_size;
		} else {
			if (first)
				first = false;
			else if (++seg >= dmat->maxsegments)
				break;

			if (!_validate_address(dmat, phys_addr))
				return ERANGE;

			segs[seg].ds_addr = phys_addr;
			segs[seg].ds_len = segment_size;
		}

		last_phys_addr = phys_addr + segment_size;
		virtual_addr += segment_size;
		buflen -= segment_size;
	}

	return (buflen != 0 ? EFBIG : 0);
}


extern "C" int
bus_dmamap_load(bus_dma_tag_t dmat, bus_dmamap_t map, void *buf,
	bus_size_t buflen, bus_dmamap_callback_t *callback,
	void *callback_arg, int flags)
{
	bus_addr_t lastaddr = 0;
	int error, seg = 0;

	if (buflen > dmat->maxsize)
		return EINVAL;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A map loaded again without an unload: give back its old device
	// addresses before map->segments is overwritten.
	_unmap_segments(map);
	// SPDX-SnippetEnd

	error = _bus_load_buffer(dmat, buf, buflen, flags,
		lastaddr, map->segments, seg, true);

	if (error != 0) {
		// Try again using a bounce buffer.
		error = _prepare_bounce_buffer(map, buflen, flags);
		if (error != 0)
			return error;

		map->buffer_type = bus_dmamap::BUFFER_TYPE_SIMPLE;
		map->buffer = buf;
		map->buffer_length = buflen;

		seg = lastaddr = 0;
		error = _bus_load_buffer(dmat, map->bounce_buffer, buflen, flags,
			lastaddr, map->segments, seg, true);
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (error == 0)
		error = _map_segments(map, map->segments, seg + 1);
	// SPDX-SnippetEnd

	if (error)
		(*callback)(callback_arg, map->segments, 0, error);
	else
		(*callback)(callback_arg, map->segments, seg + 1, 0);

	// ENOMEM is returned; all other errors are only sent to the callback.
	if (error == ENOMEM)
		return error;
	return 0;
}


extern "C" int
bus_dmamap_load_mbuf_sg(bus_dma_tag_t dmat, bus_dmamap_t map, struct mbuf* mb,
	bus_dma_segment_t* segs, int* _nsegs, int flags)
{
	M_ASSERTPKTHDR(mb);

	if (mb->m_pkthdr.len > dmat->maxsize)
		return EINVAL;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// A map loaded again without an unload: give back its old device
	// addresses first (load_mbuf passes map->segments as segs).
	_unmap_segments(map);
	// SPDX-SnippetEnd

	int seg = 0, error = 0;
	bool first = true;
	bus_addr_t lastaddr = 0;
	flags |= BUS_DMA_NOWAIT;

	for (struct mbuf* m = mb; m != NULL && error == 0; m = m->m_next) {
		if (m->m_len <= 0)
			continue;

		error = _bus_load_buffer(dmat, m->m_data, m->m_len,
			flags, lastaddr, segs, seg, first);
		first = false;
	}

	if (error != 0) {
		// Try again using a bounce buffer.
		error = _prepare_bounce_buffer(map, mb->m_pkthdr.len, flags);
		if (error != 0)
			return error;

		map->buffer_type = bus_dmamap::BUFFER_TYPE_MBUF;
		map->mbuf = mb;

		seg = lastaddr = 0;
		error = _bus_load_buffer(dmat, map->bounce_buffer, mb->m_pkthdr.len, flags,
			lastaddr, segs, seg, true);
	}

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (error == 0)
		error = _map_segments(map, segs, seg + 1);
	// SPDX-SnippetEnd

	*_nsegs = seg + 1;
	return error;
}


extern "C" int
bus_dmamap_load_mbuf(bus_dma_tag_t dmat, bus_dmamap_t map, struct mbuf* mb,
	bus_dmamap_callback2_t* callback, void* callback_arg, int flags)
{
	int nsegs, error;
	error = bus_dmamap_load_mbuf_sg(dmat, map, mb, map->segments, &nsegs, flags);

	if (error) {
		(*callback)(callback_arg, map->segments, 0, 0, error);
	} else {
		(*callback)(callback_arg, map->segments, nsegs, mb->m_pkthdr.len,
			error);
	}
	return error;
}


extern "C" void
bus_dmamap_unload(bus_dma_tag_t dmat, bus_dmamap_t map)
{
	if (map == NULL)
		return;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	_unmap_segments(map);
	// SPDX-SnippetEnd

	if (map->buffer_type != bus_dmamap::BUFFER_PROHIBITED)
		map->buffer_type = bus_dmamap::BUFFER_NONE;
	map->buffer = NULL;
}


extern "C" void
bus_dmamap_sync(bus_dma_tag_t dmat, bus_dmamap_t map, bus_dmasync_op_t op)
{
	if (map == NULL)
		return;

	bus_size_t length = 0;
	switch (map->buffer_type) {
		case bus_dmamap::BUFFER_NONE:
		case bus_dmamap::BUFFER_PROHIBITED:
			// Nothing to do.
			return;

		case bus_dmamap::BUFFER_TYPE_SIMPLE:
			length = map->buffer_length;
			break;

		case bus_dmamap::BUFFER_TYPE_MBUF:
			length = map->mbuf->m_pkthdr.len;
			break;

		default:
			panic("unknown buffer type");
	}

	bus_dmamap_sync_etc(dmat, map, 0, length, op);
}


extern "C" void
bus_dmamap_sync_etc(bus_dma_tag_t dmat, bus_dmamap_t map,
	bus_addr_t offset, bus_size_t length, bus_dmasync_op_t op)
{
	if (map == NULL)
		return;

	if ((op & BUS_DMASYNC_PREWRITE) != 0) {
		// "Pre-write": after CPU writes, before device reads.
		switch (map->buffer_type) {
			case bus_dmamap::BUFFER_NONE:
			case bus_dmamap::BUFFER_PROHIBITED:
				// Nothing to do.
				break;

			case bus_dmamap::BUFFER_TYPE_SIMPLE:
				KASSERT((offset + length) <= map->buffer_length, ("mis-sized sync"));
				memcpy((caddr_t)map->bounce_buffer + offset,
					(caddr_t)map->buffer + offset, length);
				break;

			case bus_dmamap::BUFFER_TYPE_MBUF:
				m_copydata(map->mbuf, offset, length,
					(caddr_t)map->bounce_buffer + offset);
				break;

			default:
				panic("unknown buffer type");
		}

		memory_write_barrier();
	}

	if ((op & BUS_DMASYNC_POSTREAD) != 0) {
		// "Post-read": after device writes, before CPU reads.
		memory_read_barrier();

		switch (map->buffer_type) {
			case bus_dmamap::BUFFER_NONE:
			case bus_dmamap::BUFFER_PROHIBITED:
				// Nothing to do.
				break;

			case bus_dmamap::BUFFER_TYPE_SIMPLE:
				KASSERT((offset + length) <= map->buffer_length, ("mis-sized sync"));
				memcpy((caddr_t)map->buffer + offset,
					(caddr_t)map->bounce_buffer + offset, length);
				break;

			case bus_dmamap::BUFFER_TYPE_MBUF:
				m_copyback(map->mbuf, offset, length,
					(caddr_t)map->bounce_buffer + offset);
				break;

			default:
				panic("unknown buffer type");
		}
	}
}
