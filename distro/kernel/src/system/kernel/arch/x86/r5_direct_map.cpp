/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * AMD64 only. A write-combined RAM mapping must not keep a write-back
 * translation of the same page in the kernel physical map (Intel SDM vol. 3,
 * memory-type aliasing; AMD APM vol. 2). This is the per-buffer path of
 * Linux set_pages_array_wc() in arch/x86/mm/pat/set_memory.c, batched per
 * call: split every 2 MiB direct-map page the call needs with unchanged
 * attributes, shoot the TLB down, change the 4 KiB entries, shoot the TLB
 * down again, and restore write-back on the last release. A 2 MiB entry
 * comes back only after that second shootdown, and its table is freed only
 * after a third. A CPU never holds a 2 MiB and a 4 KiB translation of one
 * address with different types (Linux __split_large_page()). A TTM-style pool
 * (drivers/gpu/drm/ttm/ttm_pool.c) still needs that change when it fills,
 * and must not return a write-combined page to the general allocator.
 * ARM64, RISC-V and 32-bit x86 keep the empty hooks in vm.cpp.
 */


#include <new>
#include <stdlib.h>
#include <string.h>

#include <KernelExport.h>

#include <vm/vm.h>
#include <vm/vm_page.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMArea.h>
#include <vm/VMCache.h>

#include <arch/cpu.h>
#include <arch/vm.h>
#include <arch/x86/arch_kernel.h>
#include <heap.h>
#include <r5_oom.h>
#include <smp.h>
#include <thread.h>
#include <util/AutoLock.h>
#include <util/ThreadAutoLock.h>

#ifdef __x86_64__
#include "paging/64bit/paging.h"
#include "paging/64bit/X86PagingMethod64Bit.h"
#include "paging/64bit/X86PagingStructures64Bit.h"
#include "paging/64bit/X86VMTranslationMap64Bit.h"
#endif


#ifdef __x86_64__

struct r5_ref {
	phys_addr_t	page;
	uint32		count;
	uint32		type;
	uint32		state;
};

enum {
	kSlotEmpty = 0,
	kSlotLive = 1,
	kSlotTomb = 2
};

// The table of pages is not made smaller than this (96 KiB).
static const uint32 kSmallestShrunkTable = 4096;

struct r5_direct_job {
	phys_addr_t*		pages;
	uint8*				created;
	uint32				capacity;
	uint32				count;
	uint32				tables;
	vm_page_reservation	reservation;
	bool				reserved;
	bool				filled;

	r5_direct_job()
		:
		pages(NULL),
		created(NULL),
		capacity(0),
		count(0),
		tables(0),
		reserved(false),
		filled(false)
	{
		// KDEBUG gives vm_page_reservation a constructor, so memset of this
		// job is a hard error (-Wclass-memaccess). The constructor zeroes
		// count only in that build; set it here for both.
		reservation.count = 0;
	}
};


static void
r5_direct_job_free(r5_direct_job* job)
{
	if (job == NULL)
		return;
	// The debug destructor of vm_page_reservation asserts count == 0.
	job->~r5_direct_job();
	free(job);
}

struct r5_owned_table {
	phys_addr_t	phys;
	uint16		active;
};

struct r5_collapsed_list {
	static const uint32 kCap = 32;
	phys_addr_t	tables[kCap];
	uint32		count;
};

static r5_ref* sRefs = NULL;
static uint32 sRefSlots = 0;
static uint32 sRefLive = 0;
static uint32 sRefTombs = 0;
static uint32 sRefReserved = 0;
static r5_owned_table* sOwned = NULL;
static uint32 sOwnedCount = 0;
static uint32 sOwnedSlots = 0;
static uint32 sOwnedReserved = 0;
static mutex sDirectLock = MUTEX_INITIALIZER("r5 direct map");
// The self-test counts the shootdowns of each apply. sShootdowns only
// changes under sDirectLock.
static int32 sShootdowns = 0;
static int32 sTrace = 0;
static int32 sTraceMax = 0;


static uint32
r5_ref_index(phys_addr_t page, uint32 slots)
{
	return (uint32)(page * 0x9E3779B1u) & (slots - 1);
}


static status_t
r5_ref_account(uint32 pages, uint32 tables)
{
	if (pages > UINT32_MAX - sRefReserved)
		return B_NO_MEMORY;
	if (tables > UINT32_MAX - sOwnedReserved)
		return B_NO_MEMORY;
	sRefReserved += pages;
	sOwnedReserved += tables;
	return B_OK;
}


static void
r5_ref_unaccount(uint32 pages, uint32 tables)
{
	if (sRefReserved >= pages)
		sRefReserved -= pages;
	else
		sRefReserved = 0;
	if (sOwnedReserved >= tables)
		sOwnedReserved -= tables;
	else
		sOwnedReserved = 0;
}


//!	\a pages is what the table has to hold. The caller holds sDirectLock.
static bool
r5_refs_too_large(uint64 pages)
{
	return sRefSlots > kSmallestShrunkTable && pages * 8 < sRefSlots;
}


/*!	The hash has to hold every live page plus every page a prepare has
 *	reserved but not inserted yet. malloc runs without sDirectLock: the
 *	caller of apply() already holds the address-space write lock, and the
 *	kernel heap takes that same lock when it grows.
 *	The table has two to four slots of 24 bytes for each page when it grows:
 *	12 MiB for 1 GiB of write-combined memory. Once less than one slot in
 *	eight is needed, the next prepare makes it smaller, with four to eight
 *	slots for each page. So it can hold twice as many again before it grows.
 */
static status_t
r5_ensure_refs(uint32 heapFlags)
{
	for (;;) {
		uint32 need = 16;
		bool enough = false;
		{
			MutexLocker locker(sDirectLock);
			uint64 sum = (uint64)sRefLive + (uint64)sRefReserved;
			if (sum > 0x40000000u)
				return B_NO_MEMORY;
			uint32 twice = (uint32)(sum * 2);
			if (twice > need)
				need = twice;
			bool needRehash = sRefSlots > 0 && sRefTombs > (sRefSlots / 4);
			bool tooLarge = r5_refs_too_large(sum);
			enough = sRefSlots >= need;
			if (enough && !needRehash && !tooLarge)
				return B_OK;
			if (tooLarge)
				need = max_c((uint32)(sum * 4), kSmallestShrunkTable);
			else if (needRehash && sRefSlots > need)
				need = sRefSlots;
		}

		uint32 slots = 16;
		while (slots < need) {
			if (slots > 0x40000000u)
				return B_NO_MEMORY;
			slots <<= 1;
		}

		r5_ref* grown = (r5_ref*)malloc_etc(sizeof(r5_ref) * slots, heapFlags);
		if (grown == NULL) {
			// The table that is there has room for every page.
			return enough ? B_OK : B_NO_MEMORY;
		}
		memset(grown, 0, sizeof(r5_ref) * slots);

		r5_ref* retired = NULL;
		bool publish = false;
		bool done = false;
		bool retry = false;
		{
			MutexLocker locker(sDirectLock);
			uint64 sum = (uint64)sRefLive + (uint64)sRefReserved;
			if (sum > 0x40000000u) {
				retired = grown;
			} else {
				uint32 needNow = (uint32)(sum * 2);
				if (needNow < 16)
					needNow = 16;
				bool needRehash = sRefSlots > 0 && sRefTombs > (sRefSlots / 4);
				if (sRefSlots >= needNow && !needRehash
					&& !r5_refs_too_large(sum)) {
					retired = grown;
					done = true;
				} else if (slots < needNow) {
					retired = grown;
					retry = true;
				} else {
					for (uint32 i = 0; i < sRefSlots; i++) {
						if (sRefs[i].state != kSlotLive)
							continue;
						uint32 slot = r5_ref_index(sRefs[i].page, slots);
						while (grown[slot].state == kSlotLive)
							slot = (slot + 1) & (slots - 1);
						grown[slot] = sRefs[i];
					}
					retired = sRefs;
					sRefs = grown;
					sRefSlots = slots;
					sRefTombs = 0;
					publish = true;
				}
			}
		}
		free(retired);
		if (publish || done)
			return B_OK;
		if (!retry)
			return B_NO_MEMORY;
	}
}


