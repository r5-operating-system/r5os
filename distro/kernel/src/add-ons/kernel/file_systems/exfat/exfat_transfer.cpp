/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * File data between the page vectors and the device. This goes past the block
 * cache, which holds the directories, the FAT and the bitmap. A cluster that
 * was a directory can still have changed blocks there, and the cache would
 * write those over the file later. So the blocks are discarded before file
 * data is written to them. That waits for every block that is being written,
 * so it is only done where the cache had something (CachedClusters.h).
 *
 * scripts/exfat-host builds this file against stand-ins to test it.
 */

#include "Inode.h"


static status_t
device_range(int fd, bool write, off_t offset, void* buffer, size_t length)
{
	file_io_vec fileVec;
	fileVec.offset = offset;
	fileVec.length = (off_t)length;
	iovec vec;
	vec.iov_base = buffer;
	vec.iov_len = length;
	uint32 index = 0;
	size_t vecOffset = 0;
	size_t bytes = length;
	status_t status = write
		? write_file_io_vec_pages(fd, &fileVec, 1, &vec, 1, &index, &vecOffset,
			&bytes)
		: read_file_io_vec_pages(fd, &fileVec, 1, &vec, 1, &index, &vecOffset,
			&bytes);
	if (status == B_OK && bytes != length)
		status = B_IO_ERROR;
	return status;
}


status_t
exfat_device_transfer(Volume* volume, Inode* inode, off_t pos,
	const iovec* vecs, size_t count, size_t* _numBytes, bool write)
{
	size_t todo = *_numBytes;
	size_t done = 0;
	uint32 vecIndex = 0;
	size_t vecOff = 0;
	status_t status = B_OK;
	uint32 bsize = volume->BlockSize();
	if (bsize == 0 || (bsize & (bsize - 1)) != 0)
		return B_BAD_VALUE;
	while (done < todo && vecIndex < count && status == B_OK) {
		if (vecOff >= vecs[vecIndex].iov_len) {
			vecIndex++;
			vecOff = 0;
			continue;
		}
		off_t physical = 0;
		off_t run = 0;
		status = inode->FindBlock(pos + (off_t)done, physical, &run,
			(off_t)(todo - done));
		if (status != B_OK)
			break;
		size_t avail = todo - done;
		if ((off_t)avail > run)
			avail = (size_t)run;

		/* Fast path: sector-aligned scatter-gather transfer across multiple
		   iovecs in a single device call (up to 256 KiB per call). */
		uint32 skip = (uint32)((uint64)physical & (bsize - 1));
		if (skip == 0 && avail >= bsize) {
			size_t aligned = avail & ~((size_t)bsize - 1);
			if (aligned > 256 * 1024)
				aligned = 256 * 1024;
			file_io_vec fileVec;
			fileVec.offset = physical;
			fileVec.length = (off_t)aligned;
			size_t transferred = aligned;
			// These calls do not always move the position: a read that starts
			// at the beginning of a vec and ends inside this run returns early.
			// They get a copy, and the position is moved here.
			uint32 ioIndex = vecIndex;
			size_t ioOffset = vecOff;
			if (write && volume->Cached().Contains(physical / bsize,
					aligned / bsize)) {
				block_cache_discard(volume->BlockCache(), physical / bsize,
					aligned / bsize);
			}
			status = write
				? write_file_io_vec_pages(volume->Device(), &fileVec, 1,
					vecs, count, &ioIndex, &ioOffset, &transferred)
				: read_file_io_vec_pages(volume->Device(), &fileVec, 1,
					vecs, count, &ioIndex, &ioOffset, &transferred);
			if (status == B_OK && transferred == 0)
				status = B_IO_ERROR;
			if (status != B_OK)
				break;
			done += transferred;
			vecOff += transferred;
			while (vecIndex < count && vecOff >= vecs[vecIndex].iov_len) {
				vecOff -= vecs[vecIndex].iov_len;
				vecIndex++;
			}
			continue;
		}

		/* Slow path: unaligned head or tail sector via bounce buffer. */
		size_t room = vecs[vecIndex].iov_len - vecOff;
		size_t piece = bsize - skip;
		if (piece > avail)
			piece = avail;
		if (piece > room)
			piece = room;
		// From mount time: a page may have to be written because there is no
		// memory left. Nothing else is locked while this is held.
		MutexLocker bounceLocker(volume->BounceLock());
		uint8* bounce = volume->BounceBuffer();
		off_t sector = physical - (off_t)skip;
		if (write && volume->Cached().Contains(sector / bsize, 1))
			block_cache_discard(volume->BlockCache(), sector / bsize, 1);
		uint8* dest = (uint8*)vecs[vecIndex].iov_base + vecOff;
		if (write && piece != bsize) {
			status = device_range(volume->Device(), false, sector, bounce,
				bsize);
			if (status != B_OK)
				break;
		}
		if (write) {
			memcpy(bounce + skip, dest, piece);
			status = device_range(volume->Device(), true, sector, bounce,
				bsize);
		} else {
			status = device_range(volume->Device(), false, sector, bounce,
				bsize);
			if (status == B_OK)
				memcpy(dest, bounce + skip, piece);
		}
		if (status != B_OK)
			break;
		done += piece;
		vecOff += piece;
		if (vecOff >= vecs[vecIndex].iov_len) {
			vecIndex++;
			vecOff = 0;
		}
	}
	if (status == B_ENTRY_NOT_FOUND && done > 0)
		status = B_OK;
	*_numBytes = done;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Akakor
	// SPDX-License-Identifier: MIT
	// (also after an error: a part of it can be written)
	if (write)
		volume->CountWrite();
	// SPDX-SnippetEnd
	if (status != B_OK) {
		static int32 sTransferReport = 0;
		if (atomic_add(&sTransferReport, 1) == 0) {
			dprintf("exfat: device io ino %" B_PRIdINO " pos %" B_PRIdOFF
				" write %d: %s\n", inode->ID(), pos, write ? 1 : 0,
				strerror(status));
		}
		return status;
	}
	return B_OK;
}
