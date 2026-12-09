/*
 * Copyright 2009-2010, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Copyright 2008, Jérôme Duval.
 * Copyright 2002-2007, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 *
 * Copyright 2001, Travis Geiselbrecht. All rights reserved.
 * Distributed under the terms of the NewOS License.
 */


#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <new>

#include <KernelExport.h>

#include <boot/kernel_args.h>
#include <smp.h>
#include <util/AutoLock.h>
#include <vm/vm.h>
#include <vm/vm_page.h>
#include <vm/vm_priv.h>
#include <vm/VMAddressSpace.h>
#include <vm/VMArea.h>

#include <arch/vm.h>
#include <arch/int.h>
#include <arch/cpu.h>

#include <arch/x86/bios.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <arch/x86/arch_kernel.h>

#include <driver_settings.h>
#include <vm/VMCache.h>
#ifdef __x86_64__
#	include "paging/64bit/X86PagingMethod64Bit.h"
#	include "paging/64bit/X86PagingStructures64Bit.h"
#	include "paging/64bit/X86VMTranslationMap64Bit.h"
#endif
// SPDX-SnippetEnd


//#define TRACE_ARCH_VM
#ifdef TRACE_ARCH_VM
#	define TRACE(x) dprintf x
#else
#	define TRACE(x) ;
#endif

// 0: disabled, 1: some, 2: more
#define TRACE_MTRR_ARCH_VM 1

#if TRACE_MTRR_ARCH_VM >= 1
#	define TRACE_MTRR(x...) dprintf(x)
#else
#	define TRACE_MTRR(x...)
#endif

#if TRACE_MTRR_ARCH_VM >= 2
#	define TRACE_MTRR2(x...) dprintf(x)
#else
#	define TRACE_MTRR2(x...)
#endif


void *gDmaAddress;


namespace {

struct memory_type_range : DoublyLinkedListLinkImpl<memory_type_range> {
	uint64						base;
	uint64						size;
	uint32						type;
	area_id						area;
};


struct memory_type_range_point
		: DoublyLinkedListLinkImpl<memory_type_range_point> {
	uint64				address;
	memory_type_range*	range;

	bool IsStart() const	{ return range->base == address; }

	bool operator<(const memory_type_range_point& other) const
	{
		return address < other.address;
	}
};


struct update_mtrr_info {
	uint64	ignoreUncacheableSize;
	uint64	shortestUncacheableSize;
};


typedef DoublyLinkedList<memory_type_range> MemoryTypeRangeList;

} // namespace


static mutex sMemoryTypeLock = MUTEX_INITIALIZER("memory type ranges");
static MemoryTypeRangeList sMemoryTypeRanges;
static int32 sMemoryTypeRangeCount = 0;

static const uint32 kMaxMemoryTypeRegisters	= 32;
static x86_mtrr_info sMemoryTypeRegisters[kMaxMemoryTypeRegisters];
static uint32 sMemoryTypeRegisterCount;
static uint32 sMemoryTypeRegistersUsed;

static memory_type_range* sTemporaryRanges = NULL;
static memory_type_range_point* sTemporaryRangePoints = NULL;
static int32 sTemporaryRangeCount = 0;
static int32 sTemporaryRangePointCount = 0;


static void
set_mtrrs()
{
	x86_set_mtrrs(IA32_MTR_WRITE_BACK, sMemoryTypeRegisters,
		sMemoryTypeRegistersUsed);

#if TRACE_MTRR_ARCH_VM
	TRACE_MTRR("set MTRRs to:\n");
	for (uint32 i = 0; i < sMemoryTypeRegistersUsed; i++) {
		const x86_mtrr_info& info = sMemoryTypeRegisters[i];
		TRACE_MTRR("  mtrr: %2" B_PRIu32 ": base: %#10" B_PRIx64  ", size: %#10"
			B_PRIx64 ", type: %u\n", i, info.base, info.size,
			info.type);
	}
#endif
}


static bool
add_used_mtrr(uint64 base, uint64 size, uint32 type)
{
	switch (type) {
		case B_UNCACHED_MEMORY:
			type = IA32_MTR_UNCACHED;
			break;
		case B_WRITE_COMBINING_MEMORY:
			type = IA32_MTR_WRITE_COMBINING;
			break;
		case B_WRITE_THROUGH_MEMORY:
			type = IA32_MTR_WRITE_THROUGH;
			break;
		case B_WRITE_PROTECTED_MEMORY:
			type = IA32_MTR_WRITE_PROTECTED;
			break;
		case B_WRITE_BACK_MEMORY:
			type = IA32_MTR_WRITE_BACK;
			break;
		default:
			return false;
	}

	if (sMemoryTypeRegistersUsed == sMemoryTypeRegisterCount)
		return false;

	x86_mtrr_info& mtrr = sMemoryTypeRegisters[sMemoryTypeRegistersUsed++];
	mtrr.base = base;
	mtrr.size = size;
	mtrr.type = type;

	return true;
}


static bool
add_mtrrs_for_range(uint64 base, uint64 size, uint32 type)
{
	for (uint64 interval = B_PAGE_SIZE; size > 0; interval <<= 1) {
		if ((base & interval) != 0) {
			if (!add_used_mtrr(base, interval, type))
				return false;
			base += interval;
			size -= interval;
		}

		if ((size & interval) != 0) {
			if (!add_used_mtrr(base + size - interval, interval, type))
				return false;
			size -= interval;
		}
	}

	return true;
}


