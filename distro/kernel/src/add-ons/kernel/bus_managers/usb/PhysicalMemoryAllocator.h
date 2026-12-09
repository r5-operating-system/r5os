/*
 * Copyright 2006, Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz <mmlr@mlotz.ch>
 */
#ifndef _PHYSICAL_MEMORY_ALLOCATOR_H_
#define _PHYSICAL_MEMORY_ALLOCATOR_H_


#include <condition_variable.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OS.h>
// SPDX-SnippetEnd
#include <SupportDefs.h>
#include <lock.h>


class PhysicalMemoryAllocator {
public:
									PhysicalMemoryAllocator(const char *name,
										size_t minSize,
										size_t maxSize,
										uint32 minCountPerBlock);
									~PhysicalMemoryAllocator();

		status_t					InitCheck() { return fStatus; }

		status_t					Allocate(size_t size,
										void **logicalAddress,
										phys_addr_t *physicalAddress);

		// one of both addresses needs to be provided, the other may be NULL
		status_t					Deallocate(size_t size,
										void *logicalAddress,
										phys_addr_t physicalAddress);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// The one physically contiguous area every chunk comes from, the
		// debugger's chunks included. A host controller maps it once for
		// its device (DMA.h); a chunk's device address is then the pool's
		// device address plus the chunk's offset.
		status_t					GetPool(phys_addr_t *physicalBase,
										size_t *size) const
										{
											area_info info;
											if (fStatus != B_OK
												|| get_area_info(fArea, &info)
													!= B_OK)
												return B_NO_INIT;
											*physicalBase = fPhysicalBase;
											*size = info.size;
											return B_OK;
										}
// SPDX-SnippetEnd

		void						PrintToStream();
		void						DumpArrays();
		void						DumpLastArray();
		void						DumpFreeSlots();

private:
		char						*fName;

		size_t						fOverhead;
		size_t						fManagedMemory;
		status_t					fStatus;

		mutex						fLock;
		area_id						fArea;
		void						*fLogicalBase;
		phys_addr_t					fPhysicalBase;

		int32						fArrayCount;
		size_t						*fBlockSize;
		size_t						*fArrayLength;
		size_t						*fArrayOffset;
		uint8						**fArray;

		ConditionVariable			fNoMemoryCondition;

		uint32						fDebugBase;
		uint32						fDebugChunkSize;
		uint64						fDebugUseMap;
};

#endif // !_PHYSICAL_MEMORY_ALLOCATOR_H_
