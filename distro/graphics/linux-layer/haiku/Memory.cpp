/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Physical pages of Haiku's kernel, and places in its address space where
	chosen pages can be seen, for lx/haiku.h and r5_layer_haiku.h.
*/


#include <new>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>

#include <arch_kernel.h>
#include <debug.h>
#include <heap.h>
#include <lock.h>
#include <low_resource_manager.h>
#include <util/AutoLock.h>
#include <util/iovec_support.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMTranslationMap.h>
#include <vm/vm.h>
#include <vm/vm_page.h>
#include <vm/vm_priv.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>


#ifndef __x86_64__
#	error "only written for x86_64: the kernel sees all memory at one place"
#endif


/*!	A part of the kernel's address space that gets pages bit by bit. An area
	has all its pages from the start, or takes one when it is touched, which
	is too late for a table that is read with a lock held.
*/
struct Reservation {
	// pages that belong to it and go with it
	struct Pages {
		Pages*			next;
		unsigned long	count;
		page_num_t		frames[0];
	};

	Reservation*	next;
	addr_t			base;
	size_t			size;
	Pages*			pages;
};


static const int kLinuxENOMEM = 12;
static const int kLinuxEINVAL = 22;

static const uint32 kProtection = B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA;
static const char* const kMappedName = LX_HAIKU_VMAP_NAME;
static const char* const kMappedTypeName = LX_HAIKU_VMAP_NAME ", own type";

// The layer has one, for its table of pages.
static Reservation* sReservations;
static mutex sReservationsLock = MUTEX_INITIALIZER("linux layer reservations");


/*!	The reservation that starts at \a base. With \a remove it is the caller's
	alone from then on.
*/
static Reservation*
find_reservation(const void* base, bool remove)
{
	MutexLocker locker(sReservationsLock);
	Reservation** link = &sReservations;
	while (*link != NULL && (*link)->base != reinterpret_cast<addr_t>(base))
		link = &(*link)->next;

	Reservation* reservation = *link;
	if (reservation != NULL && remove)
		*link = reservation->next;
	return reservation;
}


static void
free_pages(Reservation::Pages* pages)
{
	for (unsigned long i = 0; i < pages->count; i++)
		lx_haiku_frames_free(pages->frames[i], 1);
	free(pages);
}


// #pragma mark - physical pages


/*!	Never waits for memory: the layer first asks the drivers to give some back,
	and Haiku's own call for a run of pages waits until there are enough. The
	pages count as memory in use, like an area's; without that, programs get
	promises that Haiku cannot keep.
*/
void*
lx_haiku_pages_alloc(unsigned long count, unsigned long long maxAddress,
	int clear, unsigned long long* _physical)
{
	const uint64 size = static_cast<uint64>(count) * B_PAGE_SIZE;
	uint32 flags = PAGE_STATE_WIRED;
	if (clear != 0)
		flags |= VM_PAGE_ALLOC_CLEAR;

	if (count == 0 || count > UINT32_MAX
		|| vm_try_reserve_memory(size, VM_PRIORITY_USER, 0) != B_OK) {
		return NULL;
	}

	vm_page* page = NULL;
	vm_page_reservation reservation;
	if (vm_page_try_reserve_pages(&reservation, count, VM_PRIORITY_USER)) {
		if (count == 1 && maxAddress == 0) {
			page = vm_page_allocate_page(&reservation, flags);
			vm_page_unreserve_pages(&reservation);
		} else {
			// It makes a reservation of its own. The pages are there now;
			// when others take them first, it waits for a moment after all.
			vm_page_unreserve_pages(&reservation);

			physical_address_restrictions restrictions = {};
			restrictions.high_address = maxAddress;
			// Linux aligns such a run to its own size
			if ((count & (count - 1)) == 0)
				restrictions.alignment = size;
			page = vm_page_allocate_page_run(flags, count, &restrictions,
				VM_PRIORITY_USER);
		}
	}
	if (page == NULL) {
		vm_unreserve_memory(size);
		return NULL;
	}

	// any thread may give them back
	for (unsigned long i = 0; i < count; i++)
		DEBUG_PAGE_ACCESS_END(&page[i]);
	*_physical = static_cast<uint64>(page->physical_page_number) * B_PAGE_SIZE;
	return page;
}