static memory_type_range*
find_range(area_id areaID)
{
	for (MemoryTypeRangeList::Iterator it = sMemoryTypeRanges.GetIterator();
			memory_type_range* range = it.Next();) {
		if (range->area == areaID)
			return range;
	}

	return NULL;
}


static void
optimize_memory_ranges(MemoryTypeRangeList& ranges, uint32 type,
	bool removeRanges)
{
	uint64 previousEnd = 0;
	uint64 nextStart = 0;
	MemoryTypeRangeList::Iterator it = ranges.GetIterator();
	memory_type_range* range = it.Next();
	while (range != NULL) {
		if (range->type != type) {
			previousEnd = range->base + range->size;
			nextStart = 0;
			range = it.Next();
			continue;
		}

		// find the start of the next range we cannot join this one with
		if (nextStart == 0) {
			MemoryTypeRangeList::Iterator nextIt = it;
			while (memory_type_range* nextRange = nextIt.Next()) {
				if (nextRange->type != range->type) {
					nextStart = nextRange->base;
					break;
				}
			}

			if (nextStart == 0) {
				// no upper limit -- set an artificial one, so we don't need to
				// special case below
				nextStart = (uint64)1 << 32;
			}
		}

		// Align the range's base and end to the greatest power of two possible.
		// As long as we can align both without intersecting any differently
		// range, we can extend the range without making it more complicated.
		// Once one side hit a limit we need to be careful. We can still
		// continue aligning the other side, if the range crosses the power of
		// two boundary.
		uint64 rangeBase = range->base;
		uint64 rangeEnd = rangeBase + range->size;
		uint64 interval = B_PAGE_SIZE * 2;
		while (true) {
			uint64 alignedBase = rangeBase & ~(interval - 1);
			uint64 alignedEnd = (rangeEnd + interval - 1) & ~(interval - 1);

			if (alignedBase < previousEnd)
				alignedBase += interval;

			if (alignedEnd > nextStart)
				alignedEnd -= interval;

			if (alignedBase >= alignedEnd)
				break;

			rangeBase = std::min(rangeBase, alignedBase);
			rangeEnd = std::max(rangeEnd, alignedEnd);

			interval <<= 1;
		}

		range->base = rangeBase;
		range->size = rangeEnd - rangeBase;

		if (removeRanges)
			it.Remove();

		previousEnd = rangeEnd;

		// Skip the subsequent ranges we have swallowed and possible cut one
		// we now partially intersect with.
		while ((range = it.Next()) != NULL) {
			if (range->base >= rangeEnd)
				break;

			if (range->base + range->size > rangeEnd) {
				// we partially intersect -- cut the range
				range->size = range->base + range->size - rangeEnd;
				range->base = rangeEnd;
				break;
			}

			// we have swallowed this range completely
			range->size = 0;
			it.Remove();
		}
	}
}