static status_t
r5_ensure_owned(uint32 heapFlags)
{
	for (;;) {
		uint32 need = 0;
		{
			MutexLocker locker(sDirectLock);
			uint64 sum = (uint64)sOwnedCount + (uint64)sOwnedReserved;
			if (sum > 0x40000000u)
				return B_NO_MEMORY;
			need = (uint32)sum;
			if (sOwnedSlots >= need)
				return B_OK;
		}

		r5_owned_table* grown
			= (r5_owned_table*)malloc_etc(sizeof(r5_owned_table) * need,
				heapFlags);
		if (grown == NULL)
			return B_NO_MEMORY;

		r5_owned_table* retired = NULL;
		bool publish = false;
		bool done = false;
		bool retry = false;
		{
			MutexLocker locker(sDirectLock);
			uint64 sum = (uint64)sOwnedCount + (uint64)sOwnedReserved;
			if (sum > 0x40000000u)
				retired = grown;
			else {
				uint32 needNow = (uint32)sum;
				if (sOwnedSlots >= needNow) {
					retired = grown;
					done = true;
				} else if (need < needNow) {
					retired = grown;
					retry = true;
				} else {
					if (sOwnedCount > 0) {
						memcpy(grown, sOwned,
							sizeof(r5_owned_table) * sOwnedCount);
					}
					retired = sOwned;
					sOwned = grown;
					sOwnedSlots = need;
					publish = true;
				}
			}
		}
		free(retired);
		if (publish || done)
			return B_OK;
		if (!retry)
			return B_NO_MEMORY;
	}
}


static r5_ref*
r5_ref_find(phys_addr_t page, bool insert)
{
	if (sRefSlots == 0)
		return NULL;

	uint32 mask = sRefSlots - 1;
	uint32 slot = r5_ref_index(page, sRefSlots);
	r5_ref* tomb = NULL;
	for (uint32 n = 0; n < sRefSlots; n++) {
		r5_ref* entry = &sRefs[slot];
		if (entry->state == kSlotEmpty) {
			if (!insert)
				return NULL;
			r5_ref* place = tomb != NULL ? tomb : entry;
			if (tomb != NULL && sRefTombs > 0)
				sRefTombs--;
			place->state = kSlotLive;
			place->page = page;
			place->count = 0;
			place->type = 0;
			sRefLive++;
			return place;
		}
		if (entry->state == kSlotTomb && tomb == NULL)
			tomb = entry;
		else if (entry->state == kSlotLive && entry->page == page)
			return entry;
		slot = (slot + 1) & mask;
	}

	// A full probe that never saw an empty slot still did not find the page.
	// A tombstone from an earlier free is a free slot. Leaving it unused fills
	// the table after one wave of buffers and every later insert fails.
	if (insert && tomb != NULL) {
		if (sRefTombs > 0)
			sRefTombs--;
		tomb->state = kSlotLive;
		tomb->page = page;
		tomb->count = 0;
		tomb->type = 0;
		sRefLive++;
		return tomb;
	}
	return NULL;
}


static void
r5_ref_drop_slot(r5_ref* entry)
{
	entry->state = kSlotTomb;
	sRefTombs++;
	if (sRefLive > 0)
		sRefLive--;
}


static r5_owned_table*
r5_owned_find(phys_addr_t table)
{
	for (uint32 i = 0; i < sOwnedCount; i++) {
		if (sOwned[i].phys == table)
			return &sOwned[i];
	}
	return NULL;
}


static r5_owned_table*
r5_owned_add(phys_addr_t table)
{
	if (sOwnedCount >= sOwnedSlots)
		return NULL;
	r5_owned_table* entry = &sOwned[sOwnedCount++];
	entry->phys = table;
	entry->active = 0;
	return entry;
}


static void
r5_owned_remove(phys_addr_t table)
{
	for (uint32 i = 0; i < sOwnedCount; i++) {
		if (sOwned[i].phys != table)
			continue;
		sOwned[i] = sOwned[sOwnedCount - 1];
		sOwnedCount--;
		return;
	}
}


static void
r5_direct_shootdown()
{
	sShootdowns++;
	smp_broadcast_ici(SMP_MSG_GLOBAL_INVALIDATE_PAGES, 0, 0, 0, NULL,
		SMP_MSG_FLAG_SYNC);
}


static void
r5_free_table(phys_addr_t tablePhys)
{
	vm_page* page = vm_lookup_page(tablePhys / B_PAGE_SIZE);
	if (page == NULL) {
		dprintf("R5 VM: wc direct map leaked table %#" B_PRIxPHYSADDR "\n",
			tablePhys);
		return;
	}
	vm_page_reservation freed;
	freed.count = 0;
	DEBUG_PAGE_ACCESS_START(page);
	vm_page_free_etc(NULL, page, &freed);
	vm_page_unreserve_pages(&freed);
}


static bool
r5_refuse_1gb(X86VMTranslationMap64Bit* kernelMap, addr_t va)
{
	uint64* pml4 = kernelMap->PagingStructures64Bit()->VirtualPMLTop();
	uint64 pml4e = pml4[VADDR_TO_PML4E(va)];
	if ((pml4e & X86_64_PML4E_PRESENT) == 0)
		return false;
	uint64* pdpt = (uint64*)((addr_t)KERNEL_PMAP_BASE
		+ (addr_t)(pml4e & X86_64_PML4E_ADDRESS_MASK));
	uint64 pdpte = pdpt[VADDR_TO_PDPTE(va)];
	if ((pdpte & X86_64_PDPTE_PRESENT) == 0
		|| (pdpte & X86_64_PDPTE_LARGE_PAGE) == 0) {
		return false;
	}
	static int32 sOnce = 0;
	if (atomic_add(&sOnce, 1) == 0) {
		dprintf("R5 VM: wc direct map refuses a 1 GiB physical-map page at %#"
			B_PRIxADDR "\n", va);
	}
	return true;
}


/*!	Step 5, second half. The tables in \a collapsed were replaced by 2 MiB
	entries after the shootdown that followed the last 4 KiB change. A CPU
	can still walk them, so one more shootdown runs before they are freed.
	A call that promoted nothing sends nothing here.
*/
static void
r5_direct_finish_batch(r5_collapsed_list* collapsed)
{
	if (collapsed->count > 0)
		r5_direct_shootdown();
	for (uint32 i = 0; i < collapsed->count; i++)
		r5_free_table(collapsed->tables[i]);
	collapsed->count = 0;
}


static void
r5_direct_trace(const char* what, uint32 pages, int32 before)
{
	if (atomic_get(&sTrace) == 0)
		return;
	int32 used = sShootdowns - before;
	if (used > sTraceMax)
		sTraceMax = used;
	dprintf("R5 VM: wc direct map %s %" B_PRIu32 " pages, %" B_PRId32
		" shootdowns\n", what, pages, used);
}


static bool
r5_direct_ram(phys_addr_t phys)
{
	return phys < KERNEL_PMAP_SIZE
		&& vm_lookup_page(phys / B_PAGE_SIZE) != NULL;
}


