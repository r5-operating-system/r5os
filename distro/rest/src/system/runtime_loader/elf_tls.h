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
#include "tls_static_space.h"
// SPDX-SnippetEnd


class TLSBlock;

class TLSBlockTemplate {
public:
						// SPDX-SnippetBegin
						// SPDX-License-Identifier: MIT
						// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
						TLSBlockTemplate()
							: fGeneration(0), fAddress(NULL), fFileSize(0),
								fMemorySize(0), fMemoryAlignment(16), fAlignment(16),
								fStaticOffset(0),
								fHasStaticOffset(false), fRelocated(false) { }
						// SPDX-SnippetEnd
	inline				TLSBlockTemplate(void* address, size_t fileSize,
							size_t memorySize, size_t memoryAlignment);

			void		SetGeneration(unsigned generation)
							{ fGeneration = generation; }
			unsigned	Generation() const	{ return fGeneration; }

			void		SetBaseAddress(addr_t baseAddress);

			TLSBlock	CreateBlock();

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
			// The library's TLS image is mapped and relocated: a thread may
			// copy it (Materialize()).
			void		SetRelocated()	{ fRelocated = true; }
			bool		IsRelocated() const	{ return fRelocated; }
			// SPDX-SnippetEnd

private:
			unsigned	fGeneration;

			void*		fAddress;
			size_t		fFileSize;
			size_t		fMemorySize;
			size_t		fMemoryAlignment;
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			size_t		fAlignment;
			size_t		fStaticOffset;
			bool		fHasStaticOffset;
			bool		fRelocated;
			// SPDX-SnippetEnd
};

class TLSBlockTemplates {
public:
	static	TLSBlockTemplates&	Get();

			unsigned	Register(const TLSBlockTemplate& block);
			void		Unregister(unsigned dso);

			void		SetBaseAddress(unsigned dso, addr_t baseAddress);

			unsigned	GetGeneration(unsigned dso) const;

			TLSBlock	CreateBlock(unsigned dso);

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			bool		HasStaticPlacement(unsigned dso) const;
			uint64		StaticPlacement(unsigned dso) const;
			// Copies the images this thread has not copied yet into its
			// static block, in slot order, up to the first one still being
			// loaded. *_copied is then how many slots are in the block. False
			// when the block could not be mapped.
			bool		Materialize(uint32* _copied);
			void		SetRelocated(unsigned dso);
			// SPDX-SnippetEnd

private:
	inline				TLSBlockTemplates();

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			void		_AssignStaticOffset(unsigned dso);
			void		_PublishSlot(unsigned dso);
			addr_t		_GapFromThreadPointer() const;
			bool		_EnsureMapped(addr_t threadPointer, addr_t bytesFromTp);
			// SPDX-SnippetEnd

	static	TLSBlockTemplates*	fInstance;

			unsigned	fGeneration;

			utility::vector<TLSBlockTemplate>	fTemplates;
			utility::vector<unsigned>	fFreeDSOs;

			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			bool		fStaticBaseReady;
			addr_t		fStaticBase;
			r5_tls::StaticSpace	fStaticSpace;
			// SPDX-SnippetEnd
};


TLSBlockTemplate::TLSBlockTemplate(void* address, size_t fileSize,
	size_t memorySize, size_t memoryAlignment)
	:
	fGeneration(0),
	fAddress(address),
	fFileSize(fileSize),
	fMemorySize(memorySize),
	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	fMemoryAlignment(memoryAlignment),
	// The image's own alignment (p_align, a power of two) and at least 16,
	// in the static block too (#5337; it was always 16). Offsets are
	// aligned from the start of the block. In a stack the kernel made, the
	// thread pointer and the block start sit on page boundaries
	// (arch_thread_init_tls(), create_thread_user_stack()), so an alignment
	// up to a page holds. A stack the program passes in only has the
	// alignment of the address it chose.
	fAlignment(memoryAlignment > 16 ? memoryAlignment : 16),
	fStaticOffset(0),
	fHasStaticOffset(false),
	fRelocated(false)
	// SPDX-SnippetEnd
{
}


void*	get_tls_address(unsigned dso, addr_t offset);
void	destroy_thread_tls();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
void	tls_reinit_after_fork();
// SPDX-SnippetEnd
void	materialize_initial_exec_tls();
uint64	r5_initial_exec_offset(unsigned dso, uint64 symbolOffset, int64 addend);


#endif	// ELF_TLS_H