static bool
ensure_temporary_ranges_space(int32 count)
{
	if (sTemporaryRangeCount >= count && sTemporaryRangePointCount >= count)
		return true;

	// round count to power of 2
	int32 unalignedCount = count;
	count = 8;
	while (count < unalignedCount)
		count <<= 1;

	// resize ranges array
	if (sTemporaryRangeCount < count) {
		memory_type_range* ranges = new(std::nothrow) memory_type_range[count];
		if (ranges == NULL)
			return false;

		delete[] sTemporaryRanges;

		sTemporaryRanges = ranges;
		sTemporaryRangeCount = count;
	}

	// resize points array
	if (sTemporaryRangePointCount < count) {
		memory_type_range_point* points
			= new(std::nothrow) memory_type_range_point[count];
		if (points == NULL)
			return false;

		delete[] sTemporaryRangePoints;

		sTemporaryRangePoints = points;
		sTemporaryRangePointCount = count;
	}

	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*
 * clflush after the page tables change. The address is physical.
 * The flush walks the kernel physical map, never the area's own
 * address, so SMAP does not fault on a user clone. The line size is
 * CPUID leaf 1, EBX bits 15:8, times 8.
 */
extern "C" bool
arch_vm_page_memory_type_supported(uint32 type)
{
	if (type == 0 || type == B_WRITE_BACK_MEMORY)
		return true;
	return x86_use_pat();
}


extern "C" bool
arch_vm_large_pages_enabled(void)
{
#ifdef __x86_64__
	return X86PagingMethod64Bit::LargePagesEnabled();
#else
	return false;
#endif
}


static uint32
memory_type_flush_bytes()
{
	static uint32 bytes = 0;
	uint32 eax;
	uint32 ebx;
	uint32 ecx;
	uint32 edx;

	if (bytes != 0)
		return bytes;
	asm volatile("cpuid"
		: "=a"(eax), "=b"(ebx), "=c"(ecx), "=d"(edx)
		: "a"(1));
	bytes = ((ebx >> 8) & 0xff) * 8;
	return bytes;
}


extern "C" void
arch_vm_flush_memory_type_range(addr_t address, size_t bytes)
{
	uint32 step;
	addr_t line;
	addr_t end;
	addr_t mapped;

	if (!x86_use_pat() || bytes == 0 || address + bytes < address)
		return;
	step = memory_type_flush_bytes();
	if (step == 0 || address >= KERNEL_PMAP_SIZE
		|| bytes > KERNEL_PMAP_SIZE - address)
		return;
	mapped = KERNEL_PMAP_BASE + address;
	line = mapped & ~((addr_t)step - 1);
	end = mapped + bytes;
	if (x86_check_feature(IA32_FEATURE_CLFLUSHOPT, FEATURE_7_EBX)) {
		for (; line < end; line += step)
			asm volatile("clflushopt (%0)" : : "r"(line) : "memory");
	} else {
		for (; line < end; line += step)
			asm volatile("clflush (%0)" : : "r"(line) : "memory");
	}
	asm volatile("sfence" ::: "memory");
}
// SPDX-SnippetEnd


static status_t
update_mtrrs(update_mtrr_info& updateInfo)
{
	// resize the temporary points/ranges arrays, if necessary
	if (!ensure_temporary_ranges_space(sMemoryTypeRangeCount * 2))
		return B_NO_MEMORY;

	// get the range points and sort them
	memory_type_range_point* rangePoints = sTemporaryRangePoints;
	int32 pointCount = 0;
	for (MemoryTypeRangeList::Iterator it = sMemoryTypeRanges.GetIterator();
			memory_type_range* range = it.Next();) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		/*
		 * A write-combining RAM range overlaps the boot write-back MTRR.
		 * Leaving it in this list would replace that range. With PAT the
		 * page type is the PTE, so the range stays recorded and is not an
		 * MTRR.
		 */
		if (x86_use_pat() && range->type == B_WRITE_COMBINING_MEMORY)
			continue;
		// SPDX-SnippetEnd

		if (range->type == B_UNCACHED_MEMORY) {
			// Ignore uncacheable ranges below a certain size, if requested.
			// Since we always enforce uncacheability via the PTE attributes,
			// this is no problem (though not recommended for performance
			// reasons).
			if (range->size <= updateInfo.ignoreUncacheableSize)
				continue;
			if (range->size < updateInfo.shortestUncacheableSize)
				updateInfo.shortestUncacheableSize = range->size;
		}

		rangePoints[pointCount].address = range->base;
		rangePoints[pointCount++].range = range;
		rangePoints[pointCount].address = range->base + range->size;
		rangePoints[pointCount++].range = range;
	}

	std::sort(rangePoints, rangePoints + pointCount);

#if TRACE_MTRR_ARCH_VM >= 2
	TRACE_MTRR2("memory type range points:\n");
	for (int32 i = 0; i < pointCount; i++) {
		TRACE_MTRR2("%12" B_PRIx64 " (%p)\n", rangePoints[i].address,
			rangePoints[i].range);
	}
#endif

	// Compute the effective ranges. When ranges overlap, we go with the
	// stricter requirement. The types are not necessarily totally ordered, so
	// the order we use below is not always correct. To keep it simple we
	// consider it the reponsibility of the callers not to define overlapping
	// memory ranges with uncomparable types.

	memory_type_range* ranges = sTemporaryRanges;
	typedef DoublyLinkedList<memory_type_range_point> PointList;
	PointList pendingPoints;
	memory_type_range* activeRange = NULL;
	int32 rangeCount = 0;

	for (int32 i = 0; i < pointCount; i++) {
		memory_type_range_point* point = &rangePoints[i];
		bool terminateRange = false;
		if (point->IsStart()) {
			// a range start point
			pendingPoints.Add(point);
			if (activeRange != NULL && activeRange->type > point->range->type)
				terminateRange = true;
		} else {
			// a range end point -- remove the pending start point
			for (PointList::Iterator it = pendingPoints.GetIterator();
					memory_type_range_point* pendingPoint = it.Next();) {
				if (pendingPoint->range == point->range) {
					it.Remove();
					break;
				}
			}

			if (point->range == activeRange)
				terminateRange = true;
		}

		if (terminateRange) {
			ranges[rangeCount].size = point->address - ranges[rangeCount].base;
			rangeCount++;
			activeRange = NULL;
		}

		if (activeRange != NULL || pendingPoints.IsEmpty())
			continue;

		// we need to start a new range -- find the strictest pending range
		for (PointList::Iterator it = pendingPoints.GetIterator();
				memory_type_range_point* pendingPoint = it.Next();) {
			memory_type_range* pendingRange = pendingPoint->range;
			if (activeRange == NULL || activeRange->type > pendingRange->type)
				activeRange = pendingRange;
		}

		memory_type_range* previousRange = rangeCount > 0
			? &ranges[rangeCount - 1] : NULL;
		if (previousRange == NULL || previousRange->type != activeRange->type
				|| previousRange->base + previousRange->size
					< activeRange->base) {
			// we can't join with the previous range -- add a new one
			ranges[rangeCount].base = point->address;
			ranges[rangeCount].type = activeRange->type;
		} else
			rangeCount--;
	}

#if TRACE_MTRR_ARCH_VM >= 2
	TRACE_MTRR2("effective memory type ranges:\n");
	for (int32 i = 0; i < rangeCount; i++) {
		TRACE_MTRR2("%12" B_PRIx64 " - %12" B_PRIx64 ": %" B_PRIu32 "\n",
			ranges[i].base, ranges[i].base + ranges[i].size, ranges[i].type);
	}
#endif

	// Extend ranges to be more MTRR-friendly. A range is MTRR friendly, when it
	// has a power of two size and a base address aligned to the size. For
	// ranges without this property we need more than one MTRR. We improve
	// MTRR-friendliness by aligning a range's base and end address to the
	// greatest power of two (base rounded down, end up) such that the extended
	// range does not intersect with any other differently typed range. We join
	// equally typed ranges, if possible. There are two exceptions to the
	// intersection requirement: Uncached ranges may intersect with any other
	// range; the resulting type will still be uncached. Hence we can ignore
	// uncached ranges when extending the other ranges. Write-through ranges may
	// intersect with write-back ranges; the resulting type will be
	// write-through. Hence we can ignore write-through ranges when extending
	// write-back ranges.

	MemoryTypeRangeList rangeList;
	for (int32 i = 0; i < rangeCount; i++)
		rangeList.Add(&ranges[i]);

	static const uint32 kMemoryTypes[] = {
		B_UNCACHED_MEMORY,
		B_WRITE_COMBINING_MEMORY,
		B_WRITE_PROTECTED_MEMORY,
		B_WRITE_THROUGH_MEMORY,
		B_WRITE_BACK_MEMORY
	};
	static const int32 kMemoryTypeCount = B_COUNT_OF(kMemoryTypes);

	for (int32 i = 0; i < kMemoryTypeCount; i++) {
		uint32 type = kMemoryTypes[i];

		// Remove uncached and write-through ranges after processing them. This
		// let's us leverage their intersection property with any other
		// respectively write-back ranges.
		bool removeRanges = type == B_UNCACHED_MEMORY || type == B_WRITE_THROUGH_MEMORY;

		optimize_memory_ranges(rangeList, type, removeRanges);
	}

#if TRACE_MTRR_ARCH_VM >= 2
	TRACE_MTRR2("optimized memory type ranges:\n");
	for (int32 i = 0; i < rangeCount; i++) {
		if (ranges[i].size > 0) {
			TRACE_MTRR2("%12" B_PRIx64 " - %12" B_PRIx64 ": %" B_PRIu32 "\n",
				ranges[i].base, ranges[i].base + ranges[i].size,
				ranges[i].type);
		}
	}
#endif

	// compute the mtrrs from the ranges
	sMemoryTypeRegistersUsed = 0;
	for (int32 i = 0; i < kMemoryTypeCount; i++) {
		uint32 type = kMemoryTypes[i];

		// skip write-back ranges -- that'll be the default type anyway
		if (type == B_WRITE_BACK_MEMORY)
			continue;

		for (int32 i = 0; i < rangeCount; i++) {
			if (ranges[i].size == 0 || ranges[i].type != type)
				continue;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			/*
			 * Write-combining RAM sits inside the write-back MTRR. With PAT
			 * the PTE selects write-combining, so this range is recorded and
			 * not programmed as another MTRR.
			 */
			if (x86_use_pat() && type == B_WRITE_COMBINING_MEMORY)
				continue;
			// SPDX-SnippetEnd

			if (!add_mtrrs_for_range(ranges[i].base, ranges[i].size, type))
				return B_BUSY;
		}
	}

	set_mtrrs();

	return B_OK;
}