static uint64*
r5_direct_pde_locked(X86VMTranslationMap64Bit* kernelMap, addr_t va)
{
	int32 dummy = 0;
	uint64* pde = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		kernelMap->PagingStructures64Bit()->VirtualPMLTop(), va, true,
		false, NULL,
		X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(), dummy);
	if (pde == NULL || (*pde & X86_64_PDE_PRESENT) == 0)
		return NULL;
	return pde;
}


/*!	Step 1. The caller holds sDirectLock and kernelMap->Lock() (with CPU
	pinned). The 2 MiB physical-map page that holds \a phys becomes a table
	of 512 4 KiB entries with the same frames and the same attributes. No
	memory type changes here, so a CPU that still holds the 2 MiB
	translation agrees with the table. The caller shoots the TLB down once,
	after the whole batch, before any 4 KiB type changes (Linux
	__split_large_page() and its flush_tlb_all()).
*/
static status_t
r5_direct_split_locked(X86VMTranslationMap64Bit* kernelMap, phys_addr_t phys,
	vm_page_reservation* reservation, bool* changed)
{
	if (!r5_direct_ram(phys))
		return B_OK;

	addr_t va = (addr_t)KERNEL_PMAP_BASE + (addr_t)phys;
	if (r5_refuse_1gb(kernelMap, va))
		return B_NOT_SUPPORTED;

	uint64* pde = r5_direct_pde_locked(kernelMap, va);
	if (pde == NULL || (*pde & X86_64_PDE_LARGE_PAGE) == 0)
		return B_OK;
	if (reservation == NULL || reservation->count == 0
		|| sOwnedCount >= sOwnedSlots) {
		return B_NO_MEMORY;
	}

	uint64 oldPDE = *pde;
	vm_page* page = vm_page_allocate_page(reservation,
		PAGE_STATE_WIRED | VM_PAGE_ALLOC_CLEAR);
	DEBUG_PAGE_ACCESS_END(page);
	phys_addr_t tablePhys
		= (phys_addr_t)page->physical_page_number * B_PAGE_SIZE;
	uint64* table = (uint64*)((addr_t)KERNEL_PMAP_BASE + (addr_t)tablePhys);

	phys_addr_t basePA = oldPDE & X86_64_PDE_LARGE_ADDRESS_MASK;
	uint64 pteFlags = (oldPDE & (X86_64_PTE_PRESENT | X86_64_PTE_WRITABLE
			| X86_64_PTE_USER | X86_64_PTE_WRITE_THROUGH
			| X86_64_PTE_CACHING_DISABLED | X86_64_PTE_ACCESSED
			| X86_64_PTE_DIRTY | X86_64_PTE_GLOBAL
			| X86_64_PTE_NOT_EXECUTABLE))
		| ((oldPDE & X86_64_PDE_PAT) != 0 ? X86_64_PTE_PAT : 0);
	for (uint32 i = 0; i < k64BitTableEntryCount; i++) {
		table[i] = ((basePA + (phys_addr_t)i * B_PAGE_SIZE)
				& X86_64_PTE_ADDRESS_MASK)
			| pteFlags;
	}
	memory_write_barrier();
	X86PagingMethod64Bit::SetTableEntry(pde,
		(tablePhys & X86_64_PDE_ADDRESS_MASK)
			| X86_64_PDE_PRESENT | X86_64_PDE_WRITABLE | X86_64_PDE_USER);
	*changed = true;
	r5_owned_table* owned = r5_owned_add(tablePhys);
	if (owned != NULL && (oldPDE & X86_64_PDE_MEMORY_TYPE_MASK) != 0)
		owned->active = k64BitTableEntryCount;
	return B_OK;
}


/*!	Step 3, and the write-back store of a release. The caller holds
	sDirectLock and kernelMap->Lock() (with CPU pinned). One 4 KiB entry
	gets \a type. Step 1 has split its 2 MiB page and the TLB was shot down
	after that, so a page that is still a 2 MiB entry here is refused for a
	type that is not write-back. Nothing is promoted here. The caller shoots
	the TLB down after the whole batch.
*/
static status_t
r5_direct_set_type_locked(X86VMTranslationMap64Bit* kernelMap,
	phys_addr_t phys, uint32 type, bool* changed)
{
	if (!r5_direct_ram(phys))
		return B_OK;

	bool toWriteBack = type == 0 || type == B_WRITE_BACK_MEMORY;
	if (toWriteBack)
		arch_vm_flush_memory_type_range((addr_t)phys, B_PAGE_SIZE);

	addr_t va = (addr_t)KERNEL_PMAP_BASE + (addr_t)phys;
	if (r5_refuse_1gb(kernelMap, va))
		return B_NOT_SUPPORTED;

	uint64* pde = r5_direct_pde_locked(kernelMap, va);
	if (pde == NULL)
		return B_OK;

	if ((*pde & X86_64_PDE_LARGE_PAGE) != 0) {
		if (!toWriteBack)
			return B_ERROR;
		uint64 value = (*pde & ~X86_64_PDE_MEMORY_TYPE_MASK)
			| X86PagingMethod64Bit::MemoryTypeToPageDirectoryEntryFlags(
				B_WRITE_BACK_MEMORY);
		if (value != *pde) {
			X86PagingMethod64Bit::SetTableEntry(pde, value);
			*changed = true;
		}
		return B_OK;
	}

	phys_addr_t tablePhys = *pde & X86_64_PDE_ADDRESS_MASK;
	uint64* table = (uint64*)((addr_t)KERNEL_PMAP_BASE + (addr_t)tablePhys);
	r5_owned_table* owned = r5_owned_find(tablePhys);

	uint64* pte = &table[(va >> 12) & (k64BitTableEntryCount - 1)];
	uint64 oldPte = *pte;
	uint64 typeFlags = X86PagingMethod64Bit::MemoryTypeToPageTableEntryFlags(
		toWriteBack ? B_WRITE_BACK_MEMORY : type);
	uint64 value = (oldPte & ~X86_64_PTE_MEMORY_TYPE_MASK) | typeFlags;
	if (value != oldPte) {
		bool wasWb = (oldPte & X86_64_PTE_MEMORY_TYPE_MASK) == 0;
		bool nowWb = (value & X86_64_PTE_MEMORY_TYPE_MASK) == 0;
		X86PagingMethod64Bit::SetTableEntry(pte, value);
		*changed = true;
		if (owned != NULL) {
			if (wasWb && !nowWb)
				owned->active++;
			else if (!wasWb && nowWb && owned->active > 0)
				owned->active--;
		}
	}
	return B_OK;
}


