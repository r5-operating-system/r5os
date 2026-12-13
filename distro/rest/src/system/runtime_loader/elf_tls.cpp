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


class TLSBlock {
public:
	inline				TLSBlock();
	inline				TLSBlock(void* pointer);

	inline	status_t	Initialize(unsigned dso);

			void		Destroy();

			bool		IsInvalid() const	{ return fPointer == NULL; }

			void*		operator+(addr_t offset) const
							{ return (void*)((addr_t)fPointer + TLS_DTV_OFFSET + offset); }

private:
			void*		fPointer;
};

class Generation {
public:
	inline				Generation();

			unsigned	Counter() const	{ return fCounter; }
			unsigned	Size() const	{ return fSize; }

			void		SetCounter(unsigned counter)	{ fCounter = counter; }
			void		SetSize(unsigned size)	{ fSize = size; }

private:
			unsigned	fCounter;
			unsigned	fSize;
};

class DynamicThreadVector {
public:
	inline				DynamicThreadVector();

			void		DestroyAll();

	inline	TLSBlock&	operator[](unsigned dso);

private:
			unsigned	_Size() const
							{ return (*fVector != NULL) ? fGeneration->Size() : 0; }

			status_t	_ResizeVector(unsigned minimumSize);

			TLSBlock**	fVector;
			Generation*	fGeneration;
			TLSBlock	fNullBlock;
};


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


TLSBlock
TLSBlockTemplate::CreateBlock()
{
	void* pointer = memalign(fMemoryAlignment, fMemorySize + TLS_DTV_OFFSET);
	if (pointer == NULL)
		return TLSBlock();
	memset(pointer, 0, TLS_DTV_OFFSET);
	memcpy((char*)pointer + TLS_DTV_OFFSET, fAddress, fFileSize);
	if (fMemorySize > fFileSize)
		memset((char*)pointer + TLS_DTV_OFFSET + fFileSize, 0, fMemorySize - fFileSize);
	return TLSBlock(pointer);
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
	// SPDX-SnippetEnd

	fTemplates[dso].SetGeneration(fGeneration);
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	_AssignStaticOffset(dso);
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
	// SPDX-SnippetEnd
	fGeneration++;
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// The library's memory goes away. A thread that starts later must not
	// copy its TLS image (Materialize() skips a template with no static
	// offset).
	if (fTemplates[dso].HasStaticOffset()) {
		fStaticSpace.Release(fTemplates[dso].StaticOffset(),
			fTemplates[dso].MemorySize());
	}
	fTemplates[dso] = TLSBlockTemplate();
	fTemplates[dso].SetGeneration(fGeneration);
	sSlots.Withdraw(dso);
	// Slots are not reused (Register()), so the slot is not put on
	// fFreeDSOs: nothing read that list, and it grew by one per unload.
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


unsigned
TLSBlockTemplates::GetGeneration(unsigned dso) const
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	RecursiveLocker locker(sTemplatesLock);
	// SPDX-SnippetEnd
	if (dso == unsigned(-1))
		return fGeneration;
	return fTemplates[dso].Generation();
}


TLSBlock
TLSBlockTemplates::CreateBlock(unsigned dso)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	RecursiveLocker locker(sTemplatesLock);
	// SPDX-SnippetEnd
	return fTemplates[dso].CreateBlock();
}


TLSBlockTemplates::TLSBlockTemplates()
	:
	fGeneration(0),
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fStaticBaseReady(false),
	fStaticBase(0),
	fStaticSpace()
	// SPDX-SnippetEnd
{
}


TLSBlock::TLSBlock()
	:
	fPointer(NULL)
{
}


TLSBlock::TLSBlock(void* pointer)
	:
	fPointer(pointer)
{
}


status_t
TLSBlock::Initialize(unsigned dso)
{
	fPointer = TLSBlockTemplates::Get().CreateBlock(dso).fPointer;
	return fPointer != NULL ? B_OK : B_NO_MEMORY;
}


void
TLSBlock::Destroy()
{
	free(fPointer);
	fPointer = NULL;
}


Generation::Generation()
	:
	fCounter(0),
	fSize(0)
{
}


DynamicThreadVector::DynamicThreadVector()
	:
	fVector((TLSBlock**)tls_address(TLS_DYNAMIC_THREAD_VECTOR)),
	fGeneration(NULL)
{
	if (*fVector != NULL)
		fGeneration = (Generation*)*(void**)*fVector;
}


void
DynamicThreadVector::DestroyAll()
{
	for (unsigned i = 0; i < _Size(); i++) {
		TLSBlock& block = (*fVector)[i + 1];
		if (!block.IsInvalid())
			block.Destroy();
	}

	free(*fVector);
	*fVector = NULL;

	delete fGeneration;
	fGeneration = NULL;
}


