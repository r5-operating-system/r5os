/*
 * Copyright 2014, Paweł Dziepak, pdziepak@quarnos.org.
 * Distributed under the terms of the MIT License.
 */

#include "elf_tls.h"

#include <malloc.h>
#include <stdlib.h>
#include <string.h>

#include <OS.h>
#include <support/TLS.h>
#include <syscalls.h>

#include <tls.h>

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
#include <locks.h>
// SPDX-SnippetEnd

#include <util/kernel_cpp.h>

#include "r5_tpoff.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "tls_slot_table.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*	Where the thread-local data of an image lives (#6615).

	Static: at the same offset from the thread pointer in every thread. The
	kernel gives every thread TLS_STATIC_BLOCK_SIZE bytes for this, together
	with the thread pointer (tls.h), so this memory is always there and never
	has to grow. An executable or library with initial-exec relocations can
	use nothing else.

	Dynamic: a block of its own per thread, made when the thread first asks for
	it. This is for what does not fit in the static block, and for large images
	of libraries that are loaded later, so that not every thread has to copy
	those.
*/

// The last part of the static block is kept for initial-exec images once the
// program runs.
static const size_t kInitialExecReserve = TLS_STATIC_BLOCK_SIZE / 8;
// An image larger than this, loaded once the program runs, is dynamic.
static const size_t kMaxLateStaticSize = TLS_STATIC_BLOCK_SIZE / 16;
// A dynamic block from this size on is an area of its own: the heap here is
// for small things, and the pages nobody writes to then cost nothing.
static const size_t kMinAreaBlockSize = 64 * 1024;

static const unsigned kNoOwner = unsigned(-1);


struct DynamicBlock {
	void*		data;
	void*		memory;
		// what to free: data, or the start of the area or allocation around it
	unsigned	dso;
		// kNoOwner: empty
	bool		isArea;
};


// The dynamic blocks of one thread, in its slot TLS_DYNAMIC_THREAD_VECTOR. An
// image has the same index in every thread. The index of an unloaded image is
// used again, a dso number never is, so a block is the right one if its dso
// is: that needs no lock.
struct DynamicBlocks {
	uint32			count;
	DynamicBlock	blocks[1];
};
// SPDX-SnippetEnd


TLSBlockTemplates*	TLSBlockTemplates::fInstance;