/*!	Step 5, first half. The caller holds sDirectLock and kernelMap->Lock()
	(with CPU pinned), and has shot the TLB down after its last 4 KiB
	change. A table this code allocated whose non-write-back counter is 0
	is checked again in full (present, write-back, one protection,
	contiguous frames from a 2 MiB-aligned base) and replaced by a 2 MiB
	entry. Every CPU now holds only write-back 4 KiB translations for it,
	which agree with that entry. The table goes into \a collapsed and is
	freed by r5_direct_finish_batch() after one more shootdown. When
	\a collapsed is full, the rest stay split as valid write-back tables
	until a later call.
*/
static void
r5_direct_promote_locked(X86VMTranslationMap64Bit* kernelMap,
	r5_collapsed_list* collapsed)
{
	const uint64 kProtMask = X86_64_PTE_PRESENT | X86_64_PTE_WRITABLE
		| X86_64_PTE_USER | X86_64_PTE_GLOBAL | X86_64_PTE_NOT_EXECUTABLE;

	// r5_owned_remove() moves the last entry into the removed slot. Walking
	// down from the end means that entry was already looked at.
	for (uint32 i = sOwnedCount; i-- > 0
			&& collapsed->count < r5_collapsed_list::kCap;) {
		if (sOwned[i].active != 0)
			continue;
		phys_addr_t tablePhys = sOwned[i].phys;
		uint64* table
			= (uint64*)((addr_t)KERNEL_PMAP_BASE + (addr_t)tablePhys);
		phys_addr_t basePA = table[0] & X86_64_PTE_ADDRESS_MASK;
		uint64 prot0 = table[0] & kProtMask;
		bool canCollapse = (prot0 & X86_64_PTE_PRESENT) != 0
			&& (basePA & (2ull * 1024 * 1024 - 1)) == 0
			&& basePA < KERNEL_PMAP_SIZE;
		for (uint32 j = 0; canCollapse && j < k64BitTableEntryCount; j++) {
			uint64 entry = table[j];
			if ((entry & X86_64_PTE_MEMORY_TYPE_MASK) != 0
				|| (entry & kProtMask) != prot0
				|| (entry & X86_64_PTE_ADDRESS_MASK)
					!= basePA + (phys_addr_t)j * B_PAGE_SIZE) {
				canCollapse = false;
			}
		}
		if (!canCollapse)
			continue;

		uint64* pde = r5_direct_pde_locked(kernelMap,
			(addr_t)KERNEL_PMAP_BASE + (addr_t)basePA);
		if (pde == NULL || (*pde & X86_64_PDE_LARGE_PAGE) != 0
			|| (*pde & X86_64_PDE_ADDRESS_MASK) != tablePhys) {
			continue;
		}
		uint64 large = (basePA & X86_64_PDE_LARGE_ADDRESS_MASK)
			| X86_64_PDE_LARGE_PAGE
			| (prot0 & ~X86_64_PTE_PAT)
			| X86_64_PDE_ACCESSED | X86_64_PDE_DIRTY;
		X86PagingMethod64Bit::SetTableEntry(pde, large);
		r5_owned_remove(tablePhys);
		collapsed->tables[collapsed->count++] = tablePhys;
	}
}


static status_t
r5_direct_add(X86VMTranslationMap64Bit* kernelMap, phys_addr_t phys,
	uint32 type, bool* created, bool* changed)
{
	*created = false;
	if (!r5_direct_ram(phys))
		return B_OK;

	r5_ref* entry = r5_ref_find(phys / B_PAGE_SIZE, true);
	if (entry == NULL)
		return B_NO_MEMORY;
	if (entry->count > 0 && entry->type != type) {
		return B_BUSY;
	}
	if (entry->count == 0) {
		status_t status = r5_direct_set_type_locked(kernelMap, phys, type,
			changed);
		if (status != B_OK) {
			r5_ref_drop_slot(entry);
			return status;
		}
		entry->type = type;
	}
	entry->count++;
	*created = true;
	return B_OK;
}


static status_t
r5_direct_drop(X86VMTranslationMap64Bit* kernelMap, phys_addr_t phys,
	bool* created, bool* changed)
{
	*created = false;
	if (!r5_direct_ram(phys))
		return B_OK;

	r5_ref* entry = r5_ref_find(phys / B_PAGE_SIZE, false);
	if (entry == NULL || entry->count == 0)
		return B_OK;
	if (entry->count > 1) {
		entry->count--;
		*created = true;
		return B_OK;
	}

	status_t status = r5_direct_set_type_locked(kernelMap, phys,
		B_WRITE_BACK_MEMORY, changed);
	if (status != B_OK)
		return status;
	entry->count = 0;
	r5_ref_drop_slot(entry);
	*created = true;
	return B_OK;
}


/*!	Steps 1 and 2 for a batch of pages. Returns with the TLB shot down if
	anything was split.
*/
static status_t
r5_direct_split_batch(X86VMTranslationMap64Bit* kernelMap,
	const phys_addr_t* pages, uint32 count, vm_page_reservation* reservation)
{
	status_t status = B_OK;
	bool changed = false;
	kernelMap->Lock();
	{
		ThreadCPUPinner pinner(thread_get_current_thread());
		for (uint32 i = 0; i < count && status == B_OK; i++) {
			status = r5_direct_split_locked(kernelMap, pages[i], reservation,
				&changed);
		}
		memory_write_barrier();
	}
	kernelMap->Unlock();
	if (changed)
		r5_direct_shootdown();
	return status;
}


/*!	Step 5 for one call: promote, then r5_direct_finish_batch() shoots the
	TLB down and frees what was promoted.
*/
static void
r5_direct_promote_batch(X86VMTranslationMap64Bit* kernelMap)
{
	r5_collapsed_list collapsed;
	collapsed.count = 0;
	kernelMap->Lock();
	{
		ThreadCPUPinner pinner(thread_get_current_thread());
		r5_direct_promote_locked(kernelMap, &collapsed);
		memory_write_barrier();
	}
	kernelMap->Unlock();
	r5_direct_finish_batch(&collapsed);
}


/*!	With \a mayWait false it does not wait for the heap, and the wait for the
	tables ends with B_INTERRUPTED when the thread is being killed. For a caller
	that holds locks: without memory it lets go of them and tries again.
*/
static status_t
r5_direct_prepare(size_t bytes, uint32 tables, bool mayWait, void** cookie)
{
	const uint32 heapFlags = mayWait ? 0 : HEAP_DONT_WAIT_FOR_MEMORY;
	if (cookie == NULL)
		return B_BAD_VALUE;
	*cookie = NULL;
	if (bytes < B_PAGE_SIZE)
		return B_OK;

	uint32 pages = (uint32)(bytes / B_PAGE_SIZE);
	if ((size_t)pages != bytes / B_PAGE_SIZE)
		return B_NO_MEMORY;
	if (tables == 0)
		tables = 1;
	if (tables > pages)
		tables = pages;

	// `tables` is the number of 2 MiB direct-map regions the pages fall in.
	// One split consumes one page-table page. Reserving one page per buffer
	// page holds back as much RAM as the buffer.
	void* memory = malloc_etc(sizeof(r5_direct_job), heapFlags);
	if (memory == NULL)
		return B_NO_MEMORY;
	r5_direct_job* job = new(memory) r5_direct_job();
	job->pages = (phys_addr_t*)malloc_etc(sizeof(phys_addr_t) * pages,
		heapFlags);
	job->created = (uint8*)malloc_etc(pages, heapFlags);
	if (job->pages == NULL || job->created == NULL) {
		free(job->pages);
		free(job->created);
		r5_direct_job_free(job);
		return B_NO_MEMORY;
	}
	memset(job->created, 0, pages);
	job->capacity = pages;
	job->count = 0;
	job->tables = tables;
	job->filled = false;
	job->reservation.count = 0;
	if (mayWait)
		vm_page_reserve_pages(&job->reservation, tables, VM_PRIORITY_SYSTEM);
	else if (r5_vm_page_reserve_pages_killable(&job->reservation, tables,
			VM_PRIORITY_USER) != B_OK) {
		free(job->pages);
		free(job->created);
		r5_direct_job_free(job);
		return B_INTERRUPTED;
	}
	job->reserved = true;

	status_t status = B_OK;
	bool accounted = false;
	{
		MutexLocker locker(sDirectLock);
		status = r5_ref_account(pages, tables);
		accounted = status == B_OK;
	}
	if (status == B_OK)
		status = r5_ensure_refs(heapFlags);
	if (status == B_OK)
		status = r5_ensure_owned(heapFlags);
	if (status != B_OK) {
		if (accounted) {
			MutexLocker locker(sDirectLock);
			r5_ref_unaccount(pages, tables);
		}
		vm_page_unreserve_pages(&job->reservation);
		job->reserved = false;
		free(job->pages);
		free(job->created);
		r5_direct_job_free(job);
		return status;
	}

	*cookie = job;
	return B_OK;
}