TLSBlock&
DynamicThreadVector::operator[](unsigned dso)
{
	if (fGeneration == NULL) {
		fGeneration = new Generation;
		if (fGeneration == NULL)
			return fNullBlock;
	}

	unsigned generation = TLSBlockTemplates::Get().GetGeneration(-1);
	if (fGeneration->Counter() < generation) {
		// We need to destroy any blocks whose DSO generation has changed
		// to be greater than our own generation.
		for (unsigned dsoIndex = 0; dsoIndex < _Size(); dsoIndex++) {
			TLSBlock& block = (*fVector)[dsoIndex + 1];
			unsigned dsoGeneration
				= TLSBlockTemplates::Get().GetGeneration(dsoIndex);
			if (dsoGeneration > fGeneration->Counter() && dsoGeneration <= generation)
				block.Destroy();
		}

		fGeneration->SetCounter(generation);
	}

	if (_Size() <= dso) {
		status_t result = _ResizeVector(dso + 1);
		if (result != B_OK)
			return fNullBlock;
	}

	TLSBlock& block = (*fVector)[dso + 1];
	if (block.IsInvalid()) {
		status_t result = block.Initialize(dso);
		if (result != B_OK)
			return fNullBlock;
	}

	return block;
}


status_t
DynamicThreadVector::_ResizeVector(unsigned minimumSize)
{
	static const unsigned kInitialSize = 4;
	unsigned size = std::max(minimumSize, kInitialSize);
	unsigned oldSize = _Size();
	if (size <= oldSize)
		return B_OK;

	void* newVector = realloc(*fVector, (size + 1) * sizeof(TLSBlock));
	if (newVector == NULL)
		return B_NO_MEMORY;

	*fVector = (TLSBlock*)newVector;
	memset((void*)(*fVector + oldSize + 1), 0, (size - oldSize) * sizeof(TLSBlock));

	*(Generation**)*fVector = fGeneration;
	fGeneration->SetSize(size);

	return B_OK;
}


void*
get_tls_address(unsigned dso, addr_t offset)
{
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// An executable writes an initial-exec TLS symbol at a fixed offset from
	// the thread pointer. A library reads that same symbol through
	// __tls_get_addr. The static image is the one the relocation names. A
	// template without a static offset keeps the dynamic block.
	//
	// Every loaded image is given a static offset, so this is the path for
	// ordinary general-dynamic TLS (Mesa, LLVM, Skia), not a rare case.
	// Once this thread has copied the image, the address is the thread
	// pointer plus the slot's placement. No lock, no atomic read-modify-write
	// and no walk of the team's areas: a lock or the walk on every call kept
	// the draw thread from finishing a frame (26 Nov 2026).
	uint64 placement;
	if (dso < copied_slots() && sSlots.Lookup(dso, &placement)) {
		addr_t threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
		return (void*)(threadPointer + placement + offset);
	}

	TLSBlockTemplates& templates = TLSBlockTemplates::Get();
	if (dso < sSlots.Count() && sSlots.Lookup(dso, &placement)) {
		// This thread has not copied the image yet: copy it now. A slot
		// that is still being loaded is not copied (Materialize()); the
		// address is the same.
		uint32 copied;
		if (templates.Materialize(&copied))
			mark_copied(copied);
		addr_t threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
		return (void*)(threadPointer + placement + offset);
	} else if (templates.HasStaticPlacement(dso)) {
		// Not in the table (out of memory, or past kMaxSlots). Same
		// address, under the templates lock, without the per-call area
		// walk: Materialize maps once until the copy catches up.
		uint32 copied;
		if (templates.Materialize(&copied))
			mark_copied(copied);
		addr_t threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
		return (void*)(threadPointer + templates.StaticPlacement(dso)
			+ offset);
	}
	// SPDX-SnippetEnd

	DynamicThreadVector dynamicThreadVector;
	TLSBlock& block = dynamicThreadVector[dso];
	if (block.IsInvalid())
		return NULL;
	return block + offset;
}