/*!	Few free pages are nothing special while a program copies a large file: the
	page daemon takes them back from the file cache. It looks at least once a
	second. The driver holds its locks meanwhile, so a thread that is being
	killed does not wait.
*/
int
lx_haiku_pages_wait(unsigned long count)
{
	if (count == 0 || count > vm_page_num_pages())
		return 0;

	const bigtime_t deadline = system_time() + 2000000;
	vm_page_reservation reservation;
	while (!vm_page_try_reserve_pages(&reservation, count, VM_PRIORITY_USER)) {
		if (system_time() >= deadline || lx_haiku_signal_pending(1))
			return 0;
		low_resource(B_KERNEL_RESOURCE_PAGES, count, B_RELATIVE_TIMEOUT, 50000);
		snooze(5000);
	}
	vm_page_unreserve_pages(&reservation);
	return 1;
}


void
lx_haiku_frames_free(unsigned long frame, unsigned long count)
{
	for (unsigned long i = 0; i < count; i++) {
		vm_page* page = vm_lookup_page(frame + i);
		if (page == NULL) {
			panic("linux layer: frame %#lx is no memory", frame + i);
			return;
		}
		DEBUG_PAGE_ACCESS_START(page);
		vm_page_free(NULL, page);
	}
	vm_unreserve_memory(static_cast<uint64>(count) * B_PAGE_SIZE);
}


unsigned long long
lx_haiku_total_pages(void)
{
	return vm_page_num_pages();
}


unsigned long long
lx_haiku_ram_frames(void)
{
	return (vm_page_max_address() + 1) / B_PAGE_SIZE;
}


void*
lx_haiku_physical_map(void)
{
	return reinterpret_cast<void*>(KERNEL_PMAP_BASE);
}


// #pragma mark - address space that gets its pages later


void*
lx_haiku_reserve(unsigned long size)
{
	if (size == 0 || size % B_PAGE_SIZE != 0)
		return NULL;

	Reservation* reservation = new(std::nothrow) Reservation;
	if (reservation == NULL)
		return NULL;

	void* base = NULL;
	if (vm_reserve_address_range(VMAddressSpace::KernelID(), &base,
			B_ANY_KERNEL_ADDRESS, size, 0) != B_OK) {
		delete reservation;
		return NULL;
	}
	reservation->base = reinterpret_cast<addr_t>(base);
	reservation->size = size;
	reservation->pages = NULL;

	MutexLocker locker(sReservationsLock);
	reservation->next = sReservations;
	sReservations = reservation;
	return base;
}


int
lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size)
{
	Reservation* reservation = find_reservation(base, false);
	if (reservation == NULL || size == 0 || offset % B_PAGE_SIZE != 0
		|| size % B_PAGE_SIZE != 0 || offset > reservation->size
		|| size > reservation->size - offset) {
		return -kLinuxEINVAL;
	}

	const unsigned long count = size / B_PAGE_SIZE;
	Reservation::Pages* pages = static_cast<Reservation::Pages*>(
		malloc_etc(sizeof(Reservation::Pages) + count * sizeof(page_num_t),
			HEAP_DONT_WAIT_FOR_MEMORY));
	if (pages == NULL)
		return -kLinuxENOMEM;

	for (pages->count = 0; pages->count < count; pages->count++) {
		unsigned long long physical;
		if (lx_haiku_pages_alloc(1, 0, true, &physical) == NULL) {
			free_pages(pages);
			return -kLinuxENOMEM;
		}
		pages->frames[pages->count] = physical / B_PAGE_SIZE;
	}

	// The reservation is for the page tables of the processor.
	VMTranslationMap* map = VMAddressSpace::Kernel()->TranslationMap();
	const addr_t address = reservation->base + offset;
	vm_page_reservation tables;
	if (!vm_page_try_reserve_pages(&tables,
			map->MaxPagesNeededToMap(address, address + (size - 1)),
			VM_PRIORITY_SYSTEM)) {
		free_pages(pages);
		return -kLinuxENOMEM;
	}
	map->Lock();
	for (unsigned long i = 0; i < count; i++) {
		map->Map(address + i * B_PAGE_SIZE,
			static_cast<phys_addr_t>(pages->frames[i]) * B_PAGE_SIZE,
			kProtection, B_WRITE_BACK_MEMORY, &tables);
	}
	map->Unlock();
	vm_page_unreserve_pages(&tables);

	MutexLocker locker(sReservationsLock);
	pages->next = reservation->pages;
	reservation->pages = pages;
	return 0;
}


void
lx_haiku_reserve_free(void* base)
{
	Reservation* reservation = find_reservation(base, true);
	if (reservation == NULL) {
		dprintf("linux layer: nothing is reserved at %p\n", base);
		return;
	}

	VMTranslationMap* map = VMAddressSpace::Kernel()->TranslationMap();
	map->Lock();
	map->Unmap(reservation->base,
		reservation->base + (reservation->size - 1));
	map->Unlock();
		// no processor knows the pages any more after this

	Reservation::Pages* pages = reservation->pages;
	while (pages != NULL) {
		Reservation::Pages* next = pages->next;
		free_pages(pages);
		pages = next;
	}
	vm_unreserve_address_range(VMAddressSpace::KernelID(), base,
		reservation->size);
	delete reservation;
}