extern "C" status_t
arch_vm_direct_map_prepare(size_t bytes, uint32 tables, void** cookie)
{
	return r5_direct_prepare(bytes, tables, true, cookie);
}


extern "C" void
arch_vm_direct_map_finish(void* cookie)
{
	r5_direct_job* job = (r5_direct_job*)cookie;
	if (job == NULL)
		return;
	{
		MutexLocker locker(sDirectLock);
		r5_ref_unaccount(job->capacity, job->tables);
	}
	if (job->reserved)
		vm_page_unreserve_pages(&job->reservation);
	free(job->pages);
	free(job->created);
	r5_direct_job_free(job);
}


static status_t
r5_direct_collect(VMArea* area, r5_direct_job* job, uint32* _count)
{
	if (area->Size() / B_PAGE_SIZE > job->capacity)
		return B_NO_MEMORY;

	VMTranslationMap* map = area->address_space->TranslationMap();
	addr_t base = area->Base();
	addr_t end = base + area->Size();
	uint32 count = 0;
	map->Lock();
	for (addr_t va = base; va < end; va += B_PAGE_SIZE) {
		phys_addr_t phys;
		uint32 flags;
		if (map->Query(va, &phys, &flags) != B_OK)
			continue;
		// Query() returns B_OK and physical 0 when the page is not present.
		if ((flags & PAGE_PRESENT) == 0)
			continue;
		if (phys >= KERNEL_PMAP_SIZE
			|| vm_lookup_page(phys / B_PAGE_SIZE) == NULL) {
			continue;
		}
		job->pages[count++] = phys;
	}
	map->Unlock();
	*_count = count;
	return B_OK;
}


extern "C" status_t
arch_vm_direct_map_note(VMArea* area, void* cookie)
{
	r5_direct_job* job = (r5_direct_job*)cookie;
	if (job == NULL || area == NULL || job->filled)
		return B_OK;
	status_t status = r5_direct_collect(area, job, &job->count);
	if (status == B_OK)
		job->filled = true;
	return status;
}


extern "C" void
arch_vm_direct_map_flush(void* cookie)
{
	r5_direct_job* job = (r5_direct_job*)cookie;
	if (job == NULL)
		return;
	for (uint32 i = 0; i < job->count; i++) {
		arch_vm_flush_memory_type_range((addr_t)job->pages[i], B_PAGE_SIZE);
	}
}


static void
r5_sfence_one(void* cookie, int cpu)
{
	(void)cookie;
	(void)cpu;
	asm volatile("sfence" ::: "memory");
}


extern "C" void
arch_vm_direct_map_drain(void)
{
	call_all_cpus_sync(&r5_sfence_one, NULL);
}


static status_t
r5_direct_apply(r5_direct_job* job, uint32 type, uint32 oldType)
{
	status_t status = B_OK;
	uint32 count = job->count;

	bool adding = type != 0 && type != B_WRITE_BACK_MEMORY;
	if (!adding && (oldType == 0 || oldType == B_WRITE_BACK_MEMORY))
		return B_OK;

	// sDirectLock is held across all steps, so no other call sees a table
	// between the split and the type change.
	MutexLocker locker(sDirectLock);
	memset(job->created, 0, count);
	X86VMTranslationMap64Bit* kernelMap = static_cast<X86VMTranslationMap64Bit*>(
		VMAddressSpace::Kernel()->TranslationMap());
	int32 shootdowns = sShootdowns;

	// Steps 1 and 2: split with unchanged attributes, one shootdown.
	if (adding) {
		status = r5_direct_split_batch(kernelMap, job->pages, count,
			job->reserved ? &job->reservation : NULL);
	}

	// Step 3: the 4 KiB types (write-back for a release). Nothing is
	// promoted here.
	if (status == B_OK) {
		bool changed = false;
		kernelMap->Lock();
		{
			ThreadCPUPinner pinner(thread_get_current_thread());
			for (uint32 i = 0; i < count; i++) {
				bool created = false;
				if (adding) {
					status = r5_direct_add(kernelMap, job->pages[i], type,
						&created, &changed);
				} else {
					status = r5_direct_drop(kernelMap, job->pages[i],
						&created, &changed);
				}
				job->created[i] = created ? 1 : 0;
				if (status != B_OK) {
					for (uint32 j = 0; j < i; j++) {
						if (job->created[j] == 0)
							continue;
						bool ignored = false;
						if (adding) {
							r5_direct_drop(kernelMap, job->pages[j], &ignored,
								&changed);
						} else {
							r5_direct_add(kernelMap, job->pages[j], oldType,
								&ignored, &changed);
						}
					}
					break;
				}
			}
			memory_write_barrier();
		}
		kernelMap->Unlock();

		// Step 4: one shootdown. The caller then runs clflush
		// (arch_vm_direct_map_flush()) and maps the area.
		if (changed)
			r5_direct_shootdown();
	}

	// Step 5: only a release or a failed add leaves a table without a
	// write-combined entry. Promote after step 4, shoot down, then free.
	if (!adding || status != B_OK)
		r5_direct_promote_batch(kernelMap);

	r5_direct_trace(adding ? "wc apply" : "wb apply", count, shootdowns);
	return status;
}


extern "C" status_t
arch_vm_direct_map_apply(VMArea* area, uint32 type, uint32 oldType, void* cookie)
{
	r5_direct_job* job = (r5_direct_job*)cookie;
	if (job == NULL || area == NULL)
		return B_OK;

	if (!job->filled) {
		status_t status = arch_vm_direct_map_note(area, cookie);
		if (status != B_OK)
			return status;
	}
	return r5_direct_apply(job, type, oldType);
}


/*!	Takes one user of its type from each page. Needs no memory. Nothing maps the
	pages with that type any more, and every CPU has drained its
	write-combining buffers.
*/
static void
r5_direct_release_pages(const phys_addr_t* pages, uint32 count)
{
	static int32 sReleaseFail = 0;

	MutexLocker locker(sDirectLock);
	X86VMTranslationMap64Bit* kernelMap
		= static_cast<X86VMTranslationMap64Bit*>(
			VMAddressSpace::Kernel()->TranslationMap());
	int32 shootdowns = sShootdowns;
	bool changed = false;
	kernelMap->Lock();
	{
		ThreadCPUPinner pinner(thread_get_current_thread());
		for (uint32 i = 0; i < count; i++) {
			bool created = false;
			status_t status = r5_direct_drop(kernelMap, pages[i],
				&created, &changed);
			if (status != B_OK && atomic_add(&sReleaseFail, 1) < 4) {
				dprintf("R5 VM: wc direct map release failed %#"
					B_PRIxPHYSADDR " status 0x%" B_PRIx32 "\n",
					pages[i], (uint32)status);
			}
		}
		memory_write_barrier();
	}
	kernelMap->Unlock();
	// Step 4 of a release: one shootdown for the write-back stores.
	if (changed)
		r5_direct_shootdown();
	// Step 5: promote, one shootdown, then free.
	r5_direct_promote_batch(kernelMap);
	r5_direct_trace("release", count, shootdowns);
}