static status_t
update_mtrrs()
{
	// Until we know how many MTRRs we have, pretend everything is OK.
	if (sMemoryTypeRegisterCount == 0)
		return B_OK;

	update_mtrr_info updateInfo;
	updateInfo.ignoreUncacheableSize = 0;

	while (true) {
		TRACE_MTRR2("update_mtrrs(): Trying with ignoreUncacheableSize %#"
			B_PRIx64 ".\n", updateInfo.ignoreUncacheableSize);

		updateInfo.shortestUncacheableSize = ~(uint64)0;
		status_t error = update_mtrrs(updateInfo);
		if (error != B_BUSY) {
			if (error == B_OK && updateInfo.ignoreUncacheableSize > 0) {
				TRACE_MTRR("update_mtrrs(): Succeeded setting MTRRs after "
					"ignoring uncacheable ranges up to size %#" B_PRIx64 ".\n",
					updateInfo.ignoreUncacheableSize);
			}
			return error;
		}

		// Not enough MTRRs. Retry with less uncacheable ranges.
		if (updateInfo.shortestUncacheableSize == ~(uint64)0) {
			// Ugh, even without any uncacheable ranges the available MTRRs do
			// not suffice.
			panic("update_mtrrs(): Out of MTRRs!");
			return B_BUSY;
		}

		ASSERT(updateInfo.ignoreUncacheableSize
			< updateInfo.shortestUncacheableSize);

		updateInfo.ignoreUncacheableSize = updateInfo.shortestUncacheableSize;
	}
}


