/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Physical pages of Haiku's kernel, and places in its address space where
 * chosen pages can be seen, for lx/haiku.h and r5_layer_haiku.h.
 */

#include <new>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>

#include <arch_kernel.h>
#include <debug.h>
#include <lock.h>
#include <util/AutoLock.h>
#include <vm/vm.h>
#include <vm/vm_page.h>
#include <vm/vm_priv.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMTranslationMap.h>

#include <lx/haiku.h>
#include <r5_layer_haiku.h>


#ifndef __x86_64__
#	error "only written for x86_64: the kernel sees all memory at one place"
#endif


static const int kLinuxENOMEM = 12;
static const int kLinuxEINVAL = 22;

static const size_t kCacheLine = 64;


/*	A part of the kernel's address space with chosen pages in it. Haiku's
	vm_map_physical_memory_vecs() makes an area of scattered pages, but refuses
	every type of memory except the usual one, and a card needs others. So the
	address space is reserved and the pages are put in here. */
struct Window {
	// pages that belong to the window and go with it
	struct Pages {
		Pages*			next;
		unsigned long	count;
		page_num_t		frames[0];
	};

	Window*	next;
	addr_t	base;
	size_t	size;
	Pages*	pages;
};


static const uint32 kWindowBuckets = 256;
static Window* sWindows[kWindowBuckets];
static mutex sWindowsLock = MUTEX_INITIALIZER("linux layer windows");


static inline uint32
window_bucket(addr_t base)
{
	return (base / B_PAGE_SIZE) % kWindowBuckets;
}


static Window*
create_window(size_t size)
{
	Window* window = new(std::nothrow) Window;
	if (window == NULL)
		return NULL;

	void* base = NULL;
	if (vm_reserve_address_range(VMAddressSpace::KernelID(), &base,
			B_ANY_KERNEL_ADDRESS, size, 0) != B_OK) {
		delete window;
		return NULL;
	}
	window->base = (addr_t)base;
	window->size = size;
	window->pages = NULL;

	MutexLocker locker(sWindowsLock);
	const uint32 bucket = window_bucket(window->base);
	window->next = sWindows[bucket];
	sWindows[bucket] = window;
	return window;
}


/*	The window that starts there; "remove" makes it the caller's alone. */
static Window*
find_window(const void* base, bool remove)
{
	MutexLocker locker(sWindowsLock);
	Window** link = sWindows + window_bucket((addr_t)base);
	while (*link != NULL && (*link)->base != (addr_t)base)
		link = &(*link)->next;
	Window* window = *link;
	if (window != NULL && remove)
		*link = window->next;
	return window;
}


/*	Shows "count" pages from "offset" on. Nothing may be there yet. */
template<typename Physical>
static bool
fill_window(Window* window, size_t offset, const Physical& physical,
	unsigned long count, uint32 memoryType)
{
	VMTranslationMap* map = VMAddressSpace::Kernel()->TranslationMap();
	addr_t address = window->base + offset;

	// for the page tables; none is needed when they are there already
	vm_page_reservation reservation;
	if (!vm_page_try_reserve_pages(&reservation,
			map->MaxPagesNeededToMap(address,
				address + (count * B_PAGE_SIZE - 1)),
			VM_PRIORITY_SYSTEM)) {
		return false;
	}
	map->Lock();
	for (unsigned long i = 0; i < count; i++) {
		map->Map(address + i * B_PAGE_SIZE, physical(i),
			B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, memoryType,
			&reservation);
	}
	map->Unlock();
	vm_page_unreserve_pages(&reservation);
	return true;
}


static void
delete_window(Window* window)
{
	VMTranslationMap* map = VMAddressSpace::Kernel()->TranslationMap();
	map->Lock();
	map->Unmap(window->base, window->base + (window->size - 1));
	map->Unlock();
		// no processor knows the pages any more after this

	while (Window::Pages* pages = window->pages) {
		window->pages = pages->next;
		for (unsigned long i = 0; i < pages->count; i++)
			lx_haiku_frames_free(pages->frames[i], 1);
		free(pages);
	}
	vm_unreserve_address_range(VMAddressSpace::KernelID(),
		(void*)window->base, window->size);
	delete window;
}


/*	What the processor still holds of these pages goes to memory. A page that
	was just cleared is in the cache; written back later, it would land on top
	of what came in past the cache. */