/*!	For pages that are in no area. With a type that is not write-back each page
	gets one more user of that type; with write-back, or 0, one user goes. The
	last one gives the page its usual type back. Before the first user comes and
	after the last one went, nothing else may map the page. A page that has
	another special type already is refused with B_BUSY, and then nothing
	changed. Pages that are no RAM are left out. Taking a user away cannot fail.
	Drivers call this with their locks held, so adding one does not wait for the
	heap (B_NO_MEMORY), and ends when the thread is being killed (B_INTERRUPTED).
*/
extern "C" status_t
arch_vm_direct_map_set_pages(const phys_addr_t* pages, uint32 count,
	uint32 type)
{
	if (type == 0 || type == B_WRITE_BACK_MEMORY) {
		arch_vm_direct_map_drain();
		r5_direct_release_pages(pages, count);
		return B_OK;
	}
	if (!arch_vm_page_memory_type_supported(type))
		return B_NOT_SUPPORTED;

	// The 2 MiB regions, or more of them when the pages are out of order.
	const phys_addr_t kRegionSize = 2 * 1024 * 1024;
	uint32 ram = 0;
	uint32 tables = 0;
	phys_addr_t lastRegion = ~(phys_addr_t)0;
	for (uint32 i = 0; i < count; i++) {
		if (!r5_direct_ram(pages[i]))
			continue;
		ram++;
		if (pages[i] / kRegionSize != lastRegion) {
			lastRegion = pages[i] / kRegionSize;
			tables++;
		}
	}
	if (ram == 0)
		return B_OK;

	void* cookie;
	status_t status = r5_direct_prepare((size_t)ram * B_PAGE_SIZE, tables,
		false, &cookie);
	if (status != B_OK)
		return status;

	r5_direct_job* job = (r5_direct_job*)cookie;
	for (uint32 i = 0; i < count; i++) {
		if (r5_direct_ram(pages[i]))
			job->pages[job->count++] = pages[i];
	}
	job->filled = true;

	status = r5_direct_apply(job, type, B_WRITE_BACK_MEMORY);
	if (status == B_OK)
		arch_vm_direct_map_flush(cookie);
	arch_vm_direct_map_finish(cookie);
	return status;
}


extern "C" void
arch_vm_direct_map_release_range(VMArea* area, addr_t base, size_t size)
{
	if (area == NULL || size == 0)
		return;
	// A framebuffer or an MMIO area is device memory. Its pages are not in
	// the physical map, so unmapping it must not broadcast sfence or shoot
	// the TLB down. The caller unmaps it. The same is true of a null cache.
	if (area->cache_type == CACHE_TYPE_DEVICE
		|| area->cache_type == CACHE_TYPE_NULL) {
		return;
	}
	uint32 type = area->MemoryType();
	if (type == 0 || type == B_WRITE_BACK_MEMORY)
		return;

	VMTranslationMap* map = area->address_space->TranslationMap();
	addr_t end = base + size;
	// Static 1024-page (4 MiB) scratch buffer avoids heap allocation while the
	// address-space lock is held and collapses a 4 MiB WC release from 96
	// global SMP IPIs (32-page batches) down to 1 unmap + 1 drain + 1 shootdown.
	static mutex sReleaseBufLock = MUTEX_INITIALIZER("r5 wc release buf");
	static const uint32 kReleaseBatch = 1024;
	static phys_addr_t sReleaseBatch[kReleaseBatch];

	MutexLocker bufLocker(sReleaseBufLock);
	for (addr_t va = base; va < end; ) {
		addr_t firstVa = 0;
		addr_t lastVa = 0;
		uint32 count = 0;
		map->Lock();
		for (; count < kReleaseBatch && va < end; va += B_PAGE_SIZE) {
			phys_addr_t phys;
			uint32 flags;
			if (map->Query(va, &phys, &flags) != B_OK)
				continue;
			if ((flags & PAGE_PRESENT) == 0)
				continue;
			if (count == 0)
				firstVa = va;
			lastVa = va;
			sReleaseBatch[count] = phys;
			count++;
		}
		map->Unlock();
		if (count == 0)
			continue;

		// The write-combined area entries go away, every CPU drains its
		// write-combining buffers, and only then does this batch return to
		// write-back. UnmapPages clears PTEs that are no longer present on
		// a second call, so delete_area's later UnmapArea does not free them
		// twice.
		map->UnmapPages(area, firstVa, (lastVa + B_PAGE_SIZE) - firstVa, true);
		arch_vm_direct_map_drain();
		r5_direct_release_pages(sReleaseBatch, count);
	}
}


extern "C" void
arch_vm_direct_map_release(VMArea* area)
{
	if (area == NULL)
		return;
	arch_vm_direct_map_release_range(area, area->Base(), area->Size());
}


extern "C" uint32
r5_wc_count_regions(VMArea* area, void* bits, size_t bitBytes)
{
	if (area == NULL || bits == NULL || bitBytes == 0)
		return 1;
	memset(bits, 0, bitBytes);
	const phys_addr_t kRegion = 0x200000;
	uint32 limit = (uint32)(KERNEL_PMAP_SIZE / kRegion);
	uint32 bitCount = (uint32)(bitBytes * 8);
	if (bitCount < limit)
		limit = bitCount;

	VMTranslationMap* map = area->address_space->TranslationMap();
	addr_t base = area->Base();
	addr_t end = base + area->Size();
	uint32 count = 0;
	bool overflow = false;
	map->Lock();
	for (addr_t va = base; va < end; va += B_PAGE_SIZE) {
		phys_addr_t phys;
		uint32 flags;
		if (map->Query(va, &phys, &flags) != B_OK)
			continue;
		if ((flags & PAGE_PRESENT) == 0 || phys >= KERNEL_PMAP_SIZE)
			continue;
		uint32 region = (uint32)(phys / kRegion);
		if (region >= limit) {
			overflow = true;
			continue;
		}
		uint8* byte = (uint8*)bits + (region >> 3);
		uint8 mask = (uint8)(1u << (region & 7));
		if ((*byte & mask) == 0) {
			*byte |= mask;
			count++;
		}
	}
	map->Unlock();
	if (overflow)
		return (uint32)(area->Size() / B_PAGE_SIZE);
	if (count == 0)
		return 1;
	return count;
}


static status_t
r5_virt_phys(addr_t va, phys_addr_t* _phys)
{
	X86VMTranslationMap64Bit* kernelMap = static_cast<X86VMTranslationMap64Bit*>(
		VMAddressSpace::Kernel()->TranslationMap());
	uint32 flags;
	kernelMap->Lock();
	status_t status = kernelMap->Query(va, _phys, &flags);
	kernelMap->Unlock();
	return status;
}


static status_t
r5_pte_expect(addr_t va, bool wantWc)
{
	X86VMTranslationMap64Bit* kernelMap = static_cast<X86VMTranslationMap64Bit*>(
		VMAddressSpace::Kernel()->TranslationMap());
	int32 dummy = 0;
	kernelMap->Lock();
	if (r5_refuse_1gb(kernelMap, va)) {
		kernelMap->Unlock();
		return B_ERROR;
	}
	uint64* pde = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		kernelMap->PagingStructures64Bit()->VirtualPMLTop(), va, true,
		false, NULL,
		X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(), dummy);
	if (pde == NULL || (*pde & X86_64_PDE_PRESENT) == 0) {
		kernelMap->Unlock();
		return B_ERROR;
	}
	bool large = (*pde & X86_64_PDE_LARGE_PAGE) != 0;
	uint64 entry = *pde;
	if (!large) {
		uint64* table = (uint64*)((addr_t)KERNEL_PMAP_BASE
			+ (addr_t)(*pde & X86_64_PDE_ADDRESS_MASK));
		entry = table[(va >> 12) & (k64BitTableEntryCount - 1)];
	}
	kernelMap->Unlock();

	if (wantWc) {
		if (large || (entry & X86_64_PTE_PAT) == 0)
			return B_ERROR;
		if ((entry & (X86_64_PTE_WRITE_THROUGH | X86_64_PTE_CACHING_DISABLED))
				!= 0) {
			return B_ERROR;
		}
		return B_OK;
	}
	uint64 mask = large
		? X86_64_PDE_MEMORY_TYPE_MASK : X86_64_PTE_MEMORY_TYPE_MASK;
	if ((entry & mask) != 0)
		return B_ERROR;
	return B_OK;
}


