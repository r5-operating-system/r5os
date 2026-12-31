/*
 * Copyright 2014, Paweł Dziepak, pdziepak@quarnos.org.
 * Distributed under the terms of the MIT License.
 */

/*
 * The R5 change in this file is the SPDX snippet. Copyright 2026 R5OS
 * Contributors. The Haiku copyright and the license above still cover the
 * original work. The snippet is MIT.
 */
#ifndef ELF_TLS_H
#define ELF_TLS_H


#include "runtime_loader_private.h"
#include "utility.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "tls_slot_table.h"
#include "tls_static_space.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
struct DynamicBlock;
// SPDX-SnippetEnd

class TLSBlockTemplate {
public:
						// SPDX-SnippetBegin
						// SPDX-License-Identifier: MIT
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						TLSBlockTemplate()
							: fAddress(NULL), fFileSize(0), fMemorySize(0),
								fAlignment(16), fStaticOffset(0),
								fDynamicIndex(0), fHasStaticOffset(false),
								fHasDynamicIndex(false), fRelocated(false) { }
						// SPDX-SnippetEnd
	inline				TLSBlockTemplate(void* address, size_t fileSize,
							size_t memorySize, size_t memoryAlignment);

			void		SetBaseAddress(addr_t baseAddress);

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			size_t		Alignment() const	{ return fAlignment; }
			size_t		FileSize() const	{ return fFileSize; }
			size_t		MemorySize() const	{ return fMemorySize; }
			const void*	Address() const	{ return fAddress; }
			void		SetStaticOffset(size_t offset)
							{ fStaticOffset = offset; fHasStaticOffset = true; }
			size_t		StaticOffset() const	{ return fStaticOffset; }
			bool		HasStaticOffset() const	{ return fHasStaticOffset; }
			void		SetDynamicIndex(unsigned index)
							{ fDynamicIndex = index; fHasDynamicIndex = true; }
			void		ClearDynamicIndex()	{ fHasDynamicIndex = false; }
			unsigned	DynamicIndex() const	{ return fDynamicIndex; }
			bool		HasDynamicIndex() const	{ return fHasDynamicIndex; }
			// False for a slot whose image was unloaded.
			bool		IsPlaced() const
							{ return fHasStaticOffset || fHasDynamicIndex; }
			// The library's TLS image is mapped, and it is relocated with
			// all images of the same load (relocate_dependencies()): a
			// thread may copy it (Materialize()).
			void		SetRelocated()	{ fRelocated = true; }
			bool		IsRelocated() const	{ return fRelocated; }
			// SPDX-SnippetEnd

private:
			void*		fAddress;
			size_t		fFileSize;
			size_t		fMemorySize;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			size_t		fAlignment;
			size_t		fStaticOffset;
			unsigned	fDynamicIndex;
			bool		fHasStaticOffset;
			bool		fHasDynamicIndex;
			bool		fRelocated;
			// SPDX-SnippetEnd
};

class TLSBlockTemplates {
public:
	static	TLSBlockTemplates&	Get();

			unsigned	Register(const TLSBlockTemplate& block);
			void		Unregister(unsigned dso);

			void		SetBaseAddress(unsigned dso, addr_t baseAddress);

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			bool		IsLoaded(unsigned dso) const;
			// The offset in the static block, or the index of the dynamic
			// block.
			r5_tls::SlotKind	Placement(unsigned dso,
							uint64* _placement) const;
			bool		RequireStatic(unsigned dso);
			bool		CreateBlock(unsigned dso, DynamicBlock& _block);
			// Copies the images this thread has not copied yet into its
			// static block, in slot order, up to the first one still being
			// loaded.
			void		Materialize();
			void		SetRelocated(unsigned dso);
			// SPDX-SnippetEnd

private:
	inline				TLSBlockTemplates();

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			void		_Place(unsigned dso);
			bool		_PlaceStatic(unsigned dso, size_t limit);
			void		_PublishSlot(unsigned dso);
			size_t		_RoomFromThreadPointer() const;
			unsigned	_LoadedSlots(unsigned start) const;
			// SPDX-SnippetEnd

	static	TLSBlockTemplates*	fInstance;

			utility::vector<TLSBlockTemplate>	fTemplates;

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			bool		fStaticRoomKnown;
			size_t		fStaticRoom;
			r5_tls::StaticSpace	fStaticSpace;
			// Which image has a dynamic index.
			utility::vector<unsigned>	fDynamicOwners;
			// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
TLSBlockTemplate::TLSBlockTemplate(void* address, size_t fileSize,
	size_t memorySize, size_t memoryAlignment)
	:
	fAddress(address),
	fFileSize(fileSize),
	fMemorySize(memorySize),
	// The image's own alignment (p_align, a power of two) and at least 16
	// (#5337; it was always 16). The static block of every thread starts at
	// a page (create_thread_user_stack()), so an alignment up to a page holds
	// there. An image that wants more is dynamic.
	fAlignment(memoryAlignment > 16 ? memoryAlignment : 16),
	fStaticOffset(0),
	fDynamicIndex(0),
	fHasStaticOffset(false),
	fHasDynamicIndex(false),
	fRelocated(false)
{
}
// SPDX-SnippetEnd


void*	get_tls_address(unsigned dso, addr_t offset);
void	destroy_thread_tls();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
void	tls_reinit_after_fork();
// SPDX-SnippetEnd
void	materialize_initial_exec_tls();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
status_t	r5_initial_exec_offset(unsigned dso, uint64 symbolOffset,
				int64 addend, uint64* _offset);
// SPDX-SnippetEnd


#endif	// ELF_TLS_H
