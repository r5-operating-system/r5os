/*
 * Copyright 2008-2010, Ingo Weinhold, ingo_weinhold@gmx.de.
 * Copyright 2008, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 *
 * R5 changes (the DMA mapping layer, generic/dma/v1) are marked with
 * SPDX-Snippet tags, copyright 2026 R5 Operating System Contributors, MIT.
 */
#ifndef DMA_RESOURCES_H
#define DMA_RESOURCES_H


#include <sys/uio.h>

#include <fs_interface.h>

#include <lock.h>
#include <util/DoublyLinkedList.h>
#include <util/iovec_support.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DMA.h>
// SPDX-SnippetEnd


struct device_node;
struct IOOperation;
struct IORequest;


struct dma_restrictions {
	generic_addr_t	low_address;
	generic_addr_t	high_address;
	generic_size_t	alignment;
	generic_size_t	boundary;
	generic_size_t	max_transfer_size;
	uint32			max_segment_count;
	generic_size_t	max_segment_size;
	uint32			flags;
};


struct DMABounceBuffer : public DoublyLinkedListLinkImpl<DMABounceBuffer> {
	void*		address;
	phys_addr_t	physical_address;
	phys_size_t	size;
};

typedef DoublyLinkedList<DMABounceBuffer> DMABounceBufferList;


class DMABuffer : public DoublyLinkedListLinkImpl<DMABuffer> {
public:
	static	DMABuffer*			Create(size_t count);

			generic_io_vec*		Vecs() { return fVecs; }
			generic_io_vec&		VecAt(size_t index) { return fVecs[index]; }
			uint32				VecCount() const { return fVecCount; }
			void				SetVecCount(uint32 count);

			void				AddVec(generic_addr_t base,
									generic_size_t size);

			void				SetBounceBuffer(DMABounceBuffer* bounceBuffer)
									{ fBounceBuffer = bounceBuffer; }
			DMABounceBuffer*	BounceBuffer() const { return fBounceBuffer; }

			void*				BounceBufferAddress() const
									{ return fBounceBuffer
										? fBounceBuffer->address : NULL; }
			phys_addr_t			PhysicalBounceBufferAddress() const
									{ return fBounceBuffer
										? fBounceBuffer->physical_address
										: 0; }
			phys_size_t			BounceBufferSize() const
									{ return fBounceBuffer
										? fBounceBuffer->size : 0; }

			bool				UsesBounceBufferAt(uint32 index);

			void				Dump() const;

	// SPDX-SnippetBegin
	// SPDX-License-Identifier: MIT
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			bool				IsMapped() const { return fMapped; }
			void				SetMapped(bool mapped) { fMapped = mapped; }

			// The address the device must use for [physical, physical +
			// length), a piece of one vec as DMAResource mapped it (an
			// IOOperation may cut its vecs afterwards). Without the DMA
			// layer it is the physical address. B_BAD_ADDRESS when the
			// range is not in one mapped vec.
			status_t			DeviceAddress(generic_addr_t physical,
									generic_size_t length,
									generic_addr_t* _deviceAddress) const;
			// The same for every vec of \a vecs, into \a deviceVecs.
			status_t			DeviceVecs(const generic_io_vec* vecs,
									uint32 count,
									generic_io_vec* deviceVecs) const;

			struct Mapping {
				generic_addr_t	physical;
				generic_size_t	length;
				generic_addr_t	device;
			};
			Mapping*			Mappings() const { return fMappings; }
			uint32				MappingCount() const
									{ return fMappingCount; }
			void				SetMappingCount(uint32 count)
									{ fMappingCount = count; }
	// SPDX-SnippetEnd

private:
			DMABounceBuffer*	fBounceBuffer;
			uint32				fCapacity;
			uint32				fVecCount;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			bool				fMapped;
				// vecs are mapped through generic/dma/v1
			Mapping*			fMappings;
				// what _MapVecs() mapped, fCapacity entries
			uint32				fMappingCount;
// SPDX-SnippetEnd
			generic_io_vec		fVecs[1];
};


typedef DoublyLinkedList<DMABuffer> DMABufferList;


class DMAResource {
public:
								DMAResource();
								~DMAResource();

			status_t			Init(const dma_restrictions& restrictions,
									generic_size_t blockSize,
									uint32 bufferCount,
									uint32 bounceBufferCount);
			status_t			Init(device_node* node,
									generic_size_t blockSize,
									uint32 bufferCount,
									uint32 bounceBufferCount);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The restrictions of the first Init(), and the device node
			// whose PCI function does the DMA: its vecs then go through
			// the DMA mapping layer (DMA.h).
			status_t			Init(device_node* node,
									const dma_restrictions& restrictions,
									generic_size_t blockSize,
									uint32 bufferCount,
									uint32 bounceBufferCount);
// SPDX-SnippetEnd

			status_t			CreateBuffer(DMABuffer** _buffer);
			status_t			CreateBounceBuffer(DMABounceBuffer** _buffer);

			status_t			TranslateNext(IORequest* request,
									IOOperation* operation,
									generic_size_t maxOperationLength);
			void				RecycleBuffer(DMABuffer* buffer);

			generic_size_t		BlockSize() const	{ return fBlockSize; }
			uint32				BufferCount() const { return fBufferCount; }
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 jmgasper
			// SPDX-License-Identifier: MIT
			uint32				BounceBufferCount() const
									{ return fBounceBufferCount; }
			void				GetFreeBufferCounts(uint32& buffers,
									uint32& bounceBuffers);
			// SPDX-SnippetEnd

private:
			bool				_NeedsBoundsBuffers() const;
			void				_RestrictBoundaryAndSegmentSize(
									generic_addr_t base,
									generic_addr_t& length);
			void				_CutBuffer(DMABuffer& buffer,
									phys_addr_t& physicalBounceBuffer,
									phys_size_t& bounceLeft,
									generic_size_t toCut);
			phys_size_t			_AddBounceBuffer(DMABuffer& buffer,
									phys_addr_t& physicalBounceBuffer,
									phys_size_t& bounceLeft,
									generic_size_t length, bool fixedLength);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			status_t			_MapVecs(DMABuffer& buffer, bool write);
			void				_UnmapVecs(DMABuffer& buffer);
			void				_Recycle(DMABuffer* buffer);
			status_t			_TranslateFailed(DMABuffer* buffer,
									IOOperation* operation, status_t error);
// SPDX-SnippetEnd

			mutex				fLock;
			dma_restrictions	fRestrictions;
			generic_size_t		fBlockSize;
			uint32				fBufferCount;
			uint32				fBounceBufferCount;
			phys_size_t			fBounceBufferSize;
			DMABufferList		fDMABuffers;
			DMABounceBufferList	fBounceBuffers;
			generic_io_vec*		fScratchVecs;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			dma_module_info*	fDMAModule;
			dma_device			fDMADevice;
// SPDX-SnippetEnd
};

#endif	// DMA_RESOURCES_H