static status_t
add_memory_type_range(area_id areaID, uint64 base, uint64 size, uint32 type,
	uint32 *effectiveType)
{
	if (type == 0)
		return B_OK;

	TRACE_MTRR2("add_memory_type_range(%" B_PRId32 ", %#" B_PRIx64 ", %#"
		B_PRIx64 ", %" B_PRIu32 ")\n", areaID, base, size, type);

	MutexLocker locker(sMemoryTypeLock);

	for (MemoryTypeRangeList::Iterator it = sMemoryTypeRanges.GetIterator();
			memory_type_range* range = it.Next(); ) {

		if (range->area == areaID || range->type == type
				|| base + size <= range->base
				|| base >= range->base + range->size) {
			continue;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		/*
		 * A write-combining RAM area overlaps the boot write-back MTRR.
		 * With PAT that overlap is the page type, not a second MTRR.
		 */
		if (range->area == -1
			&& (!x86_use_pat() || type == B_WRITE_COMBINING_MEMORY)) {
		// SPDX-SnippetEnd
			// Physical memory range in MTRRs; permit overlapping.
			continue;
		}

		if (effectiveType != NULL) {
			type = *effectiveType = range->type;
			effectiveType = NULL;

			dprintf("assuming memory type %" B_PRIx32 " for overlapping %#"
				B_PRIx64 ", %#" B_PRIx64 " area %" B_PRId32 " from existing %#"
				B_PRIx64 ", %#" B_PRIx64 " area %" B_PRId32 "\n", type,
				base, size, areaID, range->base, range->size, range->area);
			continue;
		}

		(KDEBUG ? panic : dprintf)("incompatible overlapping memory %#" B_PRIx64
			", %#" B_PRIx64 " type %" B_PRIx32 " area %" B_PRId32
			" with existing %#" B_PRIx64 ", %#" B_PRIx64 " type %" B_PRIx32
			" area %" B_PRId32 "\n", base, size, type, areaID, range->base,
			range->size, range->type, range->area);
		return B_BUSY;
	}

	memory_type_range* range = areaID >= 0 ? find_range(areaID) : NULL;
	int32 oldRangeType = -1;
	if (range != NULL) {
		if (range->base != base || range->size != size)
			return B_BAD_VALUE;
		if (range->type == type)
			return B_OK;

		oldRangeType = range->type;
		range->type = type;
	} else {
		range = new(std::nothrow) memory_type_range;
		if (range == NULL)
			return B_NO_MEMORY;

		range->area = areaID;
		range->base = base;
		range->size = size;
		range->type = type;
		sMemoryTypeRanges.Add(range);
		sMemoryTypeRangeCount++;
	}

	status_t error = update_mtrrs();
	if (error != B_OK) {
		// revert the addition of the range/change of its type
		if (oldRangeType < 0) {
			sMemoryTypeRanges.Remove(range);
			sMemoryTypeRangeCount--;
			delete range;
		} else
			range->type = oldRangeType;

		update_mtrrs();
		return error;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void
remove_memory_type_range(area_id areaID, bool quiet)
// SPDX-SnippetEnd
{
	MutexLocker locker(sMemoryTypeLock);

	memory_type_range* range = find_range(areaID);
	if (range != NULL) {
		TRACE_MTRR2("remove_memory_type_range(%" B_PRId32 ", %#" B_PRIx64 ", %#"
			B_PRIx64 ", %" B_PRIu32 ")\n", range->area, range->base,
			range->size, range->type);

		sMemoryTypeRanges.Remove(range);
		sMemoryTypeRangeCount--;
		delete range;

		update_mtrrs();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	} else if (!quiet) {
	// SPDX-SnippetEnd
		dprintf("remove_memory_type_range(): no range known for area %" B_PRId32
			"\n", areaID);
	}
}


static const char *
memory_type_to_string(uint32 type)
{
	switch (type) {
		case B_UNCACHED_MEMORY:
			return "uncacheable";
		case B_WRITE_COMBINING_MEMORY:
			return "write combining";
		case B_WRITE_THROUGH_MEMORY:
			return "write-through";
		case B_WRITE_PROTECTED_MEMORY:
			return "write-protected";
		case B_WRITE_BACK_MEMORY:
			return "write-back";
		default:
			return "unknown";
	}
}


static int
dump_memory_type_ranges(int argc, char **argv)
{
	kprintf(
		"start            end              size             area     type\n");

	for (MemoryTypeRangeList::Iterator it = sMemoryTypeRanges.GetIterator();
			memory_type_range* range = it.Next();) {

		kprintf("%#16" B_PRIx64 " %#16" B_PRIx64 " %#16" B_PRIx64 " % 8"
			B_PRId32 " %#" B_PRIx32 " %s\n", range->base,
			range->base + range->size, range->size, range->area, range->type,
			memory_type_to_string(range->type));
	}

	return 0;
}


//	#pragma mark -


status_t
arch_vm_init(kernel_args *args)
{
	TRACE(("arch_vm_init: entry\n"));
	return 0;
}


/*!	Marks DMA region as in-use, and maps it into the kernel space */
status_t
arch_vm_init_post_area(kernel_args *args)
{
	area_id id;

	TRACE(("arch_vm_init_post_area: entry\n"));

	// account for DMA area and mark the pages unusable
	vm_mark_page_range_inuse(0x0, 0xa0000 / B_PAGE_SIZE);

	// map 0 - 0xa0000 directly
	id = map_physical_memory("dma_region", 0x0, 0xa0000,
		B_ANY_KERNEL_ADDRESS | B_WRITE_BACK_MEMORY,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, &gDmaAddress);
	if (id < 0) {
		panic("arch_vm_init_post_area: unable to map dma region\n");
		return B_NO_MEMORY;
	}

	add_debugger_command_etc("memory_type_ranges", &dump_memory_type_ranges,
		"List all configured memory type ranges",
		"\n"
		"Lists all memory type ranges with their types and areas.\n", 0);

#ifndef __x86_64__
	return bios_init();
#else
	return B_OK;
#endif
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifdef __x86_64__
static void
r5_amd64_large_pages_selftest()
{
	const size_t kLargeSize = k64BitPageTableRange;
	const size_t kAreaSize = 2 * kLargeSize; // 4 MB

	virtual_address_restrictions virtualRestrictions = {};
	virtualRestrictions.address_specification = B_ANY_KERNEL_ADDRESS;
	virtualRestrictions.alignment = kLargeSize;
	physical_address_restrictions physicalRestrictions = {};
	physicalRestrictions.alignment = kLargeSize;

	void* basePtr = NULL;
	area_id areaID = create_area_etc(VMAddressSpace::KernelID(),
		"r5_large_page_selftest", kAreaSize, B_CONTIGUOUS,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA, 0, 0,
		&virtualRestrictions, &physicalRestrictions, &basePtr);
	if (areaID < 0 || basePtr == NULL
		|| ((addr_t)basePtr & (kLargeSize - 1)) != 0) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step create_4mb "
			"(area %" B_PRId32 " base %p)\n", areaID, basePtr);
		if (areaID >= 0)
			vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	addr_t base = (addr_t)basePtr;
	X86VMTranslationMap64Bit* kernelMap = static_cast<X86VMTranslationMap64Bit*>(
		VMAddressSpace::Kernel()->TranslationMap());
	int32 dummyCount = 0;

	kernelMap->Lock();
	uint64* pde0 = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		kernelMap->PagingStructures64Bit()->VirtualPMLTop(), base, true,
		false, NULL, X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(),
		dummyCount);
	uint64* pde1 = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		kernelMap->PagingStructures64Bit()->VirtualPMLTop(), base + kLargeSize,
		true, false, NULL,
		X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(),
		dummyCount);
	uint64 pde0Val = pde0 != NULL ? *pde0 : 0;
	uint64 pde1Val = pde1 != NULL ? *pde1 : 0;
	kernelMap->Unlock();

	const uint64 kRequiredPDE = X86_64_PDE_PRESENT | X86_64_PDE_LARGE_PAGE
		| X86_64_PDE_WRITABLE;
	if ((pde0Val & kRequiredPDE) != kRequiredPDE
		|| (pde1Val & kRequiredPDE) != kRequiredPDE) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step check_2mb_pde "
			"(pde0 %#" B_PRIx64 " pde1 %#" B_PRIx64 ")\n", pde0Val, pde1Val);
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	phys_addr_t expectedPA0 = pde0Val & X86_64_PDE_LARGE_ADDRESS_MASK;

	// Write a test pattern into every 4 KB page across all 4 MB.
	for (size_t pageIdx = 0; pageIdx < kAreaSize / B_PAGE_SIZE; pageIdx++) {
		volatile uint64* word = (volatile uint64*)(base + pageIdx * B_PAGE_SIZE);
		*word = 0x52354f5300000000ULL ^ pageIdx;
	}

	// Test 2 MB PDE with B_WRITE_COMBINING_MEMORY (PAT bit 12) and verify
	// Query() returns the exact physical address without +0x1000 corruption.
	if (vm_set_area_page_memory_type(areaID, B_WRITE_COMBINING_MEMORY) != B_OK) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step wc_set_type\n");
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	phys_addr_t queriedPA0 = 0;
	phys_addr_t queriedPA1 = 0;
	uint32 flags0 = 0;
	uint32 flags1 = 0;
	kernelMap->Lock();
	uint64 wcPDE0 = *pde0;
	kernelMap->Query(base, &queriedPA0, &flags0);
	kernelMap->Query(base + B_PAGE_SIZE, &queriedPA1, &flags1);
	kernelMap->Unlock();

	if ((wcPDE0 & X86_64_PDE_LARGE_PAGE) == 0
		|| (x86_use_pat() && (wcPDE0 & X86_64_PDE_PAT) == 0)
		|| queriedPA0 != expectedPA0
		|| queriedPA1 != expectedPA0 + B_PAGE_SIZE) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step wc_query_mask "
			"(wcPDE0 %#" B_PRIx64 " pa0 %#" B_PRIxPHYSADDR " expected %#"
			B_PRIxPHYSADDR ")\n", wcPDE0, queriedPA0, expectedPA0);
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	vm_set_area_page_memory_type(areaID, B_WRITE_BACK_MEMORY);

	// Test cloning the 4 MB area into a user team address space, reading it
	// through the user 2 MB PDEs, and destroying the user address space
	// (testing the ~X86VMTranslationMap64Bit() large-page guard).
	vm_set_area_protection(areaID,
		B_KERNEL_READ_AREA | B_KERNEL_WRITE_AREA | B_READ_AREA, true);

	const team_id kTestTeamID = 0x7ffffff0;
	VMAddressSpace* userSpace = NULL;
	if (VMAddressSpace::Create(kTestTeamID, USER_BASE, USER_SIZE, false,
			&userSpace) != B_OK || userSpace == NULL) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step user_aspace\n");
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	void* userPtr = NULL;
	area_id userCloneID = vm_clone_area(kTestTeamID,
		"r5_large_page_user_clone", &userPtr, B_ANY_ADDRESS, B_READ_AREA,
		REGION_NO_PRIVATE_MAP, areaID, true);
	if (userCloneID < 0 || userPtr == NULL
		|| ((addr_t)userPtr & (kLargeSize - 1)) != 0) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step user_clone "
			"(id %" B_PRId32 " ptr %p)\n", userCloneID, userPtr);
		vm_delete_areas(userSpace, true);
		userSpace->RemoveAndPut();
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	addr_t userBase = (addr_t)userPtr;
	X86VMTranslationMap64Bit* userMap = static_cast<X86VMTranslationMap64Bit*>(
		userSpace->TranslationMap());

	userMap->Lock();
	uint64* userPDE0 = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		userMap->PagingStructures64Bit()->VirtualPMLTop(), userBase, false,
		false, NULL,
		X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(),
		dummyCount);
	uint64* userPDE1 = X86PagingMethod64Bit::PageDirectoryEntryForAddress(
		userMap->PagingStructures64Bit()->VirtualPMLTop(),
		userBase + kLargeSize, false, false, NULL,
		X86PagingMethod64Bit::Method()->KernelPhysicalPageMapper(),
		dummyCount);
	uint64 userPDE0Val = userPDE0 != NULL ? *userPDE0 : 0;
	uint64 userPDE1Val = userPDE1 != NULL ? *userPDE1 : 0;
	userMap->Unlock();

	const uint64 kRequiredUserPDE = X86_64_PDE_PRESENT | X86_64_PDE_LARGE_PAGE
		| X86_64_PDE_USER;
	if ((userPDE0Val & kRequiredUserPDE) != kRequiredUserPDE
		|| (userPDE1Val & kRequiredUserPDE) != kRequiredUserPDE) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step user_2mb_pde "
			"(u0 %#" B_PRIx64 " u1 %#" B_PRIx64 ")\n", userPDE0Val,
			userPDE1Val);
		vm_delete_areas(userSpace, true);
		userSpace->RemoveAndPut();
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	// Read from the user 2 MB mappings under the user address space CR3.
	uint64 userVal0 = 0;
	uint64 userVal512 = 0;
	{
		cpu_status state = disable_interrupts();
		size_t savedCR3 = x86_read_cr3();
		x86_write_cr3(userMap->PagingStructures64Bit()->pgdir_phys);
		arch_cpu_enable_user_access();
		userVal0 = *(volatile uint64*)userBase;
		userVal512 = *(volatile uint64*)(userBase + kLargeSize);
		arch_cpu_disable_user_access();
		x86_write_cr3(savedCR3);
		restore_interrupts(state);
	}

	if (userVal0 != (0x52354f5300000000ULL ^ 0)
		|| userVal512 != (0x52354f5300000000ULL ^ 512)) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step user_read "
			"(v0 %#" B_PRIx64 " v512 %#" B_PRIx64 ")\n", userVal0, userVal512);
		vm_delete_areas(userSpace, true);
		userSpace->RemoveAndPut();
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	vm_delete_areas(userSpace, true);

	// Also verify ~X86VMTranslationMap64Bit() when a 2 MB PDE is still
	// present in the user page directory at destructor time.
	{
		vm_page_reservation res = {};
		vm_page_reserve_pages(&res, 4, VM_PRIORITY_SYSTEM);
		userMap->Lock();
		userMap->MapLarge(userBase, expectedPA0, B_READ_AREA,
			B_WRITE_BACK_MEMORY, &res);
		userMap->Unlock();
		vm_page_unreserve_pages(&res);
	}
	userSpace->RemoveAndPut();

	// Protect the first 1 MB (half of the first 2 MB PDE) read-only and verify
	// that pde0 splits without a gap while pde1 remains a 2 MB large page.
	kernelMap->Lock();
	kernelMap->Protect(base, base + 0x100000 - 1, B_KERNEL_READ_AREA,
		B_WRITE_BACK_MEMORY);
	uint64 postSplitPDE0 = *pde0;
	uint64 postSplitPDE1 = *pde1;
	phys_addr_t splitPA0 = 0;
	phys_addr_t splitPAHalf = 0;
	uint32 splitFlags0 = 0;
	uint32 splitFlagsHalf = 0;
	kernelMap->Query(base, &splitPA0, &splitFlags0);
	kernelMap->Query(base + 0x100000, &splitPAHalf, &splitFlagsHalf);
	kernelMap->Unlock();

	if ((postSplitPDE0 & X86_64_PDE_PRESENT) == 0
		|| (postSplitPDE0 & X86_64_PDE_LARGE_PAGE) != 0
		|| (postSplitPDE1 & X86_64_PDE_LARGE_PAGE) == 0
		|| (splitFlags0 & B_KERNEL_WRITE_AREA) != 0
		|| (splitFlagsHalf & B_KERNEL_WRITE_AREA) == 0
		|| splitPA0 != expectedPA0
		|| splitPAHalf != expectedPA0 + 0x100000) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step split_protect "
			"(pde0 %#" B_PRIx64 " pde1 %#" B_PRIx64 " f0 %#" B_PRIx32
			" fHalf %#" B_PRIx32 ")\n", postSplitPDE0, postSplitPDE1,
			splitFlags0, splitFlagsHalf);
		vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
		return;
	}

	// Verify data integrity across all 1024 4 KB pages and write to the
	// writable second half of the split PDE and the unsplit second 2 MB PDE.
	for (size_t pageIdx = 0; pageIdx < kAreaSize / B_PAGE_SIZE; pageIdx++) {
		volatile uint64* word = (volatile uint64*)(base + pageIdx * B_PAGE_SIZE);
		if (*word != (0x52354f5300000000ULL ^ pageIdx)) {
			dprintf("R5 VM: amd64_large_pages self-test FAIL at step "
				"verify_data page %zu\n", pageIdx);
			vm_delete_area(VMAddressSpace::KernelID(), areaID, true);
			return;
		}
	}
	*(volatile uint64*)(base + 0x100000) = 0xfeedfacecafebeefULL;
	*(volatile uint64*)(base + kLargeSize) = 0xdeadbeef12345678ULL;

	if (vm_delete_area(VMAddressSpace::KernelID(), areaID, true) != B_OK) {
		dprintf("R5 VM: amd64_large_pages self-test FAIL at step unmap_delete\n");
		return;
	}

	dprintf("R5 VM: amd64_large_pages self-test PASS (4 MB map, WC mask check, "
		"user clone/exit, 1 MB split-protect, unmap)\n");
}
#endif
// SPDX-SnippetEnd


