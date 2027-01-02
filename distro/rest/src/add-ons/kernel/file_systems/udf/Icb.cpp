/*
 * Copyright 2012, Jérôme Duval, korli@users.berlios.de.
 * Copyright 2010, Michael Lotz, mmlr@mlotz.ch.
 * Copyright 2003, Tyler Dauwalder, tyler@dauwalder.net.
 * Distributed under the terms of the MIT License.
 */

/*
 * Janos Szenfner's modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The hardening changes were ported from RenkuOS.
 */


#include "Icb.h"

#include "time.h"

#include "AllocationDescriptorList.h"
#include "Utils.h"
#include "Volume.h"

#include <file_cache.h>


status_t
DirectoryIterator::GetNextEntry(char *name, uint32 *length, ino_t *id)
{
	if (!id || !name || !length)
		return B_BAD_VALUE;

	TRACE(("DirectoryIterator::GetNextEntry: name = %p, length = %" B_PRIu32
		", id = %p, position = %" B_PRIdOFF ", parent length = %" B_PRIu64
		"\n", name, *length, id, fPosition, Parent()->Length()));

	status_t status = B_OK;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
	// SPDX-License-Identifier: MIT
	// Ported from RenkuOS ef54b9e7bc.
	uint32 nameCapacity = *length;
	if (fAtBeginning) {
		TRACE(("DirectoryIterator::GetNextEntry: .\n"));
		if (nameCapacity < 2)
			return B_BUFFER_OVERFLOW;
		strlcpy(name, ".", nameCapacity);
	// SPDX-SnippetEnd
		*length = 1;
		*id = Parent()->Id();
		fAtBeginning = false;
	} else {
		if (uint64(fPosition) >= Parent()->Length()) {
			TRACE(("DirectoryIterator::GetNextEntry: end of dir\n"));
			return B_ENTRY_NOT_FOUND;
		}

		uint8 data[kMaxFileIdSize];
		file_id_descriptor *entry = (file_id_descriptor *)data;

		uint32 block = 0;
		off_t offset = fPosition;

		size_t entryLength = kMaxFileIdSize;
		// First read in the static portion of the file id descriptor,
		// then, based on the information therein, read in the variable
		// length tail portion as well.
		status = Parent()->Read(offset, entry, &entryLength, &block);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The checksum is over a length the disk gives: not past what was read.
		if (status == B_OK && entryLength >= sizeof(descriptor_tag)
			&& entry->tag().crc_length() > entryLength - sizeof(descriptor_tag)) {
			status = B_BAD_DATA;
		}
		// SPDX-SnippetEnd
		if (!status && entryLength >= sizeof(file_id_descriptor)
			&& entry->tag().init_check(block) == B_OK) {
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Janos Szenfner
			// SPDX-License-Identifier: MIT
			// Ported from RenkuOS ef54b9e7bc.
			uint32 structureLength = 38 + (uint32)entry->id_length()
				+ entry->implementation_use_length();
			uint32 totalLength = (structureLength + 3) & ~3UL;
			if (structureLength < 38 || totalLength < structureLength
				|| totalLength > entryLength || totalLength > kMaxFileIdSize) {
				status = B_BAD_DATA;
			} else {
				PDUMP(entry);
				offset += totalLength;

				if (entry->is_parent()) {
					TRACE(("DirectoryIterator::GetNextEntry: ..\n"));
					if (nameCapacity < 3)
						status = B_BUFFER_OVERFLOW;
					else {
						strlcpy(name, "..", nameCapacity);
						*length = 2;
					}
				} else {
					UdfString string(entry->id(), entry->id_length());
					const char* utf8Name = string.Utf8();
					uint32 utf8Length = string.Utf8Length();
					TRACE(("DirectoryIterator::GetNextEntry: UfdString id == `%s', "
						"length = %" B_PRIu32 "\n", utf8Name != NULL ? utf8Name : "",
						utf8Length));
					DUMP(entry->icb());
					if (utf8Name == NULL)
						status = B_BAD_DATA;
					else if (utf8Length + 1 > nameCapacity)
						status = B_BUFFER_OVERFLOW;
					else {
						strlcpy(name, utf8Name, nameCapacity);
						*length = utf8Length;
					}
				}
				if (status == B_OK)
					*id = to_vnode_id(entry->icb());
			// SPDX-SnippetEnd
			}
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// No valid entry here: say so, or the caller asks for it forever.
		if (status == B_OK && offset == fPosition)
			status = B_BAD_DATA;
		// SPDX-SnippetEnd
		if (!status)
			fPosition = offset;
	}

 	return status;
}


/*	\brief Rewinds the iterator to point to the first entry in the directory. */
void
DirectoryIterator::Rewind()
{
	fAtBeginning = true;
	fPosition = 0;
}


//	#pragma mark - Private methods


DirectoryIterator::DirectoryIterator(Icb *parent)
	:
	fAtBeginning(true),
	fParent(parent),
	fPosition(0)
{
}


Icb::Icb(Volume *volume, long_address address)
	:
	fVolume(volume),
	fData(volume),
	fInitStatus(B_NO_INIT),
	fId(to_vnode_id(address)),
	fPartition(address.partition()),
	fFileEntry(&fData),
	fExtendedEntry(&fData),
	fFileCache(NULL),
	fFileMap(NULL)
{
	TRACE(("Icb::Icb: volume = %p, address(block = %" B_PRIu32 ", partition = "
		"%d, length = %" B_PRIu32 ")\n", volume, address.block(),
		address.partition(), address.length()));

	if (volume == NULL) {
		fInitStatus = B_BAD_VALUE;
		return;
	}

	off_t block;
	status_t status = fVolume->MapBlock(address, &block);
	if (status == B_OK) {
		status = fData.SetTo(block);
		if (status == B_OK) {
			icb_header *header = (icb_header *)fData.Block();
			if (header->tag().id() == TAGID_FILE_ENTRY) {
				file_icb_entry *entry = (file_icb_entry *)header;
				PDUMP(entry);
				(void)entry;	// warning death
			} else if (header->tag().id() == TAGID_EXTENDED_FILE_ENTRY) {
				extended_file_icb_entry *entry
					= (extended_file_icb_entry *)header;
				PDUMP(entry);
				(void)entry;	// warning death
			} else {
				PDUMP(header);
			}
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = header->tag().init_check_sized(address.block(),
				fData.BlockSize());
			// SPDX-SnippetEnd
		}
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (status == B_OK && _Tag().id() != TAGID_FILE_ENTRY
		&& _Tag().id() != TAGID_EXTENDED_FILE_ENTRY) {
		status = B_BAD_DATA;
	}
	if (status != B_OK) {
		// There may be no block to look at.
		fInitStatus = status;
		return;
	}
	// SPDX-SnippetEnd

	if (IsFile()) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The map comes first: the VFS keeps its own reference to a cache once
		// it is created.
		fFileMap = file_map_create(fVolume->ID(), fId, Length());
		if (fFileMap != NULL)
			fFileCache = file_cache_create(fVolume->ID(), fId, Length());
		// SPDX-SnippetEnd
	}

	fInitStatus = status;
	TRACE(("Icb::Icb: status = 0x%" B_PRIx32 ", `%s'\n", status,
		strerror(status)));
}


Icb::~Icb()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Both take NULL, and without memory there can be only one of them.
	file_cache_delete(fFileCache);
	file_map_delete(fFileMap);
	// SPDX-SnippetEnd
}