static status_t
r5_direct_expect(phys_addr_t phys, bool wantWc)
{
	if (phys >= KERNEL_PMAP_SIZE)
		return B_ERROR;
	return r5_pte_expect((addr_t)KERNEL_PMAP_BASE + (addr_t)phys, wantWc);
}


static uint64
r5_wc_word(uint32 index)
{
	return 0x3141592653589793ULL ^ ((uint64)index << 12);
}


static status_t
r5_wc_fill(addr_t base, size_t bytes, bool check)
{
	uint32 pages = (uint32)(bytes / B_PAGE_SIZE);
	for (uint32 i = 0; i < pages; i++) {
		volatile uint64* word = (volatile uint64*)(base + (addr_t)i * B_PAGE_SIZE);
		uint64 expect = r5_wc_word(i);
		if (!check)
			*word = expect;
		else if (*word != expect)
			return B_ERROR;
	}
	return B_OK;
}


/*!	Readers on the other CPUs. While the test changes a type, each reader
	keeps loading every probed page through the physical map, so its TLB
	holds those translations (2 MiB or 4 KiB) during the change. The test
	writes the pages before it publishes them and does not write them
	again, so every load must return the pattern. sProbeCount and the
	entries below it are written by the test thread only. Retracting sets
	the count to 0 and bumps sProbeGen before any entry is rewritten or a
	page is freed. A reader that sees a wrong value counts it only when
	sProbeGen is unchanged.
*/
struct r5_wc_probe {
	addr_t	va;
	uint64	expect;
};

static const uint32 kProbeSlots = 16384;
static const uint32 kMaxReaders = 15;
static r5_wc_probe* sProbes = NULL;
static int32 sProbeCount = 0;
static int32 sProbeGen = 0;
static int32 sProbeStop = 0;
static int32 sProbeBad = 0;
static int32 sProbePasses = 0;


static status_t
r5_wc_reader(void* /*data*/)
{
	while (atomic_get(&sProbeStop) == 0) {
		int32 gen = atomic_get(&sProbeGen);
		int32 count = atomic_get(&sProbeCount);
		for (int32 i = 0; i < count; i++) {
			volatile r5_wc_probe* probe = &sProbes[i];
			addr_t va = probe->va;
			uint64 expect = probe->expect;
			uint64 value = *(volatile uint64*)va;
			if (value != expect && atomic_get(&sProbeGen) == gen
				&& atomic_add(&sProbeBad, 1) < 4) {
				dprintf("R5 VM: wc direct map reader cpu %" B_PRId32
					" read %#" B_PRIx64 " at %#" B_PRIxADDR ", want %#"
					B_PRIx64 "\n", smp_get_current_cpu(), value, va, expect);
			}
		}
		atomic_add(&sProbePasses, 1);
		if (count == 0)
			thread_yield();
	}
	return B_OK;
}


static void
r5_wc_probe_retract()
{
	atomic_set(&sProbeCount, 0);
	atomic_add(&sProbeGen, 1);
}


/*!	Publishes every page of a filled kernel area, while it is still
	write-back, through its physical-map address.
*/
static void
r5_wc_probe_add(addr_t base, size_t bytes)
{
	if (sProbes == NULL)
		return;
	uint32 count = (uint32)atomic_get(&sProbeCount);
	uint32 pages = (uint32)(bytes / B_PAGE_SIZE);
	for (uint32 i = 0; i < pages && count < kProbeSlots; i++) {
		phys_addr_t phys;
		if (r5_virt_phys(base + (addr_t)i * B_PAGE_SIZE, &phys) != B_OK
			|| phys >= KERNEL_PMAP_SIZE) {
			continue;
		}
		sProbes[count].va = (addr_t)KERNEL_PMAP_BASE + (addr_t)phys;
		sProbes[count].expect = r5_wc_word(i);
		count++;
	}
	memory_write_barrier();
	atomic_set(&sProbeCount, (int32)count);
}


static void
r5_wc_delete(area_id* ids, uint32 count)
{
	r5_wc_probe_retract();
	for (uint32 i = 0; i < count; i++) {
		if (ids[i] >= 0)
			vm_delete_area(VMAddressSpace::KernelID(), ids[i], true);
	}
}