/*!	Gets rid of all yet unmapped (and therefore now unused) page tables */
status_t
arch_vm_init_end(kernel_args *args)
{
	TRACE(("arch_vm_init_endvm: entry\n"));

	// throw away anything in the kernel_args.pgtable[] that's not yet mapped
	vm_free_unused_boot_loader_range(KERNEL_LOAD_BASE,
		args->arch_args.virtual_end - KERNEL_LOAD_BASE);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifdef __x86_64__
	// On by default since 19 Nov 2026 (owner); "amd64_large_pages false" in
	// the kernel settings turns it off.
	bool enabled = true;
	if (void* handle = load_driver_settings("kernel")) {
		enabled = get_driver_boolean_parameter(handle,
			"amd64_large_pages", true, true);
		unload_driver_settings(handle);
	}
	X86PagingMethod64Bit::SetLargePagesEnabled(enabled);
#endif
// SPDX-SnippetEnd

	return B_OK;
}


status_t
arch_vm_init_post_modules(kernel_args *args)
{
	// the x86 CPU modules are now accessible

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#ifdef __x86_64__
	bool largePages = X86PagingMethod64Bit::LargePagesEnabled();
	bool runSelfTest = false;
	// Off unless the kernel settings say true. gfx9_wc_gtt and gpu_debug
	// are read later, by the graphics driver, and this runs on every AMD64
	// machine. The stick runs /system/bin/r5_wc_gtt instead.
	bool runWcTest = false;
	if (void* handle = load_driver_settings("kernel")) {
		largePages = get_driver_boolean_parameter(handle,
			"amd64_large_pages", largePages, largePages);
		runSelfTest = get_driver_boolean_parameter(handle,
			"amd64_large_pages_selftest", false, false);
		runWcTest = get_driver_boolean_parameter(handle,
			"r5_wc_direct_map_test", false, false);
		unload_driver_settings(handle);
	}
	X86PagingMethod64Bit::SetLargePagesEnabled(largePages);
	dprintf("R5 VM: amd64_large_pages %s\n",
		largePages ? "enabled" : "disabled");
	if (largePages && runSelfTest)
		r5_amd64_large_pages_selftest();
	if (runWcTest)
		r5_wc_direct_map_selftest(32);
#endif
// SPDX-SnippetEnd

	sMemoryTypeRegisterCount = x86_count_mtrrs();
	if (sMemoryTypeRegisterCount == 0)
		return B_OK;

	// not very likely, but play safe here
	if (sMemoryTypeRegisterCount > kMaxMemoryTypeRegisters)
		sMemoryTypeRegisterCount = kMaxMemoryTypeRegisters;

	// set the physical memory ranges to write-back mode
	for (uint32 i = 0; i < args->num_physical_memory_ranges; i++) {
		add_memory_type_range(-1, args->physical_memory_range[i].start,
			args->physical_memory_range[i].size, B_WRITE_BACK_MEMORY, NULL);
	}

	return B_OK;
}