// #pragma mark - pages at another place


/*!	Gives an area of vm_map_physical_memory_vecs() another type of memory. That
	call takes only the usual type. vm_set_area_page_memory_type() also changes
	the kernel's own map of these pages, so that no page has two types
	(docs/KERNEL.md). It therefore refuses a page that has a third type somewhere
	else already. It leaves the area empty: it knows only the pages of
	an area with memory of its own.
*/
static status_t
set_mapped_type(area_id area, addr_t base, const unsigned long long* physical,
	unsigned long count, uint32 type)
{
	status_t status = vm_set_area_page_memory_type(area, type);
	if (status != B_OK)
		return status;

	VMTranslationMap* map = VMAddressSpace::Kernel()->TranslationMap();
	vm_page_reservation tables;
	vm_page_reserve_pages(&tables,
		map->MaxPagesNeededToMap(base, base + (count * B_PAGE_SIZE - 1)),
		VM_PRIORITY_SYSTEM);
	map->Lock();
	for (unsigned long i = 0; i < count; i++) {
		map->Map(base + i * B_PAGE_SIZE, physical[i], kProtection, type,
			&tables);
	}
	map->Unlock();
	vm_page_unreserve_pages(&tables);
	return B_OK;
}


void*
lx_haiku_vmap(const unsigned long long* physical, unsigned long count,
	int type)
{
	if (count == 0 || count > UINT32_MAX)
		return NULL;

	generic_io_vec* vecs
		= static_cast<generic_io_vec*>(malloc(count * sizeof(generic_io_vec)));
	if (vecs == NULL)
		return NULL;
	for (unsigned long i = 0; i < count; i++) {
		vecs[i].base = physical[i];
		vecs[i].length = B_PAGE_SIZE;
	}

	void* address = NULL;
	addr_t size;
	area_id area = vm_map_physical_memory_vecs(VMAddressSpace::KernelID(),
		type == LX_HAIKU_MAP_WB ? kMappedName : kMappedTypeName, &address,
		B_ANY_KERNEL_ADDRESS, &size, kProtection, vecs, count);
	free(vecs);
	if (area < 0)
		return NULL;

	if (type != LX_HAIKU_MAP_WB) {
		status_t status = set_mapped_type(area,
			reinterpret_cast<addr_t>(address), physical, count,
			type == LX_HAIKU_MAP_WC ? B_WRITE_COMBINING_MEMORY
				: B_UNCACHED_MEMORY);
		if (status != B_OK) {
			dprintf("linux layer: no %s mapping: %s\n",
				type == LX_HAIKU_MAP_WC ? "write-combined" : "uncached",
				strerror(status));
			delete_area(area);
			return NULL;
		}
	}
	return address;
}


void
lx_haiku_vunmap(void* address)
{
	area_id area = area_for(address);
	area_info info;
	if (area < 0 || get_area_info(area, &info) != B_OK
		|| info.address != address || (strcmp(info.name, kMappedName) != 0
			&& strcmp(info.name, kMappedTypeName) != 0)) {
		dprintf("linux layer: nothing is mapped at %p\n", address);
		return;
	}

	if (strcmp(info.name, kMappedTypeName) == 0) {
		// The kernel's own map gets the usual type back. Deleting the area
		// does not do that when its memory is not its own. 0 is that type, too,
		// and says that the area has none of its own. With B_WRITE_BACK_MEMORY
		// delete_area() looks for an MTRR that it never had.
		status_t status = vm_set_area_page_memory_type(area, 0);
		if (status != B_OK) {
			dprintf("linux layer: %p keeps its type of memory: %s\n", address,
				strerror(status));
		}
	}
	delete_area(area);
}


// #pragma mark - start and end


int
lx_haiku_init(const char* driver)
{
	if (vm_page_max_address() >= KERNEL_PMAP_SIZE) {
		dprintf("linux layer: more memory than the kernel's map of it\n");
		return -kLinuxENOMEM;
	}

	int error = lx_haiku_pci_init();
	if (error != 0)
		return error;
	error = lx_haiku_dma_init(driver);
	if (error != 0)
		lx_haiku_pci_exit();
	return error;
}


void
lx_haiku_exit(void)
{
	int left = lx_haiku_tasks_free();
	if (left != 0)
		dprintf("linux layer: %d threads were never stopped\n", left);
	lx_haiku_dma_exit();
	lx_haiku_pci_exit();
}