static status_t
r5_wc_wave(uint32 count, uint32 seed)
{
	const size_t kSizes[5] = {
		B_PAGE_SIZE,
		2 * B_PAGE_SIZE,
		17 * B_PAGE_SIZE,
		512 * B_PAGE_SIZE,
		513 * B_PAGE_SIZE
	};
	area_id ids[16];
	void* bases[16];
	phys_addr_t phys[16];
	size_t sizes[16];
	if (count > 16)
		count = 16;
	for (uint32 i = 0; i < count; i++)
		ids[i] = -1;

	for (uint32 i = 0; i < count; i++) {
		sizes[i] = kSizes[(seed + i) % 5];
		bases[i] = NULL;
		ids[i] = create_area("r5 wc direct", &bases[i], B_ANY_KERNEL_ADDRESS,
			sizes[i], B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
		if (ids[i] < 0 || bases[i] == NULL) {
			dprintf("R5 VM: wc direct map FAIL at step create\n");
			r5_wc_delete(ids, count);
			return B_ERROR;
		}
		r5_wc_fill((addr_t)bases[i], sizes[i], false);
		r5_wc_probe_add((addr_t)bases[i], sizes[i]);
		if (vm_set_area_page_memory_type(ids[i], B_WRITE_COMBINING_MEMORY)
				!= B_OK
			|| r5_wc_fill((addr_t)bases[i], sizes[i], true) != B_OK
			|| r5_virt_phys((addr_t)bases[i], &phys[i]) != B_OK
			|| r5_direct_expect(phys[i], true) != B_OK) {
			dprintf("R5 VM: wc direct map FAIL at step wc_set\n");
			r5_wc_delete(ids, count);
			return B_ERROR;
		}
	}

	for (uint32 i = 0; i < count; i++) {
		if (vm_set_area_page_memory_type(ids[i], B_WRITE_BACK_MEMORY) != B_OK
			|| r5_wc_fill((addr_t)bases[i], sizes[i], true) != B_OK) {
			dprintf("R5 VM: wc direct map FAIL at step wb_set\n");
			r5_wc_delete(ids, count);
			return B_ERROR;
		}
		if (r5_direct_expect(phys[i], false) != B_OK) {
			dprintf("R5 VM: wc direct map FAIL at step wb_pte\n");
			r5_wc_delete(ids, count);
			return B_ERROR;
		}
	}

	r5_wc_delete(ids, count);
	return B_OK;
}


static status_t
r5_wc_clone()
{
	void* base = NULL;
	area_id id = create_area("r5 wc clone source", &base, B_ANY_KERNEL_ADDRESS,
		B_PAGE_SIZE, B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (id < 0 || base == NULL) {
		dprintf("R5 VM: wc direct map FAIL at step clone_create\n");
		return B_ERROR;
	}
	*(volatile uint64*)base = r5_wc_word(1);
	if (vm_set_area_page_memory_type(id, B_WRITE_COMBINING_MEMORY) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step clone_wc\n");
		vm_delete_area(VMAddressSpace::KernelID(), id, true);
		return B_ERROR;
	}
	void* cloneBase = NULL;
	area_id clone = vm_clone_area(VMAddressSpace::KernelID(), "r5 wc clone",
		&cloneBase, B_ANY_KERNEL_ADDRESS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, REGION_NO_PRIVATE_MAP, id,
		true);
	if (clone < 0 || cloneBase == NULL
		|| r5_pte_expect((addr_t)cloneBase, true) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step clone\n");
		if (clone >= 0)
			vm_delete_area(VMAddressSpace::KernelID(), clone, true);
		vm_delete_area(VMAddressSpace::KernelID(), id, true);
		return B_ERROR;
	}
	phys_addr_t phys = 0;
	if (r5_virt_phys((addr_t)base, &phys) != B_OK
		|| r5_direct_expect(phys, true) != B_OK
		|| *(volatile uint64*)cloneBase != r5_wc_word(1)) {
		dprintf("R5 VM: wc direct map FAIL at step clone_read\n");
		vm_delete_area(VMAddressSpace::KernelID(), clone, true);
		vm_delete_area(VMAddressSpace::KernelID(), id, true);
		return B_ERROR;
	}
	vm_delete_area(VMAddressSpace::KernelID(), clone, true);
	if (r5_direct_expect(phys, true) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step clone_hold\n");
		vm_delete_area(VMAddressSpace::KernelID(), id, true);
		return B_ERROR;
	}
	vm_delete_area(VMAddressSpace::KernelID(), id, true);
	if (r5_direct_expect(phys, false) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step clone_free\n");
		return B_ERROR;
	}
	return B_OK;
}


/*!	One 64 MiB area: 32 or 33 physical-map pages are split in one call,
	while the readers load every page of it.
*/
static status_t
r5_wc_big()
{
	const size_t kBytes = 64 * 1024 * 1024;
	void* base = NULL;
	area_id id = create_area("r5 wc direct 64m", &base, B_ANY_KERNEL_ADDRESS,
		kBytes, B_FULL_LOCK, B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA);
	if (id < 0 || base == NULL) {
		dprintf("R5 VM: wc direct map FAIL at step big_create\n");
		return B_ERROR;
	}
	r5_wc_fill((addr_t)base, kBytes, false);
	r5_wc_probe_add((addr_t)base, kBytes);

	phys_addr_t first = 0;
	phys_addr_t last = 0;
	bigtime_t start = system_time();
	status_t status = vm_set_area_page_memory_type(id,
		B_WRITE_COMBINING_MEMORY);
	bigtime_t wcTime = system_time() - start;
	if (status != B_OK
		|| r5_wc_fill((addr_t)base, kBytes, true) != B_OK
		|| r5_virt_phys((addr_t)base, &first) != B_OK
		|| r5_virt_phys((addr_t)base + kBytes - B_PAGE_SIZE, &last) != B_OK
		|| r5_direct_expect(first, true) != B_OK
		|| r5_direct_expect(last, true) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step big_wc\n");
		r5_wc_delete(&id, 1);
		return B_ERROR;
	}

	start = system_time();
	status = vm_set_area_page_memory_type(id, B_WRITE_BACK_MEMORY);
	bigtime_t wbTime = system_time() - start;
	if (status != B_OK
		|| r5_wc_fill((addr_t)base, kBytes, true) != B_OK
		|| r5_direct_expect(first, false) != B_OK
		|| r5_direct_expect(last, false) != B_OK) {
		dprintf("R5 VM: wc direct map FAIL at step big_wb\n");
		r5_wc_delete(&id, 1);
		return B_ERROR;
	}
	dprintf("R5 VM: wc direct map 64 MiB: wc %" B_PRId64 " us, wb %" B_PRId64
		" us\n", wcTime, wbTime);
	r5_wc_delete(&id, 1);
	return B_OK;
}


static uint32
r5_wc_readers_start(thread_id* threads)
{
	sProbes = (r5_wc_probe*)calloc(kProbeSlots, sizeof(r5_wc_probe));
	atomic_set(&sProbeCount, 0);
	atomic_set(&sProbeStop, 0);
	atomic_set(&sProbeBad, 0);
	atomic_set(&sProbePasses, 0);
	if (sProbes == NULL)
		return 0;

	int32 cpus = smp_get_num_cpus();
	uint32 want = cpus > 1 ? (uint32)(cpus - 1) : 0;
	if (want > kMaxReaders)
		want = kMaxReaders;
	uint32 started = 0;
	for (uint32 i = 0; i < want; i++) {
		thread_id thread = spawn_kernel_thread(&r5_wc_reader,
			"r5 wc direct map reader", B_NORMAL_PRIORITY, NULL);
		if (thread < 0)
			break;
		threads[started++] = thread;
		resume_thread(thread);
	}
	return started;
}


static void
r5_wc_readers_stop(thread_id* threads, uint32 count)
{
	r5_wc_probe_retract();
	atomic_set(&sProbeStop, 1);
	for (uint32 i = 0; i < count; i++) {
		status_t result;
		wait_for_thread(threads[i], &result);
	}
	free(sProbes);
	sProbes = NULL;
}


static uint32
r5_wc_table_slots()
{
	MutexLocker locker(sDirectLock);
	return sRefSlots;
}


extern "C" status_t
r5_wc_direct_map_selftest(int rounds)
{
	static int32 sBusy = 0;
	if (atomic_add(&sBusy, 1) != 0) {
		atomic_add(&sBusy, -1);
		return B_BUSY;
	}
	if (!x86_use_pat()) {
		dprintf("R5 VM: wc direct map skipped, no PAT\n");
		atomic_add(&sBusy, -1);
		return B_OK;
	}
	if (rounds < 1)
		rounds = 1;

	{
		MutexLocker locker(sDirectLock);
		sTraceMax = 0;
		atomic_set(&sTrace, 1);
	}
	thread_id readers[kMaxReaders];
	uint32 readerCount = r5_wc_readers_start(readers);

	uint32 wave = rounds >= 16 ? 16 : (uint32)rounds;
	uint32 done = 0;
	status_t status = B_OK;
	while (done < (uint32)rounds && status == B_OK) {
		uint32 count = (uint32)rounds - done;
		if (count > wave)
			count = wave;
		status = r5_wc_wave(count, done);
		done += count;
	}
	if (status == B_OK)
		status = r5_wc_big();
	const uint32 bigTable = r5_wc_table_slots();
	if (status == B_OK)
		status = r5_wc_clone();
	// The clone test is small. Its prepare made the table smaller, unless
	// drivers have many of these pages at the moment.
	dprintf("R5 VM: wc direct map table %" B_PRIu32 " slots after 64 MiB, %"
		B_PRIu32 " later\n", bigTable, r5_wc_table_slots());

	r5_wc_readers_stop(readers, readerCount);
	int32 most = 0;
	{
		MutexLocker locker(sDirectLock);
		atomic_set(&sTrace, 0);
		most = sTraceMax;
	}
	int32 bad = atomic_get(&sProbeBad);
	dprintf("R5 VM: wc direct map readers %" B_PRIu32 ", passes %" B_PRId32
		", bad %" B_PRId32 ", at most %" B_PRId32 " shootdowns per call\n",
		readerCount, atomic_get(&sProbePasses), bad, most);
	if (status == B_OK && bad != 0) {
		dprintf("R5 VM: wc direct map FAIL at step readers\n");
		status = B_ERROR;
	}
	// A call that splits sends two, a release that promotes two, and a
	// failed add three. More means a shootdown per page or per 2 MiB is
	// back.
	if (status == B_OK && most > 3) {
		dprintf("R5 VM: wc direct map FAIL at step shootdowns\n");
		status = B_ERROR;
	}
	if (status == B_OK) {
		dprintf("R5 VM: wc direct map ok (%u areas)\n", (unsigned)rounds);
	}
	atomic_add(&sBusy, -1);
	return status;
}

#else

extern "C" status_t
r5_wc_direct_map_selftest(int rounds)
{
	(void)rounds;
	dprintf("R5 VM: wc direct map skipped, not amd64\n");
	return B_OK;
}

#endif