void
TLSBlockTemplate::SetBaseAddress(addr_t baseAddress)
{
	fAddress = (void*)((addr_t)fAddress + baseAddress);
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
#if !defined(__x86_64__)
	// x86_64 marks the image after its relocation (arch_relocate.cpp, R5);
	// the other architectures have no such hook yet and keep the old point.
	fRelocated = true;
#endif
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// Every new thread copies the static TLS images (Materialize(), from the
// thread entry in libroot) while another thread may load or unload a library
// (Register(), SetBaseAddress(), Unregister(), under the loader's own lock in
// elf.cpp). Without this lock a thread started during dlopen() read the
// template list while it grew, and copied a library's TLS image from its
// unrelocated file address: a segment violation in memcpy (QEMU, Aomi
// starting while libr5servo.so loads). The loader's lock is taken first and
// this one second, never the other way round.
static recursive_lock sTemplatesLock
	= RECURSIVE_LOCK_INITIALIZER("runtime loader tls templates");

// Placements for __tls_get_addr (tls_slot_table.h). Register() adds a
// slot, Unregister() clears it in place; nothing is copied or freed, so
// there is no old snapshot that another thread may still read (#4700).
//
// How many slots this thread has copied into its static block lives in
// TLS_STATIC_TLS_READY: every slot below that number is in this thread's
// block. The kernel starts a thread with that slot 0, and fork() sets it to 0
// in the child. That index is reserved in the private TLS header.
// tls_allocate() is not used: runtime_loader links its own tls.o, so its
// gNextSlot is a different counter from libroot's and would hand out
// libroot's first free slot (syslog, the heap, pwd).
static r5_tls::SlotTable sSlots;


static uint32
copied_slots()
{
	return (uint32)(addr_t)tls_get(TLS_STATIC_TLS_READY);
}


static void
mark_copied(uint32 count)
{
	tls_set(TLS_STATIC_TLS_READY, (void*)(addr_t)count);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
static addr_t
static_block()
{
	return (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT) + TLS_STATIC_BLOCK_OFFSET;
}


static DynamicBlocks*
dynamic_blocks()
{
	return (DynamicBlocks*)tls_get(TLS_DYNAMIC_THREAD_VECTOR);
}


static void
free_block(DynamicBlock& block)
{
	if (block.isArea) {
		// Not by a stored id: a fork()ed child has other ids.
		_kern_delete_area(_kern_area_for(block.memory));
	} else
		free(block.memory);
	block.data = NULL;
	block.memory = NULL;
	block.dso = kNoOwner;
	block.isArea = false;
}


// This thread's block of the image, NULL if it has none yet.
static inline void*
find_dynamic_block(unsigned dso, uint64 index)
{
	DynamicBlocks* blocks = dynamic_blocks();
	if (blocks == NULL || index >= blocks->count
		|| blocks->blocks[index].dso != dso)
		return NULL;
	return blocks->blocks[index].data;
}


// Makes this thread's block of the image. NULL if there is no memory.
static void*
add_dynamic_block(unsigned dso, uint64 index)
{
	TLSBlockTemplates& templates = TLSBlockTemplates::Get();

	DynamicBlocks* blocks = dynamic_blocks();
	uint32 count = blocks != NULL ? blocks->count : 0;
	for (uint32 i = 0; i < count; i++) {
		DynamicBlock& block = blocks->blocks[i];
		if (block.dso != kNoOwner && !templates.IsLoaded(block.dso))
			free_block(block);
	}

	if (index >= count) {
		uint32 newCount = std::max((uint32)index + 1, count * 2);
		// without memory, the thread keeps the old one
		DynamicBlocks* newBlocks = (DynamicBlocks*)realloc(blocks,
			sizeof(DynamicBlocks) + (newCount - 1) * sizeof(DynamicBlock));
		if (newBlocks == NULL)
			return NULL;
		blocks = newBlocks;
		for (uint32 i = count; i < newCount; i++) {
			blocks->blocks[i].data = NULL;
			blocks->blocks[i].memory = NULL;
			blocks->blocks[i].dso = kNoOwner;
			blocks->blocks[i].isArea = false;
		}
		blocks->count = newCount;
		tls_set(TLS_DYNAMIC_THREAD_VECTOR, blocks);
	}

	DynamicBlock block;
	if (!templates.CreateBlock(dso, block))
		return NULL;
	blocks->blocks[index] = block;
	return block.data;
}
// SPDX-SnippetEnd


TLSBlockTemplates&
TLSBlockTemplates::Get()
{
	if (fInstance == NULL)
		fInstance = new TLSBlockTemplates;
	return *fInstance;
}


unsigned
TLSBlockTemplates::Register(const TLSBlockTemplate& block)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	RecursiveLocker locker(sTemplatesLock);
	// SPDX-SnippetEnd
	unsigned dso;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// A new slot every time, never a freed one: Materialize() keeps per
	// thread how many slots it copied, in order. A reused low slot would be
	// skipped by threads that already passed it, and a thread that started
	// during the load would stop before libraries above it.
	dso = fTemplates.size();
	fTemplates.push_back(block);
	_Place(dso);
	_PublishSlot(dso);
	// SPDX-SnippetEnd
	return dso;
}


void
TLSBlockTemplates::Unregister(unsigned dso)
{
	if (dso == unsigned(-1))
		return;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	RecursiveLocker locker(sTemplatesLock);
	// The library's memory goes away. A thread that starts later must not
	// copy its TLS image (Materialize() skips a template with no placement).
	TLSBlockTemplate& stored = fTemplates[dso];
	if (stored.HasStaticOffset())
		fStaticSpace.Release(stored.StaticOffset(), stored.MemorySize());
	if (stored.HasDynamicIndex())
		fDynamicOwners[stored.DynamicIndex()] = kNoOwner;
	stored = TLSBlockTemplate();
	sSlots.Withdraw(dso);
	// SPDX-SnippetEnd
}


void
TLSBlockTemplates::SetBaseAddress(unsigned dso, addr_t baseAddress)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	RecursiveLocker locker(sTemplatesLock);
	// SPDX-SnippetEnd
	if (dso != unsigned(-1))
		fTemplates[dso].SetBaseAddress(baseAddress);
}