static void
flush_page(phys_addr_t physical)
{
	const uint8* page = (const uint8*)(KERNEL_PMAP_BASE + physical);
	for (size_t offset = 0; offset < B_PAGE_SIZE; offset += kCacheLine)
		asm volatile("clflush %0" : : "m" (page[offset]));
}


// #pragma mark - physical pages


/*	Never waits for memory: the layer first asks the drivers to give some back,
	and Haiku's own call for a run of pages waits until there are enough. The
	pages count as memory in use, like an area's; without that, programs get
	promises that Haiku cannot keep. */
void*
lx_haiku_pages_alloc(unsigned long count, unsigned long long maxAddress,
	int clear, unsigned long long* _physical)
{
	const uint64 size = (uint64)count * B_PAGE_SIZE;
	const uint32 flags = PAGE_STATE_WIRED | (clear ? VM_PAGE_ALLOC_CLEAR : 0);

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
	*_physical = (uint64)page->physical_page_number * B_PAGE_SIZE;
	return page;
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
	vm_unreserve_memory((uint64)count * B_PAGE_SIZE);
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
	return (void*)KERNEL_PMAP_BASE;
}


// #pragma mark - address space


void*
lx_haiku_reserve(unsigned long size)
{
	if (size == 0 || size % B_PAGE_SIZE != 0)
		return NULL;
	Window* window = create_window(size);
	return window != NULL ? (void*)window->base : NULL;
}


int
lx_haiku_reserve_back(void* base, unsigned long offset, unsigned long size)
{
	Window* window = find_window(base, false);
	if (window == NULL || size == 0 || (offset | size) % B_PAGE_SIZE != 0
		|| offset > window->size || size > window->size - offset) {
		return -kLinuxEINVAL;
	}

	const unsigned long count = size / B_PAGE_SIZE;
	Window::Pages* pages = (Window::Pages*)malloc(sizeof(Window::Pages)
		+ count * sizeof(page_num_t));
	if (pages == NULL)
		return -kLinuxENOMEM;

	for (pages->count = 0; pages->count < count; pages->count++) {
		unsigned long long physical;
		if (lx_haiku_pages_alloc(1, 0, true, &physical) == NULL)
			break;
		pages->frames[pages->count] = physical / B_PAGE_SIZE;
	}
	if (pages->count < count
		|| !fill_window(window, offset,
			[pages](unsigned long i) {
				return (phys_addr_t)pages->frames[i] * B_PAGE_SIZE;
			}, count, B_WRITE_BACK_MEMORY)) {
		for (unsigned long i = 0; i < pages->count; i++)
			lx_haiku_frames_free(pages->frames[i], 1);
		free(pages);
		return -kLinuxENOMEM;
	}

	MutexLocker locker(sWindowsLock);
	pages->next = window->pages;
	window->pages = pages;
	return 0;
}


void
lx_haiku_reserve_free(void* base)
{
	Window* window = find_window(base, true);
	if (window != NULL)
		delete_window(window);
	else
		dprintf("linux layer: nothing is reserved at %p\n", base);
}


void*
lx_haiku_vmap(const unsigned long long* physical, unsigned long count,
	int type)
{
	const uint32 memoryType = type == LX_HAIKU_MAP_WB ? B_WRITE_BACK_MEMORY
		: type == LX_HAIKU_MAP_WC ? B_WRITE_COMBINING_MEMORY
		: B_UNCACHED_MEMORY;

	if (count == 0 || count > SIZE_MAX / B_PAGE_SIZE)
		return NULL;
	Window* window = create_window(count * B_PAGE_SIZE);
	if (window == NULL)
		return NULL;

	if (type != LX_HAIKU_MAP_WB) {
		memory_full_barrier();
		for (unsigned long i = 0; i < count; i++) {
			// only RAM has a place in the kernel's map of all memory
			if (vm_lookup_page(physical[i] / B_PAGE_SIZE) != NULL)
				flush_page(physical[i]);
		}
		memory_full_barrier();
	}
	if (!fill_window(window, 0,
			[physical](unsigned long i) { return (phys_addr_t)physical[i]; },
			count, memoryType)) {
		delete_window(find_window((void*)window->base, true));
		return NULL;
	}
	return (void*)window->base;
}


void
lx_haiku_vunmap(void* address)
{
	Window* window = find_window(address, true);
	if (window != NULL)
		delete_window(window);
	else
		dprintf("linux layer: nothing is mapped at %p\n", address);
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
	if (error == 0) {
		error = lx_haiku_dma_init(driver);
		if (error != 0)
			lx_haiku_pci_exit();
	}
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
