/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * No controller in the host test of the USB bus manager needs its memory.
 */
#ifndef PHYSICAL_MEMORY_ALLOCATOR_H
#define PHYSICAL_MEMORY_ALLOCATOR_H


class PhysicalMemoryAllocator {
public:
	PhysicalMemoryAllocator(const char*, size_t, size_t, uint32) {}
	status_t InitCheck() { return B_OK; }
	status_t Allocate(size_t, void**, phys_addr_t*) { return B_NO_MEMORY; }
	status_t Deallocate(size_t, void*, phys_addr_t) { return B_OK; }
	status_t GetPool(phys_addr_t*, size_t*) { return B_NO_INIT; }
};


#endif	// PHYSICAL_MEMORY_ALLOCATOR_H