TLSBlockTemplates::TLSBlockTemplates()
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	:
	fStaticRoomKnown(false),
	fStaticRoom(0),
	fStaticSpace()
	// SPDX-SnippetEnd
{
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors

void*
get_tls_address(unsigned dso, addr_t offset)
{
	// This is the path for ordinary general-dynamic TLS (Mesa, LLVM, Skia),
	// not a rare case. Once this thread has copied the image, a static
	// address is the thread pointer plus the slot's placement, and a dynamic
	// one is in the thread's own list. No lock, no atomic read-modify-write
	// and no walk of the team's areas: a lock or the walk on every call kept
	// the draw thread from finishing a frame (26 Nov 2026).
	uint64 placement;
	r5_tls::SlotKind kind = r5_tls::kSlotEmpty;
	if (dso < copied_slots()) {
		kind = sSlots.Lookup(dso, &placement);
		if (kind == r5_tls::kSlotStatic)
			return (void*)(static_block() + placement + offset);
	} else if (dso < sSlots.Count())
		kind = sSlots.Lookup(dso, &placement);

	if (kind == r5_tls::kSlotDynamic) {
		void* data = find_dynamic_block(dso, placement);
		if (data != NULL)
			return (void*)((addr_t)data + offset);
	}

	TLSBlockTemplates& templates = TLSBlockTemplates::Get();
	if (kind == r5_tls::kSlotEmpty) {
		// Not in the table: out of memory, or past kMaxSlots. The same
		// under the templates lock.
		kind = templates.Placement(dso, &placement);
	}

	if (kind == r5_tls::kSlotStatic) {
		// This thread has not copied the image yet: copy it now. A slot
		// that is still being loaded is not copied (Materialize()); the
		// address is the same.
		templates.Materialize();
		return (void*)(static_block() + placement + offset);
	}
	if (kind == r5_tls::kSlotEmpty) {
		// The image has no thread-local data, or it was unloaded.
		return NULL;
	}

	void* data = find_dynamic_block(dso, placement);
	if (data == NULL)
		data = add_dynamic_block(dso, placement);
	if (data == NULL) {
		// The caller cannot be told: it takes any address. Stop here, with
		// the reason, instead of somewhere in the program.
		_kern_debugger("runtime_loader: no memory for the thread-local data "
			"of a library");
		_kern_exit_team(B_NO_MEMORY);
	}
	return (void*)((addr_t)data + offset);
}


void
destroy_thread_tls()
{
	DynamicBlocks* blocks = dynamic_blocks();
	if (blocks == NULL)
		return;
	for (uint32 i = 0; i < blocks->count; i++) {
		if (blocks->blocks[i].dso != kNoOwner)
			free_block(blocks->blocks[i]);
	}
	tls_set(TLS_DYNAMIC_THREAD_VECTOR, NULL);
	free(blocks);
}


// Decides where a new image goes. The caller holds the lock.
void
TLSBlockTemplates::_Place(unsigned dso)
{
	if (!fStaticRoomKnown) {
		// Every thread has the same room. Look once if the kernel gave it:
		// in a build environment this loader can run on the kernel of an
		// older R5 or Haiku.
		if (_RoomFromThreadPointer() >= TLS_AREA_SIZE)
			fStaticRoom = TLS_STATIC_BLOCK_SIZE;
		fStaticRoomKnown = true;
	}

	size_t limit = fStaticRoom;
	if (gProgramLoaded) {
		if (fTemplates[dso].MemorySize() > kMaxLateStaticSize)
			limit = 0;
		else if (limit > kInitialExecReserve)
			limit -= kInitialExecReserve;
	}
	if (_PlaceStatic(dso, limit))
		return;

	unsigned index = 0;
	while (index < fDynamicOwners.size() && fDynamicOwners[index] != kNoOwner)
		index++;
	if (index == fDynamicOwners.size())
		fDynamicOwners.push_back(dso);
	else
		fDynamicOwners[index] = dso;
	fTemplates[dso].SetDynamicIndex(index);
}


bool
TLSBlockTemplates::_PlaceStatic(unsigned dso, size_t limit)
{
	// The space of an unloaded image is used again (#5337): a load/unload
	// loop does not use up the static block. The slot stays new, so every
	// thread copies this image into that space before it uses it
	// (Materialize() copies in slot order, and a thread's copied count is
	// at most the number of slots before this one). Until then the space
	// holds the old image's bytes in threads that copied it; only the
	// unloaded library could read them, and its slot is withdrawn.
	TLSBlockTemplate& stored = fTemplates[dso];
	// The block starts at a page. Nothing can be aligned better there.
	if (stored.Alignment() > B_PAGE_SIZE)
		return false;
	size_t offset = fStaticSpace.Allocate(stored.MemorySize(),
		stored.Alignment(), limit);
	if (offset == r5_tls::StaticSpace::kNoSpace)
		return false;
	stored.SetStaticOffset(offset);
	return true;
}


void
TLSBlockTemplates::_PublishSlot(unsigned dso)
{
	// A slot the table cannot hold stays out of it; __tls_get_addr then
	// finds it through Placement().
	uint64 placement;
	r5_tls::SlotKind kind = Placement(dso, &placement);
	sSlots.Publish(dso, placement, kind);
	sSlots.SetCount((uint32)fTemplates.size());
}


// How many bytes the area of this thread's TLS slots goes on after the thread
// pointer.
size_t
TLSBlockTemplates::_RoomFromThreadPointer() const
{
	addr_t threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
	area_info info;
	ssize_t cookie = 0;
	while (_kern_get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		addr_t start = (addr_t)info.address;
		if (threadPointer >= start && threadPointer - start < info.size)
			return info.size - (threadPointer - start);
	}
	return 0;
}


bool
TLSBlockTemplates::IsLoaded(unsigned dso) const
{
	RecursiveLocker locker(sTemplatesLock);
	return dso < fTemplates.size() && fTemplates[dso].IsPlaced();
}


r5_tls::SlotKind
TLSBlockTemplates::Placement(unsigned dso, uint64* _placement) const
{
	RecursiveLocker locker(sTemplatesLock);
	*_placement = 0;
	if (dso >= fTemplates.size())
		return r5_tls::kSlotEmpty;
	const TLSBlockTemplate& stored = fTemplates[dso];
	if (stored.HasStaticOffset()) {
		*_placement = stored.StaticOffset();
		return r5_tls::kSlotStatic;
	}
	if (stored.HasDynamicIndex()) {
		*_placement = stored.DynamicIndex();
		return r5_tls::kSlotDynamic;
	}
	return r5_tls::kSlotEmpty;
}


// An initial-exec relocation names this image, so it has to be static. False
// if there is no room, or if the image is in use already: another thread may
// have a dynamic block of it.
bool
TLSBlockTemplates::RequireStatic(unsigned dso)
{
	RecursiveLocker locker(sTemplatesLock);
	if (dso >= fTemplates.size())
		return false;
	TLSBlockTemplate& stored = fTemplates[dso];
	if (stored.HasStaticOffset())
		return true;
	// No thread has gone past a slot that is not relocated (Materialize()),
	// and nobody has the address of its data yet.
	if (!stored.HasDynamicIndex() || stored.IsRelocated()
		|| !_PlaceStatic(dso, fStaticRoom))
		return false;
	fDynamicOwners[stored.DynamicIndex()] = kNoOwner;
	stored.ClearDynamicIndex();
	_PublishSlot(dso);
	return true;
}


bool
TLSBlockTemplates::CreateBlock(unsigned dso, DynamicBlock& _block)
{
	// The lock keeps the image where it is during the copy.
	RecursiveLocker locker(sTemplatesLock);
	if (dso >= fTemplates.size())
		return false;
	const TLSBlockTemplate& stored = fTemplates[dso];
	size_t size = std::max(stored.MemorySize(), (size_t)1);
	size_t alignment = stored.Alignment();
	size_t total = size + alignment;
	if (total < size)
		return false;

	_block.dso = dso;
	_block.isArea = total >= kMinAreaBlockSize;
	if (_block.isArea) {
		_block.memory = NULL;
		area_id area = _kern_create_area("tls block", &_block.memory,
			B_RANDOMIZED_ANY_ADDRESS,
			(total + B_PAGE_SIZE - 1) & ~(size_t)(B_PAGE_SIZE - 1), B_NO_LOCK,
			B_READ_AREA | B_WRITE_AREA);
		if (area < 0)
			return false;
	} else {
		_block.memory = malloc(total);
		if (_block.memory == NULL)
			return false;
		memset(_block.memory, 0, total);
	}
	_block.data = (void*)(((addr_t)_block.memory + alignment - 1)
		& ~(addr_t)(alignment - 1));
	// The rest is zero: a new area is, and so is the memory above.
	if (stored.Address() != NULL && stored.FileSize() > 0)
		memcpy(_block.data, stored.Address(), stored.FileSize());
	return true;
}


void
TLSBlockTemplates::Materialize()
{
	if (copied_slots() >= sSlots.Count())
		return;

	RecursiveLocker locker(sTemplatesLock);
	if (fStaticSpace.End() <= (size_t)r5_tls::StaticSpace::kHeaderSize) {
		// No image has bytes to copy.
		mark_copied(_LoadedSlots(copied_slots()));
		return;
	}

	uint8* base = (uint8*)static_block();
	uint64 done = *(uint64*)base;
	unsigned count = _LoadedSlots((unsigned)done);
	for (unsigned i = (unsigned)done; i < count; i++) {
		const TLSBlockTemplate& templ = fTemplates[i];
		if (!templ.HasStaticOffset())
			continue;
		uint8* dest = base + templ.StaticOffset();
		if (templ.Address() != NULL && templ.FileSize() > 0)
			memcpy(dest, templ.Address(), templ.FileSize());
		if (templ.MemorySize() > templ.FileSize()) {
			memset(dest + templ.FileSize(), 0,
				templ.MemorySize() - templ.FileSize());
		}
	}
	*(uint64*)base = count;
	// Every slot below count is in this thread's block, also when a later
	// one is still being loaded.
	mark_copied(count);
}


// The first slot from start on that is still being loaded, or the number of
// slots. A thread does not go past that one: its image cannot be copied yet,
// and RequireStatic() may still move it. A failed load Unregister()s the
// template (elf_load_image.cpp), which is then skipped here. The caller holds
// the lock.
unsigned
TLSBlockTemplates::_LoadedSlots(unsigned start) const
{
	unsigned slot = start;
	while (slot < fTemplates.size()
		&& (!fTemplates[slot].IsPlaced() || fTemplates[slot].IsRelocated()))
		slot++;
	return slot;
}


void
TLSBlockTemplates::SetRelocated(unsigned dso)
{
	RecursiveLocker locker(sTemplatesLock);
	if (dso < fTemplates.size())
		fTemplates[dso].SetRelocated();
}


void
tls_reinit_after_fork()
{
	// The child has only the forking thread; a lock another thread held is
	// free again. The copied static image is used again after the next
	// Materialize(), in case the parent forked mid-copy.
	recursive_lock_init(&sTemplatesLock, "runtime loader tls templates");
	mark_copied(0);
}


void
materialize_initial_exec_tls()
{
	TLSBlockTemplates::Get().Materialize();
}


// The offset from the thread pointer of an initial-exec symbol. An error if the
// image cannot be at the same offset in every thread; the load then fails.
status_t
r5_initial_exec_offset(unsigned dso, uint64 symbolOffset, int64 addend,
	uint64* _offset)
{
	uint64 placement = 0;
	if (dso != unsigned(-1)) {
		TLSBlockTemplates& templates = TLSBlockTemplates::Get();
		if (!templates.RequireStatic(dso))
			return B_NO_MEMORY;
		templates.Placement(dso, &placement);
		placement += TLS_STATIC_BLOCK_OFFSET;
	}
	*_offset = r5_tpoff_offset(placement, symbolOffset, addend);
	return B_OK;
}

// SPDX-SnippetEnd