void
arch_vm_aspace_swap(struct VMAddressSpace *from, struct VMAddressSpace *to)
{
	// This functions is only invoked when a userland thread is in the process
	// of dying. It switches to the kernel team and does whatever cleanup is
	// necessary (in case it is the team's main thread, it will delete the
	// team).
	// It is however not necessary to change the page directory. Userland team's
	// page directories include all kernel mappings as well. Furthermore our
	// arch specific translation map data objects are ref-counted, so they won't
	// go away as long as they are still used on any CPU.
}


bool
arch_vm_supports_protection(team_id team, uint32 protection)
{
	// x86 always has the same read/write properties for userland and the
	// kernel.
	// That's why we do not support user-read/kernel-write access. While the
	// other way around is not supported either, we don't care in this case
	// and give the kernel full access.
	if ((protection & (B_READ_AREA | B_WRITE_AREA)) == B_READ_AREA
		&& (protection & B_KERNEL_WRITE_AREA) != 0) {
		return false;
	}

	// Userland and the kernel have the same setting of NX-bit.
	// That's why we do not allow any area that user can access, but not execute
	// and the kernel can execute.
	if ((protection & (B_READ_AREA | B_WRITE_AREA)) != 0
		&& (protection & B_EXECUTE_AREA) == 0
		&& (protection & B_KERNEL_EXECUTE_AREA) != 0) {
		return false;
	}

	return true;
}


void
arch_vm_unset_memory_type(struct VMArea *area)
{
	if (area->MemoryType() == 0)
		return;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A RAM area typed by vm_set_area_page_memory_type(), or a clone of
	// one, changed page tables and the physical map, not an MTRR, so it has
	// no range and its delete stays quiet. A RAM area that a driver typed
	// with vm_set_area_memory_type() still has its range removed. A device
	// area without a range is still reported.
	remove_memory_type_range(area->id,
		area->cache_type != CACHE_TYPE_DEVICE);
	// SPDX-SnippetEnd
}


status_t
arch_vm_set_memory_type(struct VMArea *area, phys_addr_t physicalBase,
	uint32 type, uint32 *effectiveType)
{
	return add_memory_type_range(area->id, physicalBase, area->Size(), type,
		effectiveType);
}
