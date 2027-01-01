/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Where each TLS image sits in a thread's static TLS block, read by
 * __tls_get_addr without a lock (elf_tls.cpp).
 *
 * The table replaces the snapshots of #4697. Those were copied on every
 * Register() and Unregister() and never freed, because another thread could
 * still be reading the old one (#4700). Here nothing is ever replaced or
 * freed while the process runs, so there is nothing to reclaim:
 *
 * - A slot's placement and kind are written before the slot is published.
 *   They change at most once after that, from dynamic to static, while the
 *   image is still being loaded and nobody asks for it (RequireStatic()).
 *   Slots are not reused (elf_tls.cpp, Register()).
 * - Unregister() only clears the slot's kind in place.
 * - Chunks of kSlotsPerChunk slots are allocated when the first slot in them
 *   is published, and stay. The chunk directory is a fixed array, so it is
 *   never reallocated either.
 *
 * The memory is one byte and one uint64 per TLS image ever registered,
 * allocated kSlotsPerChunk at a time: it grows with the number of loads, like
 * the template list itself, and not with the number of loads times the number
 * of loaded images as the snapshots did.
 *
 * Writers (Publish(), Withdraw(), SetCount()) hold the templates lock.
 * Readers take no lock. A reader may look up a slot below Count() (an
 * acquire load), or below a count it saw itself under the templates lock.
 * Either way the slot's placement and chunk were written before.
 *
 * Header only, without Haiku headers, so scripts/test-tls-slot-table.cpp
 * can run it on the host.
 */
#ifndef R5_TLS_SLOT_TABLE_H
#define R5_TLS_SLOT_TABLE_H


#include <stdint.h>
#include <stdlib.h>
#include <string.h>


namespace r5_tls {


enum {
	kSlotChunkShift	= 8,
	kSlotsPerChunk	= 1 << kSlotChunkShift,
	kSlotChunks		= 4096,
	kMaxSlots		= kSlotsPerChunk * kSlotChunks
		// 1,048,576 loads of a TLS image per process (slots are not
		// reused). The directory is 32 KB of zeroed data; only the pages
		// of chunks in use are ever touched. A slot past that is not in
		// the table; __tls_get_addr then takes the locked path
		// (elf_tls.cpp).
};


enum SlotKind {
	kSlotEmpty = 0,
	kSlotStatic,
		// the placement is the offset in the static block of every thread
	kSlotDynamic
		// the placement is the index of the block in each thread's own list
};


struct SlotChunk {
	uint64_t	placement[kSlotsPerChunk];
	uint8_t		kind[kSlotsPerChunk];
};


// No constructor: a static SlotTable is zero before any code runs, which the
// runtime loader needs (it runs before its own global constructors would).
struct SlotTable {
	// Writer, under the templates lock. Puts slot's placement in the table
	// and marks it present. False when the slot is past kMaxSlots or its
	// chunk could not be allocated; the slot is then not in the table.
	bool Publish(uint32_t slot, uint64_t placement,
		SlotKind kind = kSlotStatic)
	{
		if (slot >= (uint32_t)kMaxSlots)
			return false;
		SlotChunk*& entry = fChunks[slot >> kSlotChunkShift];
		SlotChunk* chunk = __atomic_load_n(&entry, __ATOMIC_RELAXED);
		if (chunk == NULL) {
			chunk = (SlotChunk*)malloc(sizeof(SlotChunk));
			if (chunk == NULL)
				return false;
			memset(chunk, 0, sizeof(SlotChunk));
			fChunksAllocated++;
			__atomic_store_n(&entry, chunk, __ATOMIC_RELEASE);
		}
		uint32_t index = slot & (kSlotsPerChunk - 1);
		// Plain store: nobody reads the slot before SetCount() (or the
		// templates lock) orders this. Not an atomic, so a 32-bit build
		// needs no 64-bit atomics.
		chunk->placement[index] = placement;
		__atomic_store_n(&chunk->kind[index], (uint8_t)kind,
			__ATOMIC_RELEASE);
		return true;
	}

	// Writer, under the templates lock. The image is unloaded: no reader
	// that comes after this sees the slot. A reader racing with it may still
	// get the old placement, which is in its own static block and stays
	// mapped; using an unloaded library's TLS is the caller's bug.
	void Withdraw(uint32_t slot)
	{
		if (slot >= (uint32_t)kMaxSlots)
			return;
		SlotChunk* chunk = __atomic_load_n(&fChunks[slot >> kSlotChunkShift],
			__ATOMIC_RELAXED);
		if (chunk == NULL)
			return;
		__atomic_store_n(&chunk->kind[slot & (kSlotsPerChunk - 1)],
			(uint8_t)kSlotEmpty, __ATOMIC_RELAXED);
	}

	// Writer, under the templates lock, after Publish(): every slot below
	// count may be looked up by a reader that loads Count().
	void SetCount(uint32_t count)
	{
		__atomic_store_n(&fCount, count, __ATOMIC_RELEASE);
	}

	uint32_t Count() const
	{
		return __atomic_load_n(&fCount, __ATOMIC_ACQUIRE);
	}

	// Reader, no lock, for a slot below Count() or below a count the caller
	// saw under the templates lock: that acquire (or the lock) already orders
	// the chunk and the placement, so these are plain loads (the chunk
	// pointer and the byte are relaxed atomics only so that a race with
	// Publish() of another slot in the chunk or Withdraw() is defined). No read-modify-write, no barrier,
	// and nothing to release afterwards.
	SlotKind Lookup(uint32_t slot, uint64_t* _placement) const
	{
		if (slot >= (uint32_t)kMaxSlots)
			return kSlotEmpty;
		const SlotChunk* chunk = __atomic_load_n(
			&fChunks[slot >> kSlotChunkShift], __ATOMIC_RELAXED);
		if (chunk == NULL)
			return kSlotEmpty;
		uint32_t index = slot & (kSlotsPerChunk - 1);
		SlotKind kind = (SlotKind)__atomic_load_n(&chunk->kind[index],
			__ATOMIC_RELAXED);
		if (kind != kSlotEmpty)
			*_placement = chunk->placement[index];
		return kind;
	}

	// For the host test.
	uint32_t ChunksAllocated() const
	{
		return fChunksAllocated;
	}

	SlotChunk*	fChunks[kSlotChunks];
	uint32_t	fCount;
	uint32_t	fChunksAllocated;
};


}	// namespace r5_tls


#endif	// R5_TLS_SLOT_TABLE_H