status_t
Icb::GetDirectoryIterator(DirectoryIterator **iterator)
{
	status_t error = iterator ? B_OK : B_BAD_VALUE;

	if (!error) {
		*iterator = new(std::nothrow) DirectoryIterator(this);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The caller deletes it.
		if (*iterator == NULL)
			error = B_NO_MEMORY;
		// SPDX-SnippetEnd
	}

	return error;
}


status_t
Icb::InitCheck()
{
	return fInitStatus;
}


void
Icb::GetAccessTime(struct timespec &timespec) const
{
	timestamp ts;
	if (_Tag().id() == TAGID_EXTENDED_FILE_ENTRY)
		ts = _ExtendedEntry()->access_date_and_time();
	else
		ts = _FileEntry()->access_date_and_time();

	if (decode_time(ts, timespec) != B_OK) {
		decode_time(
			fVolume->PrimaryVolumeDescriptor()->recording_date_and_time(),
			timespec);
	}
}


void
Icb::GetModificationTime(struct timespec &timespec) const
{
	timestamp ts;
	if (_Tag().id() == TAGID_EXTENDED_FILE_ENTRY)
		ts = _ExtendedEntry()->modification_date_and_time();
	else
		ts = _FileEntry()->modification_date_and_time();

	if (decode_time(ts, timespec) != B_OK) {
		decode_time(
			fVolume->PrimaryVolumeDescriptor()->recording_date_and_time(),
			timespec);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	For the descriptors of a metadata file. They are on the partition that file
	is on, whatever they say: on the metadata partition itself, finding a block
	would need the same block again.
*/
class MetadataFileAccessor : public LongDescriptorAccessor {
public:
	MetadataFileAccessor(uint16 partition)
		:
		fPartition(partition)
	{
	}

	inline uint16 GetPartition(long_address& descriptor) const
	{
		return fPartition;
	}

private:
	uint16 fPartition;
};


/*!	The length comes from the disk. What does not fit in the block that was read
	is not there.
*/
uint32
Icb::AllocationDescriptorsSize()
{
	const uint64 start = AllocationDescriptors() - fData.Block();
	const uint64 size = _AbstractEntry()->AllocationDescriptorsLength();
	return start + size > fData.BlockSize() ? 0 : size;
}
// SPDX-SnippetEnd


status_t
Icb::FindBlock(uint32 logicalBlock, off_t &block, bool &recorded)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	off_t pos = (off_t)logicalBlock << fVolume->BlockShift();
	// SPDX-SnippetEnd
	if (uint64(pos) >= Length()) {
		block = -1;
		return B_ERROR;
	}

	DEBUG_INIT_ETC("Icb", ("pos: %" B_PRIdOFF, pos));

	status_t status = B_OK;
	long_address extent;
	bool isEmpty = false;
	recorded = false;

	switch (_IcbTag().descriptor_flags()) {
		case ICB_DESCRIPTOR_TYPE_SHORT:
		{
			TRACE(("Icb::FindBlock: descriptor type -> short\n"));
			AllocationDescriptorList<ShortDescriptorAccessor> list(this,
				ShortDescriptorAccessor(fPartition));
			status = list.FindExtent(pos, &extent, &isEmpty);
			if (status != B_OK) {
				TRACE_ERROR(("Icb::FindBlock: error finding extent for offset "
					"%" B_PRIdOFF ". status = 0x%" B_PRIx32 " `%s'\n", pos, status,
					strerror(status)));
			}
			break;
		}

		case ICB_DESCRIPTOR_TYPE_LONG:
		{
			TRACE(("Icb::FindBlock: descriptor type -> long\n"));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			AllocationDescriptorList<MetadataFileAccessor> list(this,
				MetadataFileAccessor(fPartition));
			// SPDX-SnippetEnd
			status = list.FindExtent(pos, &extent, &isEmpty);
			if (status != B_OK) {
				TRACE_ERROR(("Icb::FindBlock: error finding extent for offset "
					"%" B_PRIdOFF ". status = 0x%" B_PRIx32 " `%s'\n", pos,
					status, strerror(status)));
			}
			break;
		}

		case ICB_DESCRIPTOR_TYPE_EXTENDED:
		{
			TRACE(("Icb::FindBlock: descriptor type -> extended\n"));
//			AllocationDescriptorList<ExtendedDescriptorAccessor> list(this, ExtendedDescriptorAccessor(0));
//			RETURN(_Read(list, pos, buffer, length, block));
			RETURN(B_ERROR);
			break;
		}

		case ICB_DESCRIPTOR_TYPE_EMBEDDED:
		{
			TRACE(("Icb::FindBlock: descriptor type: embedded\n"));
			RETURN(B_ERROR);
			break;
		}

		default:
			TRACE(("Icb::FindBlock: invalid icb descriptor flags! (flags = %d)\n",
				_IcbTag().descriptor_flags()));
			RETURN(B_BAD_VALUE);
			break;
	}

	if (status == B_OK) {
		block = extent.block();
		recorded = extent.type() == EXTENT_TYPE_RECORDED;
		TRACE(("Icb::FindBlock: block %" B_PRIdOFF "\n", block));
	}
	return status;
}


status_t
Icb::Read(off_t pos, void *buffer, size_t *length, uint32 *block)
{
	TRACE(("Icb::Read: pos = %" B_PRIdOFF ", buffer = %p, length = (%p)->%ld\n",
		pos, buffer, length, (length ? *length : 0)));

	DEBUG_INIT_ETC("Icb", ("pos: %" B_PRIdOFF " , length: %ld", pos, *length));

	if (fFileCache != NULL)
		return file_cache_read(fFileCache, pos, buffer, length);

	if (!buffer || !length || pos < 0)
		return B_BAD_VALUE;

	if (uint64(pos) >= Length()) {
		*length = 0;
		return B_OK;
	}

	switch (_IcbTag().descriptor_flags()) {
		case ICB_DESCRIPTOR_TYPE_SHORT:
		{
			TRACE(("Icb::Read: descriptor type -> short\n"));
			AllocationDescriptorList<ShortDescriptorAccessor> list(this,
				ShortDescriptorAccessor(fPartition));
			RETURN(_Read(list, pos, buffer, length, block));
			break;
		}

		case ICB_DESCRIPTOR_TYPE_LONG:
		{
			TRACE(("Icb::Read: descriptor type -> long\n"));
			AllocationDescriptorList<LongDescriptorAccessor> list(this);
			RETURN(_Read(list, pos, buffer, length, block));
			break;
		}

		case ICB_DESCRIPTOR_TYPE_EXTENDED:
		{
			TRACE(("Icb::Read: descriptor type -> extended\n"));
//			AllocationDescriptorList<ExtendedDescriptorAccessor> list(this, ExtendedDescriptorAccessor(0));
//			RETURN(_Read(list, pos, buffer, length, block));
			RETURN(B_ERROR);
			break;
		}

		case ICB_DESCRIPTOR_TYPE_EMBEDDED:
		{
			TRACE(("Icb::Read: descriptor type: embedded\n"));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// the block that the tags in this directory are checked against
			if (block != NULL)
				*block = to_long_address(fId, fVolume->BlockSize()).block();
			RETURN(ReadEmbedded(pos, buffer, length));
			// SPDX-SnippetEnd
		}

		default:
			TRACE(("Icb::Read: invalid icb descriptor flags! (flags = %d)\n",
				_IcbTag().descriptor_flags()));
			RETURN(B_BAD_VALUE);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Copies data that is stored in the ICB's own block. The two lengths come from
	the disk, so they are checked against the block here.
*/
status_t
Icb::ReadEmbedded(off_t pos, void* buffer, size_t* length)
{
	size_t descriptorSize = _Tag().id() == TAGID_EXTENDED_FILE_ENTRY
		? sizeof(extended_file_icb_entry) : sizeof(file_icb_entry);
	uint64 start = descriptorSize
		+ (uint64)(_Tag().id() == TAGID_EXTENDED_FILE_ENTRY
			? _ExtendedEntry()->extended_attributes_length()
			: _FileEntry()->extended_attributes_length());
	uint64 size = AllocationDescriptorsSize();
	if (start + size > fVolume->BlockSize() || Length() > size)
		return B_BAD_DATA;

	if (pos < 0)
		return B_BAD_VALUE;
	if ((uint64)pos >= Length()) {
		*length = 0;
		return B_OK;
	}

	if (*length > Length() - pos)
		*length = Length() - pos;
	// the buffer can be one of a program
	return user_memcpy(buffer, fData.Block() + start + pos, *length);
}
// SPDX-SnippetEnd


/*! \brief Does the dirty work of reading using the given DescriptorList object
	to access the allocation descriptors properly.
*/
template <class DescriptorList>
status_t
Icb::_Read(DescriptorList &list, off_t pos, void *_buffer, size_t *length, uint32 *block)
{
	TRACE(("Icb::_Read(): list = %p, pos = %" B_PRIdOFF ", buffer = %p, "
		"length = %ld\n", &list, pos, _buffer, (length ? *length : 0)));

	uint64 bytesLeftInFile = uint64(pos) > Length() ? 0 : Length() - pos;
	size_t bytesLeft = (*length >= bytesLeftInFile) ? bytesLeftInFile : *length;
	size_t bytesRead = 0;

	Volume *volume = GetVolume();
	status_t status = B_OK;
	uint8 *buffer = (uint8 *)_buffer;
	bool isFirstBlock = true;

	while (bytesLeft > 0) {

		TRACE(("Icb::_Read(): pos: %" B_PRIdOFF ", bytesLeft: %ld\n", pos,
			bytesLeft));
		long_address extent;
		bool isEmpty = false;
		status = list.FindExtent(pos, &extent, &isEmpty);
		if (status != B_OK) {
			TRACE_ERROR(("Icb::_Read: error finding extent for offset %"
				B_PRIdOFF ". status = 0x%" B_PRIx32 " `%s'\n", pos, status,
				strerror(status)));
			break;
		}

		TRACE(("Icb::_Read(): found extent for offset %" B_PRIdOFF ": (block: "
			"%" B_PRIu32 ", partition: %d, length: %" B_PRIu32 ", type: %d)\n",
			pos, extent.block(), extent.partition(), extent.length(),
			extent.type()));

		switch (extent.type()) {
			case EXTENT_TYPE_RECORDED:
				isEmpty = false;
				break;

			case EXTENT_TYPE_ALLOCATED:
			case EXTENT_TYPE_UNALLOCATED:
				isEmpty = true;
				break;

			default:
				TRACE_ERROR(("Icb::_Read(): Invalid extent type found: %d\n",
					extent.type()));
				status = B_ERROR;
				break;
		}

		if (status != B_OK)
			break;

		// Note the unmapped first block of the total read in
		// the block output parameter if provided
		if (isFirstBlock) {
			isFirstBlock = false;
			if (block)
				*block = extent.block();
		}

		off_t blockOffset
			= pos - off_t((pos >> volume->BlockShift()) << volume->BlockShift());

		size_t readLength = volume->BlockSize() - blockOffset;
		if (bytesLeft < readLength)
			readLength = bytesLeft;
		if (extent.length() < readLength)
			readLength = extent.length();

		TRACE(("Icb::_Read: reading block. offset = %" B_PRIdOFF
			", length: %ld\n", blockOffset, readLength));

		if (isEmpty) {
			TRACE(("Icb::_Read: reading %ld empty bytes as zeros\n",
				readLength));
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// the buffer can be one of a program
			status = user_memset(buffer, 0, readLength);
			if (status != B_OK)
				break;
			// SPDX-SnippetEnd
		} else {
			off_t diskBlock;
			status = volume->MapBlock(extent, &diskBlock);
			if (status != B_OK) {
				TRACE_ERROR(("Icb::_Read: could not map extent\n"));
				break;
			}

			TRACE(("Icb::_Read: %ld bytes from disk block %" B_PRIdOFF " using"
				" block_cache_get_etc()\n", readLength, diskBlock));
			const uint8 *data;
			status = block_cache_get_etc(volume->BlockCache(),
				diskBlock, (const void**)&data);
			if (status != B_OK)
				break;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = user_memcpy(buffer, data + blockOffset, readLength);
			block_cache_put(volume->BlockCache(), diskBlock);
			if (status != B_OK)
				break;
			// SPDX-SnippetEnd
		}

		bytesLeft -= readLength;
		bytesRead += readLength;
		pos += readLength;
		buffer += readLength;
	}

	*length = bytesRead;

	return status;
}


status_t
Icb::GetFileMap(off_t offset, size_t size, file_io_vec *vecs, size_t *count)
{
	switch (_IcbTag().descriptor_flags()) {
		case ICB_DESCRIPTOR_TYPE_SHORT:
		{
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			AllocationDescriptorList<ShortDescriptorAccessor> list(this,
				ShortDescriptorAccessor(fPartition));
			// SPDX-SnippetEnd
			return _GetFileMap(list, offset, size, vecs, count);
		}

		case ICB_DESCRIPTOR_TYPE_LONG:
		{
			AllocationDescriptorList<LongDescriptorAccessor> list(this);
			return _GetFileMap(list, offset, size, vecs, count);
		}

		case ICB_DESCRIPTOR_TYPE_EXTENDED:
		case ICB_DESCRIPTOR_TYPE_EMBEDDED:
		default:
		{
			// TODO: implement?
			return B_UNSUPPORTED;
		}
	}
}


template<class DescriptorList>
status_t
Icb::_GetFileMap(DescriptorList &list, off_t offset, size_t size,
	struct file_io_vec *vecs, size_t *count)
{
	size_t index = 0;
	size_t max = *count;

	while (true) {
		long_address extent;
		bool isEmpty = false;
		status_t status = list.FindExtent(offset, &extent, &isEmpty);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (status == B_OK && extent.type() == EXTENT_TYPE_CONTINUATION)
			status = B_BAD_DATA;
		if (status != B_OK) {
			if (index == 0)
				return status;
			// What comes before this can be read.
			*count = index;
			return B_OK;
		}
		// SPDX-SnippetEnd

		switch (extent.type()) {
			case EXTENT_TYPE_RECORDED:
				isEmpty = false;
				break;

			case EXTENT_TYPE_ALLOCATED:
			case EXTENT_TYPE_UNALLOCATED:
				isEmpty = true;
				break;

			default:
				return B_ERROR;
		}

		if (isEmpty)
			vecs[index].offset = -1;
		else {
			off_t diskBlock;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status = fVolume->MapBlock(extent, &diskBlock);
			if (status != B_OK) {
				if (index == 0)
					return status;
				// What comes before this can be read.
				*count = index;
				return B_OK;
			}
			// SPDX-SnippetEnd
			vecs[index].offset = diskBlock << fVolume->BlockShift();
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		off_t length = extent.length();
		if (!isEmpty && length > (off_t)fVolume->BlockSize()) {
			// All of it must be on this partition, and in one piece.
			const uint32 more = (length - 1) >> fVolume->BlockShift();
			long_address last = extent;
			last.set_block(extent.block() + more);
			off_t lastBlock;
			if (last.block() < extent.block()
				|| fVolume->MapBlock(last, &lastBlock) != B_OK
				|| lastBlock != (vecs[index].offset >> fVolume->BlockShift())
					+ more) {
				length = fVolume->BlockSize();
			}
		}
		// SPDX-SnippetEnd
		vecs[index].length = length;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The size asked for can be larger than off_t holds.
		const bool isLast = size <= (uint64)length
			|| offset + length >= (off_t)Length();
		offset += length;
		size -= length;
		index++;

		if (isLast || index >= max) {
			*count = index;
			return isLast ? B_OK : B_BUFFER_OVERFLOW;
		}
		// SPDX-SnippetEnd
	}

	// can never get here
	return B_ERROR;
}


status_t
Icb::Find(const char *filename, ino_t *id)
{
	TRACE(("Icb::Find: filename = `%s', id = %p\n", filename, id));

	if (!filename || !id)
		return B_BAD_VALUE;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	DirectoryIterator iterator(this);
	DirectoryIterator* i = &iterator;
	status_t status = B_OK;
	// SPDX-SnippetEnd

	ino_t entryId;
	uint32 length = B_FILE_NAME_LENGTH;
	char name[B_FILE_NAME_LENGTH];

	bool foundIt = false;
	while (i->GetNextEntry(name, &length, &entryId) == B_OK) {
		if (strcmp(filename, name) == 0) {
			foundIt = true;
			break;
		}

		// reset overwritten length
		length = B_FILE_NAME_LENGTH;
	}

	if (foundIt)
		*id = entryId;
	else
		status = B_ENTRY_NOT_FOUND;

	return status;
}