void
destroy_thread_tls()
{
	DynamicThreadVector().DestroyAll();
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors

void
TLSBlockTemplates::_AssignStaticOffset(unsigned dso)
{
	if (!fStaticBaseReady) {
		fStaticBase = _GapFromThreadPointer();
		// The first 16 bytes of the static image hold how many templates
		// this thread has already copied (StaticSpace::kHeaderSize).
		fStaticBaseReady = true;
	}

	// The space of an unloaded image is used again (#5337): a load/unload
	// loop no longer grows every thread's static block. The slot stays new,
	// so every thread copies this image into that space before it uses it
	// (Materialize() copies in slot order, and a thread's copied count is
	// at most the number of slots before this one). Until then the space
	// holds the old image's bytes in threads that copied it; only the
	// unloaded library could read them, and its slot is withdrawn.
	TLSBlockTemplate& stored = fTemplates[dso];
	stored.SetStaticOffset(fStaticSpace.Allocate(stored.MemorySize(),
		stored.Alignment()));
}


void
TLSBlockTemplates::_PublishSlot(unsigned dso)
{
	// The placement is final: _AssignStaticOffset() ran, and it never moves.
	// A slot the table cannot hold stays out of it; __tls_get_addr then
	// finds it through HasStaticPlacement().
	TLSBlockTemplate& stored = fTemplates[dso];
	if (stored.HasStaticOffset())
		sSlots.Publish(dso, fStaticBase + stored.StaticOffset());
	sSlots.SetCount((uint32)fTemplates.size());
}


addr_t
TLSBlockTemplates::_GapFromThreadPointer() const
{
	addr_t threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
	area_info info;
	ssize_t cookie = 0;
	while (_kern_get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		addr_t start = (addr_t)info.address;
		addr_t end = start + info.size;
		if (threadPointer >= start && threadPointer < end) {
			addr_t gap = end - threadPointer;
			return (gap + 15) & ~(addr_t)15;
		}
	}

	// Past the 64 TLS slots when the stack area cannot be seen yet.
	return 4096;
}


bool
TLSBlockTemplates::_EnsureMapped(addr_t threadPointer, addr_t bytesFromTp)
{
	area_info info;
	ssize_t cookie = 0;
	while (_kern_get_next_area_info(B_CURRENT_TEAM, &cookie, &info) == B_OK) {
		addr_t start = (addr_t)info.address;
		addr_t end = start + info.size;
		if (threadPointer < start || threadPointer >= end)
			continue;

		addr_t need = threadPointer + bytesFromTp;
		if (need <= end)
			return true;

		size_t newSize = info.size + (need - end);
		newSize = (newSize + B_PAGE_SIZE - 1) & ~(B_PAGE_SIZE - 1);
		return _kern_resize_area(info.area, newSize) == B_OK;
	}
	return false;
}


bool
TLSBlockTemplates::HasStaticPlacement(unsigned dso) const
{
	RecursiveLocker locker(sTemplatesLock);
	return dso < fTemplates.size() && fTemplates[dso].HasStaticOffset();
}


uint64
TLSBlockTemplates::StaticPlacement(unsigned dso) const
{
	RecursiveLocker locker(sTemplatesLock);
	if (dso >= fTemplates.size() || !fTemplates[dso].HasStaticOffset())
		return fStaticBase;
	return fStaticBase + fTemplates[dso].StaticOffset();
}


bool
TLSBlockTemplates::Materialize(uint32* _copied)
{
	*_copied = copied_slots();
	if (*_copied >= sSlots.Count())
		return true;

	// Resize the stack area without the template lock. resize and the
	// area walk are syscalls; holding the lock across them made every
	// other thread's __tls_get_addr wait, including malloc.
	for (int attempt = 0; attempt < 4; attempt++) {
		addr_t threadPointer;
		addr_t bytes;
		{
			RecursiveLocker locker(sTemplatesLock);
			if (!fStaticBaseReady
				|| fStaticSpace.End()
					<= (size_t)r5_tls::StaticSpace::kHeaderSize) {
				// No image has bytes to copy.
				*_copied = fTemplates.size();
				return true;
			}
			threadPointer = (addr_t)tls_get(TLS_BASE_ADDRESS_SLOT);
			bytes = fStaticBase + fStaticSpace.End();
		}

		if (!_EnsureMapped(threadPointer, bytes))
			return false;

		RecursiveLocker locker(sTemplatesLock);
		if (!fStaticBaseReady
			|| fStaticSpace.End()
				<= (size_t)r5_tls::StaticSpace::kHeaderSize) {
			*_copied = fTemplates.size();
			return true;
		}
		if (fStaticBase + fStaticSpace.End() > bytes)
			continue;

		uint8* base = (uint8*)(threadPointer + fStaticBase);
		uint64 done = *(uint64*)base;
		unsigned count = fTemplates.size();
		for (unsigned i = 0; i < fTemplates.size(); i++) {
			if ((uint64)i < done)
				continue;
			TLSBlockTemplate& templ = fTemplates[i];
			if (!templ.HasStaticOffset())
				continue;
		if (!templ.IsRelocated()) {
			// Still being loaded. This thread walks the areas again on
			// the next call, until the image is relocated or the load
			// fails. A failed load Unregister()s the template
			// (elf_load_image.cpp): the cleared template has no static
			// offset, so it is skipped above and the next call finishes
			// and marks the thread ready. A template left unrelocated
			// would keep the walk.
			count = i;
			break;
		}
			uint8* dest = base + templ.StaticOffset();
			if (templ.Address() != NULL && templ.FileSize() > 0)
				memcpy(dest, templ.Address(), templ.FileSize());
			if (templ.MemorySize() > templ.FileSize()) {
				memset(dest + templ.FileSize(), 0,
					templ.MemorySize() - templ.FileSize());
			}
		}
		*(uint64*)base = count;
		// Every slot below count is in this thread's block, also when a
		// later one is still being loaded.
		*_copied = count;
		return true;
	}
	return false;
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
	uint32 copied;
	if (TLSBlockTemplates::Get().Materialize(&copied))
		mark_copied(copied);
}


uint64
r5_initial_exec_offset(unsigned dso, uint64 symbolOffset, int64 addend)
{
	uint64 placement = 0;
	if (dso != unsigned(-1))
		placement = TLSBlockTemplates::Get().StaticPlacement(dso);
	return r5_tpoff_offset(placement, symbolOffset, addend);
}

// SPDX-SnippetEnd

