/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * exFAT updates from the public specification (Microsoft, 2019): allocation
 * bitmap, FAT chains, NoFatChain, directory-entry checksums, name hash,
 * valid data length and the dirty flag. This file does not contain code
 * from Linux fs/exfat, exfatprogs or exfat-fuse. civil_from_days() is
 * Howard Hinnant's public-domain date algorithm (see there).
 */

#ifdef EXFAT_HOST_TEST
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#else
#include "system_dependencies.h"
#endif

#include "exfat.h"
#include "exfat_update.h"

#include <stdlib.h>
#include <string.h>

enum {
	kClusterEnd		= EXFAT_CLUSTER_END,
	kClusterBad		= EXFAT_CLUSTER_BAD,
	kFlagAlloc		= EXFAT_ENTRY_FLAG_ALLOCATION_POSSIBLE,
	kFlagNoFat		= EXFAT_ENTRY_FLAG_NO_FAT_CHAIN,
	kAttrReadOnly	= EXFAT_ENTRY_ATTRIB_READ_ONLY,
	kAttrDirectory	= EXFAT_ENTRY_ATTRIB_SUBDIR,
	kAttrArchive	= EXFAT_ENTRY_ATTRIB_ARCHIVE,
	kTypeFile		= EXFAT_ENTRY_TYPE_FILE,
	kTypeStream		= EXFAT_ENTRY_TYPE_FILEINFO,
	kTypeName		= EXFAT_ENTRY_TYPE_FILENAME,
	kTypeBitmap		= EXFAT_ENTRY_TYPE_BITMAP,
	kTypeUpcase		= EXFAT_ENTRY_TYPE_UPPERCASE,
	kTypeLabel		= EXFAT_ENTRY_TYPE_LABEL,
	kNameMax		= 255,
	kReplacementCharacter	= 0xfffd,
	kDirMax			= 256 * 1024 * 1024,
	kBitmapMax		= 32 * 1024 * 1024,
	kMaxUnreadable	= 16
		// blocks of the FAT that a search for free clusters passes over
};


struct work {
	exfat_store*	store;
	exfat_disk*		disk;
	uint8*			block;
	bool			new_name;
		// A set in two blocks is not written over the old one.
	uint32			unreadable;
};


static uint32
cluster_size(const exfat_disk* disk)
{
	return disk->block_size << disk->blocks_per_cluster_shift;
}


static uint16
r16(const uint8* p)
{
	return (uint16)p[0] | ((uint16)p[1] << 8);
}


static uint32
r32(const uint8* p)
{
	return (uint32)p[0] | ((uint32)p[1] << 8) | ((uint32)p[2] << 16)
		| ((uint32)p[3] << 24);
}


static uint64
r64(const uint8* p)
{
	return (uint64)r32(p) | ((uint64)r32(p + 4) << 32);
}


static void
w16(uint8* p, uint16 value)
{
	p[0] = (uint8)value;
	p[1] = (uint8)(value >> 8);
}


static void
w32(uint8* p, uint32 value)
{
	p[0] = (uint8)value;
	p[1] = (uint8)(value >> 8);
	p[2] = (uint8)(value >> 16);
	p[3] = (uint8)(value >> 24);
}


static void
w64(uint8* p, uint64 value)
{
	w32(p, (uint32)value);
	w32(p + 4, (uint32)(value >> 32));
}


static void
reason(exfat_disk* disk, const char* text)
{
	disk->can_write = false;
	if (disk->read_only_reason[0] == '\0') {
		size_t length = strlen(text);
		if (length > sizeof(disk->read_only_reason) - 1)
			length = sizeof(disk->read_only_reason) - 1;
		memcpy(disk->read_only_reason, text, length);
		disk->read_only_reason[length] = '\0';
	}
}


static status_t
work_open(exfat_store* store, exfat_disk* disk, work* out)
{
	out->store = store;
	out->disk = disk;
	out->new_name = false;
	out->unreadable = 0;
	// Never on the stack: a kernel stack is small, and a disk that is an image
	// file runs another file system on top of these frames.
	out->block = (uint8*)malloc(disk->block_size);
	if (out->block == NULL)
		return B_NO_MEMORY;
	return B_OK;
}


static void
work_close(work* job)
{
	free(job->block);
	job->block = NULL;
}


/*!	The length can be a damaged one from the disk. One that does not fit on the
	volume gives one cluster more than there are, so that it is never taken for a
	small one.
*/
static uint32
clusters_for(const exfat_disk* disk, uint64 length)
{
	if (length == 0)
		return 0;
	uint64 count = (length - 1) / cluster_size(disk) + 1;
	return count > disk->cluster_count ? disk->cluster_count + 1
		: (uint32)count;
}


static status_t
read_block(work* job, uint64 block)
{
	return job->store->read(job->store->cookie, block, job->block, 1);
}


static status_t
write_block(work* job, uint64 block)
{
	return job->store->write(job->store->cookie, block, job->block, 1);
}


static status_t
flush_blocks(work* job, uint64 block, uint32 count)
{
	return job->store->flush(job->store->cookie, block, count);
}


/*!	After an error that leaves a change half done. The blocks that are changed
	already go to the disk first: an unmount drops what a read-only volume still
	has in the block cache, and that can be of files that were closed long ago.
*/
static void
stop_writing(work* job)
{
	if (job->disk->can_write)
		flush_blocks(job, 0, 0);
	job->disk->can_write = false;
}


static uint64
cluster_block(const exfat_disk* disk, uint32 cluster)
{
	return disk->data_block
		+ ((uint64)(cluster - 2) << disk->blocks_per_cluster_shift);
}


static status_t
fat_get(work* job, uint32 cluster, uint32* value)
{
	if (cluster < 2 || cluster > job->disk->cluster_count + 1) {
		stop_writing(job);
		return B_BAD_DATA;
	}
	uint32 per = job->disk->block_size / 4;
	uint64 block = job->disk->fat_block + (uint64)cluster / per;
	status_t status = read_block(job, block);
	if (status != B_OK)
		return status;
	*value = r32(job->block + (cluster % per) * 4);
	return B_OK;
}


static status_t
fat_set(work* job, uint32 cluster, uint32 value)
{
	if (cluster < 2 || cluster > job->disk->cluster_count + 1) {
		stop_writing(job);
		return B_BAD_DATA;
	}
	uint32 per = job->disk->block_size / 4;
	uint64 block = job->disk->fat_block + (uint64)cluster / per;
	status_t status = read_block(job, block);
	if (status != B_OK)
		return status;
	w32(job->block + (cluster % per) * 4, value);
	return write_block(job, block);
}


static bool
cluster_ok(const exfat_disk* disk, uint32 cluster)
{
	return cluster >= 2 && (uint64)cluster <= (uint64)disk->cluster_count + 1;
}


static bool
range_ok(const exfat_disk* disk, uint32 first, uint32 count)
{
	return count > 0 && cluster_ok(disk, first)
		&& (uint64)first + count - 1 <= (uint64)disk->cluster_count + 1;
}


/*!	Whether a file can have these clusters. The numbers come from the disk. A FAT
	chain that ends too early is only seen by following it.
*/
static bool
allocation_ok(const exfat_disk* disk, uint32 first, uint64 length, uint8 flags)
{
	const uint32 count = clusters_for(disk, length);
	if (count == 0)
		return true;
	return count <= disk->cluster_count
		&& range_ok(disk, first, (flags & kFlagNoFat) != 0 ? count : 1);
}


bool
exfat_length_ok(const exfat_disk* disk, const exfat_node* node)
{
	return allocation_ok(disk, node->first_cluster, node->data_length,
		node->flags);
}


static bool
bitmap_test(const exfat_disk* disk, uint32 cluster)
{
	if (!cluster_ok(disk, cluster))
		return true;
	uint32 bit = cluster - 2;
	if (bit / 8 >= disk->bitmap_bytes)
		return true;
	return (disk->bitmap[bit / 8] & (uint8)(1u << (bit % 8))) != 0;
}


static void
bitmap_assign(exfat_disk* disk, uint32 cluster, bool allocated)
{
	if (!cluster_ok(disk, cluster))
		return;
	uint32 bit = cluster - 2;
	if (bit / 8 >= disk->bitmap_bytes)
		return;
	uint8 mask = (uint8)(1u << (bit % 8));
	if (allocated)
		disk->bitmap[bit / 8] |= mask;
	else
		disk->bitmap[bit / 8] &= (uint8)~mask;
}


static status_t
bitmap_flush(work* job, uint32 firstCluster, uint32 count)
{
	exfat_disk* disk = job->disk;
	if (count == 0)
		return B_OK;
	if (!cluster_ok(disk, firstCluster) || disk->bitmap_bytes == 0)
		return B_BAD_DATA;
	uint32 size = cluster_size(disk);
	uint32 firstByte = (firstCluster - 2) / 8;
	if (firstByte >= disk->bitmap_bytes)
		return B_BAD_DATA;
	uint32 lastBit = (firstCluster - 2) + count - 1;
	uint32 lastByte = lastBit / 8;
	if (lastByte >= disk->bitmap_bytes)
		lastByte = disk->bitmap_bytes - 1;
	status_t status = B_OK;
	uint32 byte = firstByte;
	while (byte <= lastByte) {
		uint32 index = byte / size;
		if (index >= disk->bitmap_cluster_count)
			return B_BAD_DATA;
		uint32 within = byte % size;
		uint32 chunk = size - within;
		if (chunk > lastByte - byte + 1)
			chunk = lastByte - byte + 1;
		uint32 cluster = disk->bitmap_clusters[index];
		uint32 done = 0;
		while (done < chunk) {
			uint32 blockOffset = within + done;
			uint64 block = cluster_block(disk, cluster)
				+ blockOffset / disk->block_size;
			uint32 into = blockOffset % disk->block_size;
			uint32 piece = disk->block_size - into;
			if (piece > chunk - done)
				piece = chunk - done;
			status = read_block(job, block);
			if (status != B_OK)
				return status;
			memcpy(job->block + into, disk->bitmap + byte + done, piece);
			status = write_block(job, block);
			if (status != B_OK)
				return status;
			done += piece;
		}
		byte += chunk;
	}
	return B_OK;
}


static status_t
next_cluster(work* job, uint32 first, uint64 dataLength, uint8 flags,
	uint32 cluster, uint32 index, uint32* next)
{
	(void)first;
	uint32 count = clusters_for(job->disk, dataLength);
	if (index + 1 >= count)
		return B_ENTRY_NOT_FOUND;
	if ((flags & kFlagNoFat) != 0) {
		if (!cluster_ok(job->disk, cluster + 1))
			return B_BAD_DATA;
		*next = cluster + 1;
		return B_OK;
	}
	uint32 value;
	status_t status = fat_get(job, cluster, &value);
	if (status != B_OK)
		return status;
	if (value < 2 || value > job->disk->cluster_count + 1)
		return B_BAD_DATA;
	*next = value;
	return B_OK;
}


static status_t
cluster_at(work* job, uint32 first, uint64 dataLength, uint8 flags,
	uint64 byte, uint32* cluster, uint32* within)
{
	uint32 size = cluster_size(job->disk);
	uint64 index = byte / size;
	if (index >= job->disk->cluster_count)
		return B_BAD_DATA;
	if (!cluster_ok(job->disk, first))
		return B_BAD_DATA;
	uint32 current = first;
	if ((flags & kFlagNoFat) != 0) {
		if (index != 0 && index >= clusters_for(job->disk, dataLength))
			return B_ENTRY_NOT_FOUND;
		if (!range_ok(job->disk, first, (uint32)index + 1))
			return B_BAD_DATA;
		current = first + (uint32)index;
		index = 0;
	}
	for (uint64 step = 0; step < index; step++) {
		uint32 next;
		status_t status = next_cluster(job, first, dataLength, flags, current,
			(uint32)step, &next);
		if (status != B_OK)
			return status;
		current = next;
	}
	*cluster = current;
	*within = (uint32)(byte % size);
	return B_OK;
}


static status_t
stream_read(work* job, uint32 first, uint64 dataLength, uint8 flags,
	uint64 offset, uint8* buffer, uint32 length)
{
	if ((uint64)offset + length > dataLength)
		return B_BAD_VALUE;
	uint32 done = 0;
	while (done < length) {
		uint32 cluster;
		uint32 within;
		status_t status = cluster_at(job, first, dataLength, flags,
			offset + done, &cluster, &within);
		if (status != B_OK)
			return status;
		uint32 blockOffset = within;
		uint64 block = cluster_block(job->disk, cluster)
			+ blockOffset / job->disk->block_size;
		uint32 into = blockOffset % job->disk->block_size;
		uint32 piece = job->disk->block_size - into;
		if (piece > length - done)
			piece = length - done;
		status = read_block(job, block);
		if (status != B_OK)
			return status;
		memcpy(buffer + done, job->block + into, piece);
		done += piece;
	}
	return B_OK;
}


static status_t
stream_write(work* job, uint32 first, uint64 dataLength, uint8 flags,
	uint64 offset, const uint8* buffer, uint32 length, bool flush)
{
	if (first < 2 || (uint64)offset + length > dataLength)
		return B_BAD_VALUE;
	uint32 done = 0;
	while (done < length) {
		uint32 cluster;
		uint32 within;
		status_t status = cluster_at(job, first, dataLength, flags,
			offset + done, &cluster, &within);
		if (status != B_OK)
			return status;
		uint64 block = cluster_block(job->disk, cluster)
			+ within / job->disk->block_size;
		uint32 into = within % job->disk->block_size;
		uint32 piece = job->disk->block_size - into;
		if (piece > length - done)
			piece = length - done;
		status = read_block(job, block);
		if (status != B_OK)
			return status;
		if (buffer == NULL)
			memset(job->block + into, 0, piece);
		else
			memcpy(job->block + into, buffer + done, piece);
		status = write_block(job, block);
		if (status != B_OK)
			return status;
		if (flush) {
			status = flush_blocks(job, block, 1);
			if (status != B_OK)
				return status;
		}
		done += piece;
	}
	return B_OK;
}


static status_t
zero_cluster(work* job, uint32 cluster)
{
	uint32 blocks = 1u << job->disk->blocks_per_cluster_shift;
	uint64 start = cluster_block(job->disk, cluster);
	memset(job->block, 0, job->disk->block_size);
	for (uint32 index = 0; index < blocks; index++) {
		status_t status = write_block(job, start + index);
		if (status != B_OK)
			return status;
	}
	return flush_blocks(job, start, blocks);
}


static bool
bitmap_run_free(const exfat_disk* disk, uint32 start, uint32 count)
{
	if (!range_ok(disk, start, count))
		return false;
	for (uint32 index = 0; index < count; index++) {
		if (bitmap_test(disk, start + index))
			return false;
	}
	return true;
}


static status_t
bitmap_give(work* job, uint32 start, uint32 count)
{
	if (!range_ok(job->disk, start, count))
		return B_BAD_DATA;
	for (uint32 index = 0; index < count; index++) {
		if (bitmap_test(job->disk, start + index)) {
			bitmap_assign(job->disk, start + index, false);
			job->disk->free_clusters++;
		}
	}
	return bitmap_flush(job, start, count);
}


static status_t
bitmap_take(work* job, uint32 start, uint32 count)
{
	if (!bitmap_run_free(job->disk, start, count))
		return B_BAD_DATA;
	for (uint32 index = 0; index < count; index++) {
		bitmap_assign(job->disk, start + index, true);
		if (job->disk->free_clusters > 0)
			job->disk->free_clusters--;
	}
	status_t status = bitmap_flush(job, start, count);
	if (status != B_OK) {
		// Nobody gets them. What is on the disk of it does no harm.
		bitmap_give(job, start, count);
	}
	return status;
}


/*!	Whether a search for free clusters can go on after an error of the disk in
	the FAT. \a _last is the last cluster in the same block of the FAT then. The
	next searches begin behind it. A disk that is gone gives an error for each
	block, so there is a limit.
*/
static bool
skip_unreadable(work* job, status_t status, uint32 cluster, uint32* _last)
{
	if (status != B_IO_ERROR || job->unreadable >= kMaxUnreadable)
		return false;
	job->unreadable++;
	const uint32 end = job->disk->cluster_count + 1;
	const uint32 perBlock = job->disk->block_size / 4;
	const uint32 left = perBlock - 1 - cluster % perBlock;
	*_last = end - cluster > left ? cluster + left : end;
	job->disk->hint = *_last < end ? *_last + 1 : 2;
	return true;
}


/*!	Takes free clusters that lie side by side. When the FAT says that one of them
	is bad, none is taken: \a _bad is that one then, and it is not free any more.
	When the FAT cannot be read there, \a _bad is the last cluster to pass over.
	Otherwise \a _bad is 0.
*/
static status_t
take_run(work* job, uint32 start, uint32 count, uint32* _bad)
{
	*_bad = 0;
	if (!range_ok(job->disk, start, count))
		return B_BAD_DATA;
	const uint32 perBlock = job->disk->block_size / 4;
	const uint32 end = start + count;
	uint32 cluster = start;
	while (cluster < end) {
		status_t status = read_block(job,
			job->disk->fat_block + (uint64)cluster / perBlock);
		if (skip_unreadable(job, status, cluster, _bad))
			return B_OK;
		if (status != B_OK)
			return status;
		do {
			if (r32(job->block + (cluster % perBlock) * 4) == kClusterBad) {
				*_bad = cluster;
				return bitmap_take(job, cluster, 1);
			}
			cluster++;
		} while (cluster < end && cluster % perBlock != 0);
	}
	return bitmap_take(job, start, count);
}


static uint32
bitmap_next_free(const exfat_disk* disk, uint32 from, uint32 limit)
{
	if (from < 2 || from > limit)
		return limit + 1;
	uint32 bit = from - 2;
	uint32 end = limit - 2;
	while (bit <= end && (bit & 7) != 0) {
		if ((disk->bitmap[bit / 8] & (uint8)(1u << (bit & 7))) == 0)
			return bit + 2;
		bit++;
	}
	if (bit > end)
		return limit + 1;
	uint32 byte = bit / 8;
	uint32 endByte = end / 8;
	while (byte + 8 <= endByte) {
		uint64 word;
		memcpy(&word, disk->bitmap + byte, sizeof(word));
		if (word != ~(uint64)0)
			break;
		byte += 8;
	}
	while (byte <= endByte && disk->bitmap[byte] == 0xff)
		byte++;
	if (byte > endByte)
		return limit + 1;
	uint32 candidate = byte * 8;
	for (uint32 sub = 0; sub < 8 && candidate + sub <= end; sub++) {
		if ((disk->bitmap[byte] & (uint8)(1u << sub)) == 0)
			return candidate + sub + 2;
	}
	return limit + 1;
}


static status_t
alloc_one(work* job, uint32* cluster)
{
	exfat_disk* disk = job->disk;
	if (disk->free_clusters == 0)
		return B_DEVICE_FULL;
	uint32 last = disk->cluster_count + 1;
	uint32 hint = (disk->hint >= 2 && disk->hint <= last) ? disk->hint : 2;
	for (int pass = 0; pass < 2; pass++) {
		uint32 cursor = pass == 0 ? hint : 2;
		uint32 end = pass == 0 ? last : (hint > 2 ? hint - 1 : 0);
		if (end < cursor)
			continue;
		while (cursor <= end) {
			uint32 candidate = bitmap_next_free(disk, cursor, end);
			if (candidate > end)
				break;
			uint32 fat;
			status_t status = fat_get(job, candidate, &fat);
			uint32 skipped;
			if (skip_unreadable(job, status, candidate, &skipped)) {
				cursor = skipped + 1;
				continue;
			}
			if (status != B_OK)
				return status;
			if (fat == kClusterBad) {
				status = bitmap_take(job, candidate, 1);
				if (status != B_OK)
					return status;
				cursor = candidate + 1;
				continue;
			}
			status = bitmap_take(job, candidate, 1);
			if (status != B_OK)
				return status;
			disk->hint = candidate < last ? candidate + 1 : 2;
			*cluster = candidate;
			return B_OK;
		}
	}
	return B_DEVICE_FULL;
}


static status_t
alloc_run(work* job, uint32 count, uint32 prefer, uint32* first)
{
	exfat_disk* disk = job->disk;
	if (count == 0)
		return B_BAD_VALUE;
	if (disk->free_clusters < count)
		return B_DEVICE_FULL;
	uint32 last = disk->cluster_count + 1;
	uint32 bad;
	if (bitmap_run_free(disk, prefer, count)) {
		status_t status = take_run(job, prefer, count, &bad);
		if (status != B_OK)
			return status;
		if (bad == 0) {
			*first = prefer;
			disk->hint = (uint64)prefer + count <= last ? prefer + count : 2;
			return B_OK;
		}
	}
	uint32 hint = (disk->hint >= 2 && disk->hint <= last) ? disk->hint : 2;
	for (int pass = 0; pass < 2; pass++) {
		uint32 start = pass == 0 ? hint : 2;
		uint32 limit = pass == 0 ? last : (hint > 2 ? hint - 1 : 0);
		if (limit < start)
			continue;
		while (start <= limit && (uint64)start + count - 1 <= last) {
			start = bitmap_next_free(disk, start, limit);
			if (start > limit || (uint64)start + count - 1 > last)
				break;
			uint32 begin = start;
			uint32 run = 0;
			while (start <= last && !bitmap_test(disk, start)) {
				run++;
				start++;
				if (run == count) {
					status_t status = take_run(job, begin, count, &bad);
					if (status != B_OK)
						return status;
					if (bad != 0) {
						start = bad + 1;
						begin = start;
						run = 0;
						continue;
					}
					*first = begin;
					disk->hint = (uint64)begin + count <= last
						? begin + count : 2;
					return B_OK;
				}
			}
			if (start <= last)
				start++;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


static status_t
mark_dirty(work* job)
{
	exfat_disk* disk = job->disk;
	if (!disk->can_write)
		return B_READ_ONLY_DEVICE;
	if (disk->dirty)
		return B_OK;
	status_t status = read_block(job, 0);
	if (status != B_OK)
		return status;
	uint16 flags = r16(job->block + 106);
	flags = (uint16)(flags | EXFAT_VOLUME_FLAG_VOLUME_DIRTY);
	w16(job->block + 106, flags);
	status = write_block(job, 0);
	if (status != B_OK)
		return status;
	status = flush_blocks(job, 0, 1);
	if (status != B_OK)
		return status;
	disk->volume_flags = flags;
	disk->dirty = true;
	return B_OK;
}


static uint16
entry_checksum(const uint8* bytes, uint32 entries)
{
	uint32 length = entries * 32;
	uint16 sum = 0;
	for (uint32 index = 0; index < length; index++) {
		if (index == 2 || index == 3)
			continue;
		sum = (uint16)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + bytes[index]);
	}
	return sum;
}


static uint16
name_hash(const uint16* name, uint8 units)
{
	uint16 hash = 0;
	for (uint8 index = 0; index < units; index++) {
		uint8 bytes[2];
		w16(bytes, name[index]);
		hash = (uint16)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + bytes[0]);
		hash = (uint16)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + bytes[1]);
	}
	return hash;
}


uint16
exfat_upcase(const exfat_disk* disk, uint16 code)
{
	if (disk->upcase != NULL)
		return disk->upcase[code];
	if (code >= 'a' && code <= 'z')
		return (uint16)(code - 32);
	return code;
}


static bool
name_equal(const exfat_disk* disk, const uint16* left, const uint16* right,
	uint8 units)
{
	for (uint8 index = 0; index < units; index++) {
		if (exfat_upcase(disk, left[index]) != exfat_upcase(disk, right[index]))
			return false;
	}
	return true;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: Howard Hinnant (public domain)
// SPDX-License-Identifier: LicenseRef-Public-Domain
// civil_from_days() is Howard Hinnant's algorithm from "chrono-Compatible
// Low-Level Date Algorithms"
// (https://howardhinnant.github.io/date_algorithms.html), which he donated to
// the public domain. Only the types and the way the result is returned are
// R5's.
static void
civil_from_days(int64 days, int* year, unsigned* month, unsigned* day)
{
	days += 719468;
	int64 era = (days >= 0 ? days : days - 146096) / 146097;
	unsigned doe = (unsigned)(days - era * 146097);
	unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
	int y = (int)yoe + (int)era * 400;
	unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
	unsigned mp = (5 * doy + 2) / 153;
	unsigned d = doy - (153 * mp + 2) / 5 + 1;
	unsigned m = mp < 10 ? mp + 3 : mp - 9;
	y += (m <= 2);
	*year = y;
	*month = m;
	*day = d;
}
// SPDX-SnippetEnd


static void
pack_time(const exfat_time* time, uint8* timestamp, uint8* tenMs, uint8* utc)
{
	int64 local = time->unix_seconds;
	int32 offset = time->offset_minutes;
	bool valid = time->offset_valid;
	if (valid && (offset % 15) != 0) {
		local = time->unix_seconds;
		offset = 0;
		valid = true;
	} else if (valid)
		local += (int64)offset * 60;
	if (local < 0)
		local = 0;
	int64 days = local / 86400;
	int seconds = (int)(local % 86400);
	int year;
	unsigned month;
	unsigned day;
	civil_from_days(days, &year, &month, &day);
	if (year < 1980) {
		year = 1980;
		month = 1;
		day = 1;
		seconds = 0;
	} else if (year > 2107) {
		year = 2107;
		month = 12;
		day = 31;
		seconds = 86398;
	}
	int hour = seconds / 3600;
	int minute = (seconds / 60) % 60;
	int second = seconds % 60;
	uint16 clock = (uint16)(((hour & 31) << 11) | ((minute & 63) << 5)
		| ((second / 2) & 31));
	uint16 date = (uint16)(((year - 1980) << 9) | ((month & 15) << 5)
		| (day & 31));
	w16(timestamp, clock);
	w16(timestamp + 2, date);
	if (tenMs != NULL) {
		int extra = (second % 2) * 100 + time->nanoseconds / 10000000;
		if (extra > 199)
			extra = 199;
		if (extra < 0)
			extra = 0;
		*tenMs = (uint8)extra;
	}
	if (utc != NULL) {
		if (!valid)
			*utc = 0;
		else {
			int quarters = offset / 15;
			if (quarters > 63)
				quarters = 63;
			if (quarters < -64)
				quarters = -64;
			*utc = (uint8)((quarters & 0x7f) | EXFAT_UTC_OFFSET_VALID);
		}
	}
}


static status_t
utf8_to_utf16(const char* text, uint16* name, uint8* units)
{
	if (text == NULL || text[0] == '\0')
		return B_BAD_VALUE;
	uint32 count = 0;
	const uint8* cursor = (const uint8*)text;
	while (*cursor != 0) {
		uint32 code;
		uint8 lead = *cursor++;
		if (lead < 0x80) {
			code = lead;
		} else if ((lead & 0xe0) == 0xc0) {
			if ((cursor[0] & 0xc0) != 0x80)
				return B_BAD_VALUE;
			code = ((uint32)(lead & 0x1f) << 6) | (cursor[0] & 0x3f);
			cursor += 1;
			if (code < 0x80)
				return B_BAD_VALUE;
		} else if ((lead & 0xf0) == 0xe0) {
			if ((cursor[0] & 0xc0) != 0x80 || (cursor[1] & 0xc0) != 0x80)
				return B_BAD_VALUE;
			code = ((uint32)(lead & 0x0f) << 12) | ((uint32)(cursor[0] & 0x3f) << 6)
				| (cursor[1] & 0x3f);
			cursor += 2;
			if (code < 0x800 || (code >= 0xd800 && code <= 0xdfff))
				return B_BAD_VALUE;
		} else if ((lead & 0xf8) == 0xf0) {
			if ((cursor[0] & 0xc0) != 0x80 || (cursor[1] & 0xc0) != 0x80
				|| (cursor[2] & 0xc0) != 0x80)
				return B_BAD_VALUE;
			code = ((uint32)(lead & 0x07) << 18) | ((uint32)(cursor[0] & 0x3f) << 12)
				| ((uint32)(cursor[1] & 0x3f) << 6) | (cursor[2] & 0x3f);
			cursor += 3;
			if (code < 0x10000 || code > 0x10ffff)
				return B_BAD_VALUE;
		} else
			return B_BAD_VALUE;
		if (code < 0x10000) {
			if (count + 1 > kNameMax)
				return B_NAME_TOO_LONG;
			name[count++] = (uint16)code;
		} else {
			if (count + 2 > kNameMax)
				return B_NAME_TOO_LONG;
			code -= 0x10000;
			name[count++] = (uint16)(0xd800 + (code >> 10));
			name[count++] = (uint16)(0xdc00 + (code & 0x3ff));
		}
	}
	if (count == 0)
		return B_BAD_VALUE;
	if (count == 1 && name[0] == '.')
		return B_BAD_VALUE;
	if (count == 2 && name[0] == '.' && name[1] == '.')
		return B_BAD_VALUE;
	*units = (uint8)count;
	return B_OK;
}


//!	The name of a new entry.
static status_t
new_name(const char* text, uint16* name, uint8* units)
{
	status_t status = utf8_to_utf16(text, name, units);
	if (status != B_OK)
		return status;
	for (uint32 index = 0; index < *units; index++) {
		uint16 code = name[index];
		if (code < 0x20 || code == '"' || code == '*' || code == '/'
			|| code == ':' || code == '<' || code == '>' || code == '?'
			|| code == '\\' || code == '|')
			return B_BAD_VALUE;
	}
	return B_OK;
}


static status_t
dir_transfer(work* job, const exfat_node* directory, uint64 offset, uint8* data,
	const uint8* source, uint32 length, bool flush)
{
	if (directory->first_cluster < 2)
		return B_BAD_DATA;
	if (offset + length > directory->data_length)
		return B_BAD_VALUE;
	return source == NULL && data != NULL
		? stream_read(job, directory->first_cluster, directory->data_length,
			directory->flags, offset, data, length)
		: stream_write(job, directory->first_cluster, directory->data_length,
			directory->flags, offset, source, length, flush);
}


static bool
one_block(const exfat_disk* disk, uint64 offset, uint32 bytes)
{
	if (bytes == 0)
		return true;
	return (offset / disk->block_size)
		== ((offset + bytes - 1) / disk->block_size);
}


/*!	Whether an entry is the last one in its block. A set that starts there has its
	checksum in one block, and the size and the first cluster, which are in the
	second entry, in the next one. The disk can get only one of the two, and then
	the file cannot be found any more. No set is placed there. All that is behind
	the second entry only changes with the name.
*/
static bool
ends_block(const exfat_disk* disk, uint32 index)
{
	return (index + 1) % (disk->block_size / 32) == 0;
}


static status_t
read_set(work* job, const exfat_node* directory, uint32 index, uint8* bytes,
	uint32 entries)
{
	return dir_transfer(job, directory, (uint64)index * 32, bytes, NULL,
		entries * 32, false);
}


static status_t
write_set(work* job, const exfat_node* directory, uint32 index,
	const uint8* bytes, uint32 entries)
{
	uint64 offset = (uint64)index * 32;
	uint32 length = entries * 32;
	if (one_block(job->disk, offset, length))
		return dir_transfer(job, directory, offset, NULL, bytes, length, false);

	uint8 stackCopy[19 * 32];
	uint8* copy = entries <= 19 ? stackCopy : (uint8*)malloc(length);
	if (copy == NULL)
		return B_NO_MEMORY;
	memcpy(copy, bytes, length);
	uint8 type = copy[0];
	copy[0] = (uint8)(type & (uint8)~EXFAT_ENTRY_TYPE_IN_USE);
	if (copy[0] == 0)
		copy[0] = EXFAT_ENTRY_TYPE_FILE & (uint8)~EXFAT_ENTRY_TYPE_IN_USE;
	status_t status = dir_transfer(job, directory, offset, NULL, copy, length,
		false);
	if (status == B_OK) {
		copy[0] = type;
		status = dir_transfer(job, directory, offset, NULL, copy, 1, false);
	}
	if (status != B_OK) {
		// The part that was written must not keep these entries in use.
		for (uint32 at = 0; at < length; at += 32)
			copy[at] = (uint8)(copy[at] & (uint8)~EXFAT_ENTRY_TYPE_IN_USE);
		dir_transfer(job, directory, offset, NULL, copy, length, false);
	}
	if (copy != stackCopy)
		free(copy);
	return status;
}


/*!	After an error the set is in use as before, or nothing more is written to
	the volume.
*/
static status_t
deactivate_set(work* job, const exfat_node* directory, uint32 index,
	uint32 entries)
{
	uint32 length = entries * 32;
	// behind the entries: their types from before
	uint8 stackBytes[19 * 33];
	uint8* bytes = entries <= 19 ? stackBytes
		: (uint8*)malloc(length + entries);
	if (bytes == NULL)
		return B_NO_MEMORY;
	uint8* types = bytes + length;
	status_t status = read_set(job, directory, index, bytes, entries);
	if (status == B_OK) {
		for (uint32 entry = 0; entry < entries; entry++) {
			uint8 type = bytes[entry * 32];
			types[entry] = type;
			if (type >= EXFAT_ENTRY_TYPE_IN_USE)
				bytes[entry * 32]
					= (uint8)(type & (uint8)~EXFAT_ENTRY_TYPE_IN_USE);
		}
		if (one_block(job->disk, (uint64)index * 32, length)) {
			status = dir_transfer(job, directory, (uint64)index * 32, NULL,
				bytes, length, false);
		} else {
			uint32 entry = 0;
			while (status == B_OK && entry < entries) {
				status = dir_transfer(job, directory,
					(uint64)(index + entry) * 32, NULL, bytes + entry * 32, 1,
					false);
				if (status == B_OK)
					entry++;
			}
			if (status != B_OK && entry > 0) {
				// Without its first entry the name is gone from the disk, but
				// the caller will keep the file.
				status_t restored = B_OK;
				while (restored == B_OK && entry > 0) {
					entry--;
					restored = dir_transfer(job, directory,
						(uint64)(index + entry) * 32, NULL, types + entry, 1,
						false);
				}
				if (status != B_NO_MEMORY || restored != B_OK)
					stop_writing(job);
			}
		}
	}
	if (bytes != stackBytes)
		free(bytes);
	return status;
}


static uint32
set_entries_of(const uint8* primary)
{
	uint8 type = primary[0];
	if (type == 0 || type < EXFAT_ENTRY_TYPE_IN_USE)
		return 1;
	if (type == kTypeBitmap || type == kTypeUpcase || type == kTypeLabel)
		return 1;
	if ((type & EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY) != 0)
		return 1;
	return (uint32)primary[1] + 1;
}


struct dir_cursor {
	uint32		cluster;
	uint32		cluster_index;
	uint64		cached_block;
	bool		has_block;
};


static status_t
dir_read_entry_seq(work* job, const exfat_node* directory, dir_cursor* cur,
	uint32 index, uint8 out[32])
{
	uint64 byteOffset = (uint64)index * 32;
	if (byteOffset + 32 > directory->data_length)
		return B_BAD_VALUE;
	uint32 csize = cluster_size(job->disk);
	uint32 targetClusterIdx = (uint32)(byteOffset / csize);
	if (targetClusterIdx >= job->disk->cluster_count)
		return B_BAD_DATA;
	uint32 withinCluster = (uint32)(byteOffset % csize);
	if (!cur->has_block || targetClusterIdx < cur->cluster_index) {
		cur->cluster = directory->first_cluster;
		cur->cluster_index = 0;
		cur->has_block = false;
	}
	if (!cluster_ok(job->disk, directory->first_cluster))
		return B_BAD_DATA;
	if ((directory->flags & kFlagNoFat) != 0) {
		if (!range_ok(job->disk, directory->first_cluster,
				targetClusterIdx + 1)) {
			return B_BAD_DATA;
		}
		cur->cluster = directory->first_cluster + targetClusterIdx;
		cur->cluster_index = targetClusterIdx;
	} else {
		while (cur->cluster_index < targetClusterIdx) {
			uint32 next;
			status_t status = next_cluster(job, directory->first_cluster,
				directory->data_length, directory->flags, cur->cluster,
				cur->cluster_index, &next);
			if (status != B_OK)
				return status;
			cur->cluster = next;
			cur->cluster_index++;
			cur->has_block = false;
		}
	}
	uint64 block = cluster_block(job->disk, cur->cluster)
		+ withinCluster / job->disk->block_size;
	if (!cur->has_block || cur->cached_block != block) {
		status_t status = read_block(job, block);
		if (status != B_OK)
			return status;
		cur->cached_block = block;
		cur->has_block = true;
	}
	memcpy(out, job->block + (withinCluster % job->disk->block_size), 32);
	return B_OK;
}


/*!	How many entries the set at \a index really has. After a power cut the disk
	can have its first block and not the next one. Then it is no file, and it ends
	where something else starts, as in DirectoryIterator: \a _cut is true then. A
	set in one block cannot be cut. When entries are missing there, something
	else has damaged it. \a cursor may be NULL.
*/
static status_t
set_extent(work* job, const exfat_node* directory, dir_cursor* cursor,
	uint32 index, const uint8* primary, uint32* _entries, bool* _cut)
{
	const uint8 kSecondary
		= EXFAT_ENTRY_TYPE_IN_USE | EXFAT_ENTRY_TYPE_CATEGORY_SECONDARY;
	const uint32 capacity = (uint32)(directory->data_length / 32);
	const uint32 count = set_entries_of(primary);
	*_entries = count;
	*_cut = false;
	for (uint32 entry = 1; entry < count; entry++) {
		uint8 bytes[32] = {};
		if (index + entry < capacity) {
			const status_t status = cursor != NULL
				? dir_read_entry_seq(job, directory, cursor, index + entry, bytes)
				: read_set(job, directory, index + entry, bytes, 1);
			if (status != B_OK)
				return status;
		}
		if ((bytes[0] & kSecondary) != kSecondary) {
			*_entries = entry;
			*_cut = !one_block(job->disk, (uint64)index * 32, count * 32);
			return B_OK;
		}
	}
	return B_OK;
}


static status_t
grow_directory(work* job, exfat_node* parent, exfat_node* directory);

static status_t
shrink_allocation(work* job, exfat_node* parent, exfat_node* node,
	uint64 dataLength, uint64 validLength, const exfat_time* now, bool stamp);

/*!	Clears \a count entries behind the end of a folder, at \a index. They must
	be empty, but after a power cut the disk can have the second block of a new
	set and not the first one. Without this, a new file at the end of the folder
	would bring them back, with clusters that can be of another file by now.
	They are cleared on the disk before the end moves, also when that failed the
	last time.
*/
static status_t
clear_behind_end(work* job, const exfat_node* directory, uint32 index,
	uint32 count)
{
	static const uint8 kEmpty[32] = {};
	for (uint32 end = index + count; index < end; index++) {
		uint8 entry[32];
		status_t status = read_set(job, directory, index, entry, 1);
		if (status == B_OK && entry[0] != 0) {
			status = mark_dirty(job);
			if (status == B_OK) {
				status = dir_transfer(job, directory, (uint64)index * 32, NULL,
					kEmpty, 32, false);
			}
			job->disk->clear_unwritten = true;
		}
		if (status != B_OK)
			return status;
	}
	if (!job->disk->clear_unwritten)
		return B_OK;
	const status_t status = flush_blocks(job, 0, 0);
	if (status == B_OK)
		job->disk->clear_unwritten = false;
	return status;
}


static status_t
find_slot(work* job, exfat_node* parent, exfat_node* directory, uint32 need,
	uint32 avoidIndex, uint32 avoidCount, uint32* slot)
{
	uint32 capacity = (uint32)(directory->data_length / 32);
	uint32 index = 0;
	// Without it, each entry would be looked up from the start of the FAT chain.
	// It has to begin again after anything else that uses job->block.
	dir_cursor cursor;
	memset(&cursor, 0, sizeof(cursor));
	while (index < capacity) {
		uint8 primary[32];
		status_t status = dir_read_entry_seq(job, directory, &cursor, index,
			primary);
		if (status != B_OK)
			return status;
		uint8 type = primary[0];
		if (type == 0) {
			const uint32 skipped = ends_block(job->disk, index) ? 1 : 0;
			if (capacity - index < need + skipped) {
				status = grow_directory(job, parent, directory);
				if (status != B_OK)
					return status;
				capacity = (uint32)(directory->data_length / 32);
				memset(&cursor, 0, sizeof(cursor));
				continue;
			}
			// The new set, and the entry behind it: that is the new end.
			uint32 behind = need + skipped;
			if (behind > capacity - index - 1)
				behind = capacity - index - 1;
			status = clear_behind_end(job, directory, index + 1, behind);
			if (status != B_OK)
				return status;
			if (skipped != 0) {
				// A 0 here would be the end of the folder: make it an entry
				// that is not in use.
				primary[0] = EXFAT_ENTRY_TYPE_FILE
					& (uint8)~EXFAT_ENTRY_TYPE_IN_USE;
				status = dir_transfer(job, directory, (uint64)index * 32, NULL,
					primary, 32, false);
				if (status != B_OK)
					return status;
			}
			*slot = index + skipped;
			return B_OK;
		}
		uint32 entries;
		bool cut;
		status = set_extent(job, directory, &cursor, index, primary, &entries,
			&cut);
		if (status != B_OK)
			return status;
		if (cut && type == kTypeFile) {
			// Nobody can open it. Its place is free.
			status = mark_dirty(job);
			if (status == B_OK)
				status = deactivate_set(job, directory, index, entries);
			if (status != B_OK)
				return status;
			memset(&cursor, 0, sizeof(cursor));
			continue;
		}
		bool unused = type < EXFAT_ENTRY_TYPE_IN_USE;
		if (unused) {
			uint32 run = 0;
			uint32 start = index;
			while (index < capacity) {
				status = dir_read_entry_seq(job, directory, &cursor, index,
					primary);
				if (status != B_OK)
					return status;
				if (primary[0] == 0 || primary[0] >= EXFAT_ENTRY_TYPE_IN_USE)
					break;
				bool overlaps = !(index + 1 <= avoidIndex
					|| index >= avoidIndex + avoidCount);
				if (overlaps)
					run = 0;
				else if (run != 0 || !ends_block(job->disk, index))
					run++;
				index++;
				if (run == need) {
					*slot = index - need;
					return B_OK;
				}
				(void)start;
			}
			continue;
		}
		index += entries;
	}
	status_t status = grow_directory(job, parent, directory);
	if (status != B_OK)
		return status;
	return find_slot(job, parent, directory, need, avoidIndex, avoidCount, slot);
}


/*!	Writes a set of entries that is in more than one block over the old one. The
	first entry has the checksum, and goes last.
*/
static status_t
replace_set(work* job, const exfat_node* directory, uint32 index,
	const uint8* bytes, uint32 entries)
{
	uint8* old = (uint8*)malloc(entries * 32);
	if (old == NULL)
		return B_NO_MEMORY;
	status_t status = read_set(job, directory, index, old, entries);
	uint32 entry = entries;
	while (status == B_OK && entry > 0) {
		status = dir_transfer(job, directory, (uint64)(index + entry - 1) * 32,
			NULL, bytes + (entry - 1) * 32, 32, false);
		if (status == B_OK)
			entry--;
	}
	if (status != B_OK && entry < entries) {
		// With half of the new set the checksum is wrong, and the file cannot
		// be found any more: put back what was there.
		status_t restored = B_OK;
		for (; restored == B_OK && entry < entries; entry++) {
			restored = dir_transfer(job, directory,
				(uint64)(index + entry) * 32, NULL, old + entry * 32, 32,
				false);
		}
		if (restored != B_OK)
			job->disk->can_write = false;
		else if (status != B_NO_MEMORY)
			stop_writing(job);
	}
	free(old);
	return status;
}


struct entry_set {
	const exfat_node*	directory;
	uint32				index;
	uint32				entries;
};


static status_t
set_block(work* job, const entry_set& set, uint32 entry, uint64* block)
{
	uint32 cluster;
	uint32 within;
	status_t status = cluster_at(job, set.directory->first_cluster,
		set.directory->data_length, set.directory->flags,
		(uint64)(set.index + entry) * 32, &cluster, &within);
	if (status == B_OK) {
		*block = cluster_block(job->disk, cluster)
			+ within / job->disk->block_size;
	}
	return status;
}


/*!	Looks if two sets are in one and the same block. */
static status_t
same_block(work* job, const entry_set& one, const entry_set& other, bool* same)
{
	uint64 blocks[4] = {};
	status_t status = set_block(job, one, 0, &blocks[0]);
	if (status == B_OK)
		status = set_block(job, one, one.entries - 1, &blocks[1]);
	if (status == B_OK)
		status = set_block(job, other, 0, &blocks[2]);
	if (status == B_OK)
		status = set_block(job, other, other.entries - 1, &blocks[3]);
	*same = blocks[0] == blocks[1] && blocks[0] == blocks[2]
		&& blocks[0] == blocks[3];
	return status;
}


/*!	Writes the set \a added to the disk before the \a count sets of \a removed
	go. The block cache writes in any order, and goes on after a block that it
	cannot write: without this the old name could be gone from the disk while
	the new one is not there. Nothing is needed when all of them are in one
	block. If not, all that changed is written: the folder of the new name can
	have a new cluster, or be new itself. After an error \a added is not in use
	any more, and the removed ones still are.
*/
static status_t
flush_before_removal(work* job, const entry_set& added,
	const entry_set* removed, uint32 count)
{
	status_t status = B_OK;
	bool oneBlock = true;
	for (uint32 i = 0; status == B_OK && oneBlock && i < count; i++)
		status = same_block(job, added, removed[i], &oneBlock);
	if (status == B_OK && !oneBlock)
		status = flush_blocks(job, 0, 0);
	if (status != B_OK
		&& deactivate_set(job, added.directory, added.index, added.entries)
			!= B_OK) {
		// Two entries have the same clusters now.
		stop_writing(job);
	}
	return status;
}


static status_t
place_set(work* job, exfat_node* parent, exfat_node* directory, uint32* index,
	uint32 oldEntries, const uint8* bytes, uint32 entries, bool* relocated)
{
	*relocated = false;
	// Only for this set: a folder that has to grow for it is placed as always.
	const bool newName = job->new_name;
	job->new_name = false;
	uint64 offset = (uint64)(*index) * 32;
	if (oldEntries == entries && *index != ~(uint32)0
		&& offset + entries * 32 <= directory->data_length) {
		uint32 block = job->disk->block_size;
		if (block != 0
			&& offset / block == (offset + entries * 32 - 1) / block) {
			return dir_transfer(job, directory, offset, NULL, bytes,
				entries * 32, false);
		}
		// The disk could get one of the two blocks only, and with half of the
		// new name the file is found under neither.
		if (!newName)
			return replace_set(job, directory, *index, bytes, entries);
	}
	uint32 avoidIndex = *index;
	uint32 avoidCount = oldEntries;
	if (*index == ~(uint32)0) {
		avoidIndex = 0;
		avoidCount = 0;
	}
	uint32 slot = 0;
	status_t status = find_slot(job, parent, directory, entries, avoidIndex,
		avoidCount, &slot);
	if (status != B_OK)
		return status;
	status = write_set(job, directory, slot, bytes, entries);
	if (status != B_OK)
		return status;
	if (*index != ~(uint32)0 && oldEntries != 0) {
		const entry_set added = { directory, slot, entries };
		const entry_set old = { directory, *index, oldEntries };
		status = flush_before_removal(job, added, &old, 1);
		if (status != B_OK)
			return status;
		status = deactivate_set(job, directory, *index, oldEntries);
		if (status != B_OK) {
			// Two entries have the same clusters now. Without memory the old
			// one is still whole, and the new one can go.
			if (status != B_NO_MEMORY || !job->disk->can_write
				|| deactivate_set(job, directory, slot, entries) != B_OK) {
				stop_writing(job);
			}
			return status;
		}
	}
	*index = slot;
	*relocated = true;
	return B_OK;
}


static status_t
load_chain(work* job, uint32 first, uint32** clusters, uint32* count)
{
	uint32* list = NULL;
	uint32 used = 0;
	uint32 capacity = 0;
	uint32 cluster = first;
	uint32 guard = 0;
	while (cluster >= 2 && cluster <= job->disk->cluster_count + 1
		&& guard++ <= job->disk->cluster_count) {
		if (used == capacity) {
			uint32 nextCap = capacity == 0 ? 8 : capacity * 2;
			uint32* grown = (uint32*)realloc(list, nextCap * sizeof(uint32));
			if (grown == NULL) {
				free(list);
				return B_NO_MEMORY;
			}
			list = grown;
			capacity = nextCap;
		}
		list[used++] = cluster;
		uint32 next;
		status_t status = fat_get(job, cluster, &next);
		if (status != B_OK) {
			free(list);
			return status;
		}
		if (next >= EXFAT_CLUSTER_RESERVED)
			break;
		if (next == kClusterBad) {
			free(list);
			return B_BAD_DATA;
		}
		cluster = next;
	}
	*clusters = list;
	*count = used;
	return B_OK;
}


static status_t
walk_root(work* job, uint32* bitmapCluster, uint64* bitmapLength,
	uint8* bitmapId, uint32* upcaseCluster, uint64* upcaseLength,
	uint32* upcaseChecksum)
{
	uint32* clusters = NULL;
	uint32 count = 0;
	status_t status = load_chain(job, job->disk->root_cluster, &clusters,
		&count);
	if (status != B_OK)
		return status;
	bool sawBitmap = false;
	bool sawUpcase = false;
	uint8 entry[32];
	for (uint32 index = 0; index < count && (!sawBitmap || !sawUpcase); index++) {
		uint32 bytes = cluster_size(job->disk);
		for (uint32 offset = 0; offset + 32 <= bytes
			&& (!sawBitmap || !sawUpcase); offset += 32) {
			status = stream_read(job, clusters[index], bytes, kFlagNoFat, offset,
				entry, 32);
			if (status != B_OK) {
				free(clusters);
				return status;
			}
			if (entry[0] == 0) {
				free(clusters);
				if (!sawBitmap || !sawUpcase)
					return B_BAD_DATA;
				return B_OK;
			}
			if (entry[0] == kTypeBitmap && !sawBitmap) {
				*bitmapId = (uint8)(entry[1] & EXFAT_BITMAP_FLAG_IDENTIFIER);
				*bitmapCluster = r32(entry + 20);
				*bitmapLength = r64(entry + 24);
				sawBitmap = true;
			} else if (entry[0] == kTypeUpcase && !sawUpcase) {
				*upcaseChecksum = r32(entry + 4);
				*upcaseCluster = r32(entry + 20);
				*upcaseLength = r64(entry + 24);
				sawUpcase = true;
			}
		}
	}
	free(clusters);
	if (!sawBitmap || !sawUpcase)
		return B_BAD_DATA;
	return B_OK;
}


static status_t
read_fat_stream(work* job, uint32 first, uint64 length, uint8* buffer)
{
	uint32* clusters = NULL;
	uint32 count = 0;
	status_t status = load_chain(job, first, &clusters, &count);
	if (status != B_OK)
		return status;
	uint32 size = cluster_size(job->disk);
	uint64 done = 0;
	for (uint32 index = 0; index < count && done < length; index++) {
		uint32 chunk = size;
		if ((uint64)chunk > length - done)
			chunk = (uint32)(length - done);
		status = stream_read(job, clusters[index], chunk, kFlagNoFat, 0,
			buffer + done, chunk);
		if (status != B_OK)
			break;
		done += chunk;
	}
	free(clusters);
	if (status == B_OK && done < length)
		return B_BAD_DATA;
	return status;
}


static uint32
table_checksum(const uint8* table, uint64 length)
{
	uint32 sum = 0;
	for (uint64 index = 0; index < length; index++)
		sum = ((sum & 1) ? 0x80000000 : 0) + (sum >> 1) + table[index];
	return sum;
}


static status_t
expand_upcase(const uint8* raw, uint64 length, uint16* table)
{
	uint32 out = 0;
	uint64 cursor = 0;
	while (cursor + 1 < length && out < 65536) {
		uint16 value = r16(raw + cursor);
		cursor += 2;
		/* 0xFFFF starts an identity run. The mapping of U+FFFF is also
		   0xFFFF, so the last index is a real mapping, not a run. */
		if (value == 0xffff && out < 0xffff) {
			if (cursor + 1 >= length)
				return B_BAD_DATA;
			uint16 count = r16(raw + cursor);
			cursor += 2;
			if (count == 0 || (uint32)count > 65536 - out)
				return B_BAD_DATA;
			for (uint16 index = 0; index < count; index++)
				table[out + index] = (uint16)(out + index);
			out += count;
		} else
			table[out++] = value;
	}
	if (out != 65536)
		return B_BAD_DATA;
	for (uint16 code = 0; code < 128; code++) {
		uint16 expect = (code >= 'a' && code <= 'z') ? (uint16)(code - 32) : code;
		if (table[code] != expect)
			return B_BAD_DATA;
	}
	return B_OK;
}


status_t
exfat_disk_open(exfat_store* store, const uint8* boot, exfat_disk* disk)
{
	memset(disk, 0, sizeof(*disk));
	disk->hint = 2;
	if (boot[0] != 0xeb || boot[1] != 0x76 || boot[2] != 0x90
		|| memcmp(boot + 3, "EXFAT   ", 8) != 0) {
		return B_BAD_DATA;
	}
	uint64 numBlocks = r64(boot + 72);
	disk->fat_block = r32(boot + 80);
	uint32 fatLength = r32(boot + 84);
	disk->data_block = r32(boot + 88);
	disk->cluster_count = r32(boot + 92);
	disk->root_cluster = r32(boot + 96);
	disk->volume_flags = r16(boot + 106);
	uint8 blockShift = boot[108];
	disk->blocks_per_cluster_shift = boot[109];
	uint8 fatCount = boot[110];
	if (blockShift < 9 || blockShift > 12
		|| disk->blocks_per_cluster_shift > (uint32)(25 - blockShift)
		|| disk->cluster_count < 1 || disk->cluster_count > 0xfffffff5u
		|| disk->root_cluster < 2
		|| (uint64)disk->root_cluster > (uint64)disk->cluster_count + 1
		|| disk->fat_block >= disk->data_block
		|| (uint64)disk->fat_block + fatLength > disk->data_block
		|| (uint64)disk->data_block
			+ ((uint64)disk->cluster_count << disk->blocks_per_cluster_shift)
			> numBlocks) {
		return B_BAD_DATA;
	}
	disk->block_size = 1u << blockShift;
	if ((uint64)cluster_size(disk) > 32u * 1024u * 1024u)
		reason(disk, "cluster size is above 32 MiB");
	disk->can_write = disk->read_only_reason[0] == '\0';
	if ((disk->volume_flags & EXFAT_VOLUME_FLAG_VOLUME_DIRTY) != 0)
		reason(disk, "volume was not unmounted cleanly");
	if ((disk->volume_flags & EXFAT_VOLUME_FLAG_MEDIA_FAILURE) != 0)
		reason(disk, "media failure flag is set");
	if ((disk->volume_flags & EXFAT_VOLUME_FLAG_CLEAR_TO_ZERO) != 0)
		reason(disk, "clear-to-zero flag is set");
	if (fatCount != 1)
		reason(disk, "TexFAT volumes stay read-only");
	if ((disk->volume_flags & EXFAT_VOLUME_FLAG_ACTIVE_FAT) != 0)
		reason(disk, "the second FAT is active");

	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	uint32 bitmapCluster = 0;
	uint64 bitmapLength = 0;
	uint8 bitmapId = 0;
	uint32 upcaseCluster = 0;
	uint64 upcaseLength = 0;
	uint32 upcaseChecksum = 0;
	status = walk_root(&job, &bitmapCluster, &bitmapLength, &bitmapId,
		&upcaseCluster, &upcaseLength, &upcaseChecksum);
	if (status == B_NO_MEMORY) {
		work_close(&job);
		return status;
	}
	if (status != B_OK) {
		reason(disk, "bitmap or up-case table is missing");
		work_close(&job);
		return B_OK;
	}
	if (bitmapId != (disk->volume_flags
			& EXFAT_VOLUME_FLAG_ACTIVE_FAT))
		reason(disk, "allocation bitmap does not match the active FAT");
	uint32 bitmapBytes = (disk->cluster_count + 7) / 8;
	if (bitmapLength < bitmapBytes)
		reason(disk, "allocation bitmap is too small");
	else if (bitmapBytes > kBitmapMax)
		reason(disk, "allocation bitmap is too large to cache");
	else {
		disk->bitmap = (uint8*)malloc(bitmapBytes);
		if (disk->bitmap == NULL) {
			work_close(&job);
			return B_NO_MEMORY;
		}
		memset(disk->bitmap, 0, bitmapBytes);
		status = read_fat_stream(&job, bitmapCluster, bitmapBytes, disk->bitmap);
		if (status != B_OK) {
			if (status != B_NO_MEMORY)
				reason(disk, "allocation bitmap could not be read");
		} else {
			disk->bitmap_bytes = bitmapBytes;
			status = load_chain(&job, bitmapCluster, &disk->bitmap_clusters,
				&disk->bitmap_cluster_count);
			if (status != B_OK && status != B_NO_MEMORY)
				reason(disk, "allocation bitmap chain could not be read");
			disk->free_clusters = 0;
			for (uint32 bit = 0; bit < disk->cluster_count; bit++) {
				if ((disk->bitmap[bit / 8] & (uint8)(1u << (bit % 8))) == 0)
					disk->free_clusters++;
			}
		}
		if (status == B_NO_MEMORY) {
			work_close(&job);
			return status;
		}
	}
	if (upcaseLength > 0 && upcaseLength <= 128 * 1024) {
		uint8* raw = (uint8*)malloc((size_t)upcaseLength);
		uint16* table = (uint16*)malloc(65536 * sizeof(uint16));
		if (raw == NULL || table == NULL) {
			free(raw);
			free(table);
			work_close(&job);
			return B_NO_MEMORY;
		}
		status = read_fat_stream(&job, upcaseCluster, upcaseLength, raw);
		if (status == B_NO_MEMORY) {
			free(raw);
			free(table);
			work_close(&job);
			return status;
		}
		if (status != B_OK || table_checksum(raw, upcaseLength) != upcaseChecksum
			|| expand_upcase(raw, upcaseLength, table) != B_OK) {
			reason(disk, "up-case table checksum does not match");
			free(table);
		} else
			disk->upcase = table;
		free(raw);
	} else
		reason(disk, "up-case table could not be read");
	if (disk->bitmap == NULL || disk->upcase == NULL)
		disk->can_write = false;
	work_close(&job);
	return B_OK;
}


void
exfat_disk_close(exfat_disk* disk)
{
	free(disk->upcase);
	free(disk->bitmap);
	free(disk->bitmap_clusters);
	disk->upcase = NULL;
	disk->bitmap = NULL;
	disk->bitmap_clusters = NULL;
}


static status_t
chain_bytes(work* job, uint32 first, uint64* bytes)
{
	uint32* clusters = NULL;
	uint32 count = 0;
	status_t status = load_chain(job, first, &clusters, &count);
	free(clusters);
	if (status != B_OK)
		return status;
	*bytes = (uint64)count * cluster_size(job->disk);
	return B_OK;
}


status_t
exfat_root(exfat_store* store, exfat_disk* disk, exfat_node* root)
{
	memset(root, 0, sizeof(*root));
	root->root = true;
	root->is_dir = true;
	root->first_cluster = disk->root_cluster;
	root->flags = 0;
	root->attributes = kAttrDirectory;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = chain_bytes(&job, disk->root_cluster, &root->data_length);
	root->valid_length = root->data_length;
	work_close(&job);
	return status;
}


static status_t
node_from_set(exfat_disk* disk, const uint8* bytes, uint32 index,
	uint32 entryCluster, exfat_node* node)
{
	if (bytes[0] != kTypeFile || bytes[32] != kTypeStream)
		return B_BAD_DATA;
	uint16 sum = entry_checksum(bytes, (uint32)bytes[1] + 1);
	if (sum != r16(bytes + 2))
		return B_BAD_DATA;
	memset(node, 0, sizeof(*node));
	memcpy(node->primary, bytes, 32);
	node->entry_index = index;
	node->entry_cluster = entryCluster;
	node->secondary_count = bytes[1];
	node->attributes = r16(bytes + 4);
	node->is_dir = (node->attributes & kAttrDirectory) != 0;
	node->flags = bytes[33];
	node->name_hash = r16(bytes + 36);
	node->valid_length = r64(bytes + 32 + 8);
	node->first_cluster = r32(bytes + 32 + 20);
	node->data_length = r64(bytes + 32 + 24);
	(void)disk;
	return B_OK;
}


static status_t
entry_cluster(work* job, const exfat_node* directory, uint32 index,
	uint32* cluster)
{
	uint32 within;
	return cluster_at(job, directory->first_cluster, directory->data_length,
		directory->flags, (uint64)index * 32, cluster, &within);
}


/*!	Other systems allow a name with half a surrogate pair. UTF-8 has no
	spelling for that, so R5 lists it with the replacement character, and
	lookup_units() finds it by that name.
*/
bool
exfat_repair_name(void* name, uint32 units)
{
	uint8* bytes = (uint8*)name;
	bool repaired = false;
	for (uint32 unit = 0; unit < units; unit++) {
		uint16 code = r16(bytes + unit * 2);
		if (code < 0xd800 || code > 0xdfff)
			continue;
		if (code < 0xdc00 && unit + 1 < units) {
			uint16 next = r16(bytes + (unit + 1) * 2);
			if (next >= 0xdc00 && next <= 0xdfff) {
				unit++;
				continue;
			}
		}
		w16(bytes + unit * 2, kReplacementCharacter);
		repaired = true;
	}
	return repaired;
}


static status_t
lookup_units(work* job, const exfat_node* directory, const uint16* name,
	uint8 units, exfat_node* found)
{
	uint16 folded[kNameMax];
	for (uint8 unit = 0; unit < units; unit++)
		folded[unit] = exfat_upcase(job->disk, name[unit]);
	uint16 hash = name_hash(folded, units);
	// The hash on the disk is that of the name before exfat_repair_name(), and
	// it is made with the up-case table: without that, only "a" to "z" match.
	bool anyHash = job->disk->upcase == NULL;
	for (uint8 unit = 0; unit < units; unit++) {
		if (name[unit] == kReplacementCharacter)
			anyHash = true;
	}
	uint32 capacity = (uint32)(directory->data_length / 32);
	uint32 index = 0;
	uint8 primary[32];
	dir_cursor cur;
	memset(&cur, 0, sizeof(cur));
	while (index < capacity) {
		status_t status = dir_read_entry_seq(job, directory, &cur, index,
			primary);
		if (status != B_OK)
			return status;
		if (primary[0] == 0)
			return B_ENTRY_NOT_FOUND;
		uint32 entries;
		bool cut;
		dir_cursor ahead = cur;
		status = set_extent(job, directory, &ahead, index, primary, &entries,
			&cut);
		if (status != B_OK)
			return status;
		if (ahead.cached_block != cur.cached_block) {
			// job->block has another one now, but the cluster is still known.
			cur.cached_block = ~(uint64)0;
		}
		if (primary[0] == kTypeFile && entries >= 3
			&& entries == set_entries_of(primary)) {
			uint32 entryCluster = cur.cluster;
			uint8 stream[32];
			status = dir_read_entry_seq(job, directory, &cur, index + 1, stream);
			if (status != B_OK)
				return status;
			if (stream[0] == kTypeStream && stream[3] == units
				&& (anyHash || r16(stream + 4) == hash)) {
				uint8 stackSet[19 * 32];
				uint8* set = entries <= 19 ? stackSet
					: (uint8*)malloc(entries * 32);
				if (set == NULL)
					return B_NO_MEMORY;
				memcpy(set, primary, 32);
				memcpy(set + 32, stream, 32);
				for (uint32 e = 2; e < entries && status == B_OK; e++) {
					status = dir_read_entry_seq(job, directory, &cur, index + e,
						set + e * 32);
				}
				if (status == B_OK) {
					uint16 stored[kNameMax];
					uint32 got = 0;
					for (uint32 entry = 2; entry < entries && got < units; entry++) {
						if (set[entry * 32] != kTypeName)
							break;
						uint32 copy = units - got;
						if (copy > 15)
							copy = 15;
						memcpy(stored + got, set + entry * 32 + 2, copy * 2);
						got += copy;
					}
					if (anyHash)
						exfat_repair_name(stored, got);
					for (uint32 unit = 0; unit < got; unit++)
						stored[unit] = r16((uint8*)&stored[unit]);
					if (got == units
						&& name_equal(job->disk, stored, name, units)) {
						status = node_from_set(job->disk, set, index,
							entryCluster, found);
						if (set != stackSet)
							free(set);
						return status;
					}
				}
				if (set != stackSet)
					free(set);
			}
		}
		if (index + entries <= index)
			return B_BAD_DATA;
		index += entries;
	}
	return B_ENTRY_NOT_FOUND;
}


status_t
exfat_lookup(exfat_store* store, exfat_disk* disk, const exfat_node* directory,
	const char* name, exfat_node* found)
{
	if (!directory->is_dir && !directory->root)
		return B_NOT_A_DIRECTORY;
	uint16 unitsName[kNameMax];
	uint8 units = 0;
	status_t status = utf8_to_utf16(name, unitsName, &units);
	if (status == B_BAD_VALUE) {
		// No entry can have this name.
		return B_ENTRY_NOT_FOUND;
	}
	if (status != B_OK)
		return status;
	work job;
	status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = lookup_units(&job, directory, unitsName, units, found);
	if (status == B_OK)
		found->up = (exfat_node*)directory;
	work_close(&job);
	return status;
}


status_t
exfat_read_entry(exfat_store* store, exfat_disk* disk,
	const exfat_node* directory, uint32 index, exfat_node* found)
{
	if (!directory->is_dir && !directory->root)
		return B_NOT_A_DIRECTORY;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	uint8 primary[32];
	status = read_set(&job, directory, index, primary, 1);
	uint32 entries = 0;
	if (status == B_OK) {
		if (primary[0] != kTypeFile || primary[1] < 2)
			status = B_BAD_DATA;
		else
			entries = (uint32)primary[1] + 1;
	}
	uint8* bytes = NULL;
	if (status == B_OK) {
		bytes = (uint8*)malloc(entries * 32);
		if (bytes == NULL)
			status = B_NO_MEMORY;
	}
	if (status == B_OK)
		status = read_set(&job, directory, index, bytes, entries);
	uint32 cluster = 0;
	if (status == B_OK)
		status = entry_cluster(&job, directory, index, &cluster);
	if (status == B_OK)
		status = node_from_set(disk, bytes, index, cluster, found);
	free(bytes);
	work_close(&job);
	return status;
}


status_t
exfat_deactivate(exfat_store* store, exfat_disk* disk,
	const exfat_node* directory, uint32 index, uint32 entries)
{
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status == B_OK)
		status = deactivate_set(&job, directory, index, entries);
	work_close(&job);
	return status;
}


static status_t
fill_set(exfat_disk* disk, const exfat_node* node, const uint16* name,
	uint8 units, const exfat_time* now, uint8* bytes, uint32* entriesOut)
{
	uint32 nameEntries = (units + 14) / 15;
	uint32 entries = 2 + nameEntries;
	memset(bytes, 0, entries * 32);
	bytes[0] = kTypeFile;
	bytes[1] = (uint8)(entries - 1);
	w16(bytes + 4, node->attributes);
	if (now != NULL) {
		pack_time(now, bytes + 8, bytes + 20, bytes + 22);
		pack_time(now, bytes + 12, bytes + 21, bytes + 23);
		pack_time(now, bytes + 16, NULL, bytes + 24);
	}
	bytes[32] = kTypeStream;
	bytes[33] = node->flags;
	bytes[35] = units;
	uint16 folded[kNameMax];
	for (uint8 index = 0; index < units; index++)
		folded[index] = exfat_upcase(disk, name[index]);
	w16(bytes + 36, name_hash(folded, units));
	w64(bytes + 40, node->valid_length);
	w32(bytes + 52, node->first_cluster);
	w64(bytes + 56, node->data_length);
	uint32 placed = 0;
	for (uint32 entry = 0; entry < nameEntries; entry++) {
		uint8* nameEntry = bytes + (2 + entry) * 32;
		nameEntry[0] = kTypeName;
		for (uint32 unit = 0; unit < 15 && placed < units; unit++, placed++)
			w16(nameEntry + 2 + unit * 2, name[placed]);
	}
	w16(bytes + 2, entry_checksum(bytes, entries));
	*entriesOut = entries;
	return B_OK;
}


static status_t
remember_cluster(work* job, const exfat_node* directory, uint32 index,
	uint32* cluster)
{
	return entry_cluster(job, directory, index, cluster);
}


static status_t
publish_new(work* job, exfat_node* parent, exfat_node* directory,
	const uint8* bytes, uint32 entries, exfat_node* created)
{
	uint32 index = ~(uint32)0;
	bool relocated = false;
	status_t status = place_set(job, parent, directory, &index, 0, bytes,
		entries, &relocated);
	if (status != B_OK)
		return status;
	uint32 cluster = 0;
	status = remember_cluster(job, directory, index, &cluster);
	if (status == B_OK)
		status = node_from_set(job->disk, bytes, index, cluster, created);
	if (status != B_OK) {
		// The entry is on the disk, and nobody will know of it.
		stop_writing(job);
	}
	return status;
}


// A batch of cluster numbers, kept off the kernel stack.
struct cluster_batch {
	uint32*			clusters;

	cluster_batch()
		:
		clusters((uint32*)malloc(256 * sizeof(uint32)))
	{
	}

	~cluster_batch()
	{
		free(clusters);
	}
};


static status_t
free_tail(work* job, uint32 tailCluster, uint32 freeStart, uint32 newCount,
	uint32 toFree, uint8 flags);


/*!	Gives back clusters that a file or folder got, and will not keep: \a count
	ones of a FAT chain from \a first on, and \a looseCount in \a loose that are
	not all in the chain yet. \a last is the cluster that points to them, or 0.

	The chain ends at \a last before any of them is free: another file can get
	them. After an error the rest stays taken. That space is lost until the disk
	is repaired, but nothing on it is wrong, so the volume can still be written.
*/
static void
give_back(work* job, uint32 last, uint32 first, uint32 count,
	const uint32* loose, uint32 looseCount)
{
	if (last != 0 && fat_set(job, last, kClusterEnd) != B_OK)
		return;
	if (count > 0 && free_tail(job, 0, first, 0, count, kFlagAlloc) != B_OK)
		return;
	for (uint32 index = 0; index < looseCount; index++) {
		if (fat_set(job, loose[index], 0) != B_OK
			|| bitmap_give(job, loose[index], 1) != B_OK) {
			return;
		}
	}
}


//!	Takes back what link_new_clusters() did.
static void
unlink_new_clusters(work* job, const exfat_node* node, uint32 oldCount,
	uint32 newCount)
{
	if ((node->flags & kFlagNoFat) != 0) {
		bitmap_give(job, node->first_cluster + oldCount, newCount - oldCount);
		return;
	}
	uint32 last = 0;
	uint32 cluster = node->first_cluster;
	for (uint32 index = 0; index < oldCount; index++) {
		last = cluster;
		if (fat_get(job, last, &cluster) != B_OK
			|| !cluster_ok(job->disk, cluster)) {
			return;
		}
	}
	give_back(job, last, cluster, newCount - oldCount, NULL, 0);
}


static status_t
link_new_clusters(work* job, exfat_node* node, uint32 extra)
{
	uint32 oldCount = clusters_for(job->disk, node->data_length);
	if (extra == 0)
		return B_OK;
	if (extra > job->disk->free_clusters)
		return B_DEVICE_FULL;
	cluster_batch batchMemory;
	uint32* chunk = batchMemory.clusters;
	if (chunk == NULL)
		return B_NO_MEMORY;
	if (oldCount == 0) {
		uint32 first = 0;
		status_t status = alloc_run(job, extra, job->disk->hint, &first);
		if (status == B_OK) {
			node->flags = (uint8)(kFlagAlloc | kFlagNoFat);
			node->first_cluster = first;
			node->last_cluster = first + extra - 1;
			node->last_index = extra - 1;
			return B_OK;
		}
		if (status != B_ENTRY_NOT_FOUND)
			return status;
		uint32 allocated = 0;
		uint32 firstCluster = 0;
		uint32 prevCluster = 0;
		while (allocated < extra) {
			uint32 batch = extra - allocated;
			if (batch > 256)
				batch = 256;
			uint32 got = 0;
			for (; got < batch; got++) {
				status = alloc_one(job, &chunk[got]);
				if (status != B_OK)
					break;
			}
			if (status == B_OK) {
				if (allocated == 0)
					firstCluster = chunk[0];
				else
					status = fat_set(job, prevCluster, chunk[0]);
				for (uint32 index = 0; status == B_OK && index + 1 < batch; index++)
					status = fat_set(job, chunk[index], chunk[index + 1]);
				if (status == B_OK && allocated + batch == extra)
					status = fat_set(job, chunk[batch - 1], kClusterEnd);
			}
			if (status != B_OK) {
				give_back(job, 0, firstCluster, allocated, chunk, got);
				return status;
			}
			prevCluster = chunk[batch - 1];
			allocated += batch;
		}
		node->flags = kFlagAlloc;
		node->first_cluster = firstCluster;
		node->last_cluster = prevCluster;
		node->last_index = extra - 1;
		return B_OK;
	}
	uint32 last = node->first_cluster;
	if ((node->flags & kFlagNoFat) != 0)
		last = node->first_cluster + oldCount - 1;
	else if (node->last_cluster >= 2 && node->last_index == oldCount - 1)
		last = node->last_cluster;
	else {
		uint32 cluster = node->first_cluster;
		uint32 startIdx = 0;
		if (node->last_cluster >= 2 && node->last_index < oldCount - 1) {
			cluster = node->last_cluster;
			startIdx = node->last_index;
		}
		for (uint32 index = startIdx; index < oldCount - 1; index++) {
			uint32 next;
			status_t status = next_cluster(job, node->first_cluster,
				node->data_length, node->flags, cluster, index, &next);
			if (status != B_OK)
				return status;
			cluster = next;
		}
		last = cluster;
	}
	uint32 prefer = last + 1;
	if ((node->flags & kFlagNoFat) != 0 && bitmap_run_free(job->disk, prefer, extra)) {
		uint32 bad;
		status_t status = take_run(job, prefer, extra, &bad);
		if (status != B_OK)
			return status;
		if (bad == 0) {
			node->last_cluster = prefer + extra - 1;
			node->last_index = oldCount + extra - 1;
			return B_OK;
		}
	}
	status_t status = B_OK;
	bool wasContiguous = (node->flags & kFlagNoFat) != 0;
	if (wasContiguous) {
		for (uint32 index = 0; index < oldCount - 1; index++) {
			status = fat_set(job, node->first_cluster + index,
				node->first_cluster + index + 1);
			if (status != B_OK)
				return status;
		}
		node->flags = kFlagAlloc;
	}
	uint32 allocated = 0;
	uint32 firstNew = 0;
	uint32 linked = 0;
		// the old last cluster, once it points to a new one
	uint32 prevCluster = last;
	while (allocated < extra) {
		uint32 batch = extra - allocated;
		if (batch > 256)
			batch = 256;
		uint32 got = 0;
		for (; got < batch; got++) {
			status = alloc_one(job, &chunk[got]);
			if (status != B_OK)
				break;
		}
		if (status == B_OK) {
			if (allocated == 0)
				firstNew = chunk[0];
			status = fat_set(job, prevCluster, chunk[0]);
			if (status == B_OK)
				linked = last;
			for (uint32 index = 0; status == B_OK && index + 1 < batch; index++)
				status = fat_set(job, chunk[index], chunk[index + 1]);
			if (status == B_OK && allocated + batch == extra)
				status = fat_set(job, chunk[batch - 1], kClusterEnd);
		}
		if (status != B_OK) {
			give_back(job, linked, firstNew, allocated, chunk, got);
			return status;
		}
		prevCluster = chunk[batch - 1];
		allocated += batch;
	}
	node->last_cluster = prevCluster;
	node->last_index = oldCount + extra - 1;
	return B_OK;
}


static status_t
write_node_entry(work* job, exfat_node* parent, exfat_node* node,
	const exfat_time* now, uint32 timeWhich, bool replaceName,
	const uint16* name, uint8 units);

static status_t
grow_directory(work* job, exfat_node* parent, exfat_node* directory)
{
	if (!directory->is_dir && !directory->root)
		return B_NOT_A_DIRECTORY;
	uint64 added = cluster_size(job->disk);
	if (directory->data_length + added > kDirMax)
		return B_DEVICE_FULL;
	uint64 oldLength = directory->data_length;
	uint32 oldFirst = directory->first_cluster;
	uint8 oldFlags = directory->flags;
	uint32 oldLastCluster = directory->last_cluster;
	uint32 oldLastIndex = directory->last_index;
	uint32 oldCount = clusters_for(job->disk, oldLength);
	status_t status = mark_dirty(job);
	if (status != B_OK)
		return status;
	if (!allocation_ok(job->disk, oldFirst, oldLength, oldFlags)) {
		stop_writing(job);
		return B_BAD_DATA;
	}

	/* Find the current tail cluster before allocating, so we can zero the new
	   cluster BEFORE linking it into the FAT chain (crash consistency). */
	uint32 tail = oldFirst;
	if (oldCount > 0) {
		if ((oldFlags & kFlagNoFat) != 0)
			tail = oldFirst + oldCount - 1;
		else if (directory->last_cluster >= 2
			&& directory->last_index == oldCount - 1)
			tail = directory->last_cluster;
		else {
			uint32 cluster = oldFirst;
			for (uint32 index = 0; index < oldCount - 1; index++) {
				uint32 next;
				status = next_cluster(job, oldFirst, oldLength, oldFlags,
					cluster, index, &next);
				if (status != B_OK)
					return status;
				cluster = next;
			}
			tail = cluster;
		}
	}

	uint32 newest = 0;
	bool stayedContiguous = false;
	if (oldCount > 0 && (oldFlags & kFlagNoFat) != 0
		&& bitmap_run_free(job->disk, tail + 1, 1)) {
		uint32 bad;
		status = take_run(job, tail + 1, 1, &bad);
		if (status != B_OK)
			return status;
		stayedContiguous = bad == 0;
	}
	if (stayedContiguous)
		newest = tail + 1;
	else {
		status = alloc_one(job, &newest);
		if (status != B_OK)
			return status;
	}

	/* Zero and flush the new cluster BEFORE linking it in the FAT or directory
	   entry, so a crash never exposes garbage entries in the directory. */
	status = zero_cluster(job, newest);
	if (status != B_OK) {
		bitmap_give(job, newest, 1);
		return status;
	}

	bool fatLinked = false;
	if (oldCount == 0) {
		directory->first_cluster = newest;
		directory->flags = (uint8)(kFlagAlloc | kFlagNoFat);
	} else if (!stayedContiguous) {
		if ((oldFlags & kFlagNoFat) != 0) {
			for (uint32 index = 0; index < oldCount - 1; index++) {
				status = fat_set(job, oldFirst + index, oldFirst + index + 1);
				if (status != B_OK)
					break;
			}
		}
		if (status == B_OK)
			status = fat_set(job, newest, kClusterEnd);
		if (status == B_OK) {
			status = fat_set(job, tail, newest);
			if (status == B_OK)
				fatLinked = true;
		}
		if (status == B_OK)
			directory->flags = kFlagAlloc;
	}
	if (status == B_OK) {
		directory->data_length = oldLength + added;
		directory->valid_length = directory->data_length;
		directory->last_cluster = newest;
		directory->last_index = oldCount;
		if (!directory->root) {
			if (parent == NULL)
				parent = directory->up;
			status = write_node_entry(job, parent, directory, NULL, 0, false,
				NULL, 0);
		}
	}
	if (status != B_OK) {
		// (without can_write, the entry on the disk can have the new cluster)
		if (job->disk->can_write) {
			if (oldCount == 0 || stayedContiguous)
				bitmap_give(job, newest, 1);
			else
				give_back(job, fatLinked ? tail : 0, newest, 1, NULL, 0);
		}
		directory->data_length = oldLength;
		directory->valid_length = oldLength;
		directory->first_cluster = oldFirst;
		directory->flags = oldFlags;
		directory->last_cluster = oldLastCluster;
		directory->last_index = oldLastIndex;
	}
	return status;
}


static status_t
write_node_entry(work* job, exfat_node* parent, exfat_node* node,
	const exfat_time* now, uint32 timeWhich, bool replaceName,
	const uint16* name, uint8 units)
{
	if (node->root)
		return B_OK;
	if (parent == NULL)
		parent = node->up;
	if (parent == NULL)
		return B_BAD_VALUE;
	uint32 entries = (uint32)node->secondary_count + 1;
	if (entries < 2)
		return B_BAD_DATA;
	uint8* bytes = (uint8*)malloc(entries * 32 + 32 * 17);
	if (bytes == NULL)
		return B_NO_MEMORY;
	status_t status = read_set(job, parent, node->entry_index, bytes, entries);
	if (status != B_OK) {
		free(bytes);
		return status;
	}
	if ((bytes[0] & EXFAT_ENTRY_TYPE_IN_USE) == 0
		|| (bytes[0] & (uint8)~EXFAT_ENTRY_TYPE_IN_USE)
			!= (kTypeFile & (uint8)~EXFAT_ENTRY_TYPE_IN_USE)) {
		free(bytes);
		return B_BAD_VALUE;
	}
	if (entry_checksum(bytes, entries) != r16(bytes + 2)) {
		stop_writing(job);
		free(bytes);
		return B_BAD_DATA;
	}
	if (node->check_cluster && r32(bytes + 52) != node->previous_cluster) {
		free(bytes);
		return B_BAD_VALUE;
	}
	if (!replaceName && node->name_hash != 0
		&& r16(bytes + 36) != node->name_hash) {
		free(bytes);
		return B_BAD_VALUE;
	}
	uint32 oldEntries = entries;
	if (replaceName) {
		uint8 saved[32];
		memcpy(saved, bytes, 32);
		status = fill_set(job->disk, node, name, units, NULL, bytes, &entries);
		if (status != B_OK) {
			free(bytes);
			return status;
		}
		memcpy(bytes + 8, saved + 8, 17);
		node->name_hash = r16(bytes + 36);
	} else {
		bytes[33] = node->flags;
		w64(bytes + 40, node->valid_length);
		w32(bytes + 52, node->first_cluster);
		w64(bytes + 56, node->data_length);
	}
	w16(bytes + 4, node->attributes);
	if ((timeWhich & EXFAT_TIME_CREATE) != 0 && now != NULL)
		pack_time(now, bytes + 8, bytes + 20, bytes + 22);
	if ((timeWhich & EXFAT_TIME_MODIFY) != 0 && now != NULL)
		pack_time(now, bytes + 12, bytes + 21, bytes + 23);
	if ((timeWhich & EXFAT_TIME_ACCESS) != 0 && now != NULL)
		pack_time(now, bytes + 16, NULL, bytes + 24);
	w16(bytes + 2, entry_checksum(bytes, entries));
	uint32 index = node->entry_index;
	bool relocated = false;
	status = place_set(job, parent->up, parent, &index, oldEntries, bytes,
		entries, &relocated);
	if (status == B_OK) {
		if (relocated) {
			uint32 cluster = 0;
			status = remember_cluster(job, parent, index, &cluster);
			if (status != B_OK) {
				// The entry has moved, and the caller will not know where to.
				stop_writing(job);
			}
			node->entry_index = index;
			node->entry_cluster = cluster;
		}
		memcpy(node->primary, bytes, 32);
		node->secondary_count = (uint8)(entries - 1);
	}
	free(bytes);
	return status;
}


status_t
exfat_set_size(exfat_store* store, exfat_disk* disk, exfat_node* parent,
	exfat_node* node, uint64 dataLength, uint64 validLength,
	const exfat_time* now, bool stamp)
{
	if (!exfat_length_ok(disk, node))
		return B_BAD_DATA;
	if (node->is_dir && dataLength > kDirMax)
		return B_DEVICE_FULL;
	if (dataLength > (uint64)disk->cluster_count * cluster_size(disk))
		return B_DEVICE_FULL;
	if (validLength > dataLength)
		validLength = dataLength;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	uint32 oldCount = clusters_for(disk, node->data_length);
	uint32 newCount = clusters_for(disk, dataLength);
	if (newCount < oldCount) {
		status = shrink_allocation(&job, parent, node, dataLength, validLength,
			now, stamp);
		work_close(&job);
		return status;
	}
	uint32 oldFirst = node->first_cluster;
	uint8 oldFlags = node->flags;
	uint64 oldData = node->data_length;
	uint64 oldValid = node->valid_length;
	uint32 oldLastCluster = node->last_cluster;
	uint32 oldLastIndex = node->last_index;
	if (newCount > oldCount) {
		status = link_new_clusters(&job, node, newCount - oldCount);
		if (status != B_OK) {
			node->first_cluster = oldFirst;
			node->flags = oldFlags;
			work_close(&job);
			return status;
		}
	}
	node->data_length = dataLength;
	node->valid_length = validLength;
	if (!node->is_dir && dataLength != oldData)
		node->attributes = (uint16)(node->attributes | kAttrArchive);
	uint32 timeWhich = stamp ? (EXFAT_TIME_MODIFY | EXFAT_TIME_ACCESS) : 0;
	if (!node->root && !node->detached)
		status = write_node_entry(&job, parent, node, now, timeWhich, false,
			NULL, 0);
	if (status != B_OK) {
		// (without can_write, the entry on the disk can have the new size)
		if (newCount > oldCount && disk->can_write)
			unlink_new_clusters(&job, node, oldCount, newCount);
		node->data_length = oldData;
		node->valid_length = oldValid;
		node->first_cluster = oldFirst;
		node->flags = oldFlags;
		node->last_cluster = oldLastCluster;
		node->last_index = oldLastIndex;
	}
	work_close(&job);
	return status;
}


status_t
exfat_free_allocation(exfat_store* store, exfat_disk* disk, uint32 first,
	uint64 dataLength, uint8 flags)
{
	uint32 count = clusters_for(disk, dataLength);
	if (count == 0 || first < 2)
		return B_OK;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	if (!allocation_ok(disk, first, dataLength, flags)) {
		// Which clusters it really has is not known: none is free.
		stop_writing(&job);
		work_close(&job);
		return B_BAD_DATA;
	}
	if ((flags & kFlagNoFat) != 0) {
		status = bitmap_give(&job, first, count);
		work_close(&job);
		return status;
	}
	/* Free FAT-chained clusters without allocating an unbounded array in the
	   kernel heap: read next, clear FAT entry, clear bitmap bit in place. */
	uint32 cluster = first;
	uint32 minCluster = 0xffffffffu;
	uint32 maxCluster = 0;
	for (uint32 index = 0; index < count; index++) {
		uint32 next = 0;
		if (index + 1 < count) {
			status = fat_get(&job, cluster, &next);
			if (status == B_OK && !cluster_ok(disk, next)) {
				stop_writing(&job);
				status = B_BAD_DATA;
			}
			if (status != B_OK)
				break;
		}
		status = fat_set(&job, cluster, 0);
		if (status != B_OK)
			break;
		if (bitmap_test(disk, cluster)) {
			bitmap_assign(disk, cluster, false);
			disk->free_clusters++;
		}
		if (cluster < minCluster)
			minCluster = cluster;
		if (cluster > maxCluster)
			maxCluster = cluster;
		if (index + 1 < count) {
			/* Flush bitmap in bounded spans so fragmented frees don't flush
			   the entire bitmap on every single cluster. */
			if (maxCluster - minCluster >= 4096) {
				status = bitmap_flush(&job, minCluster,
					maxCluster - minCluster + 1);
				if (status != B_OK)
					break;
				minCluster = 0xffffffffu;
				maxCluster = 0;
			}
			cluster = next;
		}
	}
	if (status == B_OK && minCluster <= maxCluster)
		status = bitmap_flush(&job, minCluster, maxCluster - minCluster + 1);
	work_close(&job);
	return status;
}


static status_t
free_tail(work* job, uint32 tailCluster, uint32 freeStart, uint32 newCount,
	uint32 toFree, uint8 flags)
{
	status_t status = B_OK;
	if ((flags & kFlagNoFat) == 0 && newCount > 0) {
		status = fat_set(job, tailCluster, kClusterEnd);
		if (status != B_OK)
			return status;
	}
	if (toFree == 0)
		return B_OK;
	if ((flags & kFlagNoFat) != 0)
		return bitmap_give(job, freeStart, toFree);

	uint32 cluster = freeStart;
	for (uint32 index = 0; index < toFree; index++) {
		if (!cluster_ok(job->disk, cluster))
			return B_BAD_DATA;
		uint32 next = 0;
		if (index + 1 < toFree) {
			status = fat_get(job, cluster, &next);
			if (status != B_OK || !cluster_ok(job->disk, next))
				return status != B_OK ? status : B_BAD_DATA;
		}
		status = fat_set(job, cluster, 0);
		if (status != B_OK)
			return status;
		status = bitmap_give(job, cluster, 1);
		if (status != B_OK)
			return status;
		cluster = next;
	}
	return B_OK;
}


/* Shrink without freeing the clusters that the shorter file still names.
   The directory entry is updated first, then the tail is unlinked. */
static status_t
shrink_allocation(work* job, exfat_node* parent, exfat_node* node,
	uint64 dataLength, uint64 validLength, const exfat_time* now, bool stamp)
{
	uint32 oldCount = clusters_for(job->disk, node->data_length);
	uint32 newCount = clusters_for(job->disk, dataLength);
	uint32 tailCluster = 0;
	uint32 freeStart = node->first_cluster;

	// (exfat_set_size() has looked at the first cluster and the length)
	if (newCount > 0) {
		if ((node->flags & kFlagNoFat) != 0) {
			tailCluster = node->first_cluster + newCount - 1;
			freeStart = node->first_cluster + newCount;
		} else {
			uint32 cluster = node->first_cluster;
			for (uint32 index = 0; index < newCount; index++) {
				tailCluster = cluster;
				uint32 next = 0;
				status_t st = fat_get(job, cluster, &next);
				if (st != B_OK)
					return st;
				if (index + 1 < oldCount && !cluster_ok(job->disk, next)) {
					stop_writing(job);
					return B_BAD_DATA;
				}
				cluster = next;
			}
			freeStart = cluster;
		}
	}

	uint32 oldFirst = node->first_cluster;
	uint8 oldFlags = node->flags;
	uint64 oldData = node->data_length;
	uint64 oldValid = node->valid_length;
	node->data_length = dataLength;
	node->valid_length = validLength;
	if (newCount == 0) {
		node->first_cluster = 0;
		node->flags = kFlagAlloc;
	}
	status_t status = B_OK;
	if (!node->root && !node->detached) {
		status = write_node_entry(job, parent, node, now,
			stamp ? (EXFAT_TIME_MODIFY | EXFAT_TIME_ACCESS) : 0, false, NULL, 0);
	}
	if (status != B_OK) {
		node->first_cluster = oldFirst;
		node->flags = oldFlags;
		node->data_length = oldData;
		node->valid_length = oldValid;
		return status;
	}
	if (newCount == 0) {
		node->last_cluster = 0;
		node->last_index = 0;
	} else {
		node->last_cluster = tailCluster;
		node->last_index = newCount - 1;
	}
	status = free_tail(job, tailCluster, freeStart, newCount,
		oldCount - newCount, oldFlags);
	if (status == B_NO_MEMORY) {
		// The file has its new size. The clusters that are not free yet stay
		// taken, as in give_back().
		return B_OK;
	}
	if (status != B_OK) {
		// The caller keeps the old size, and some of the clusters can be free:
		// no other file may get them.
		stop_writing(job);
	}
	return status;
}


status_t
exfat_create(exfat_store* store, exfat_disk* disk, exfat_node* parent,
	exfat_node* directory, const char* name, bool asDirectory,
	uint16 attributes, const exfat_time* now, exfat_node* created)
{
	if (!directory->is_dir && !directory->root)
		return B_NOT_A_DIRECTORY;
	uint16 unitsName[kNameMax];
	uint8 units = 0;
	status_t status = new_name(name, unitsName, &units);
	if (status != B_OK)
		return status;
	exfat_node existing;
	status = exfat_lookup(store, disk, directory, name, &existing);
	if (status == B_OK)
		return B_FILE_EXISTS;
	if (status != B_ENTRY_NOT_FOUND)
		return status;
	work job;
	status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	exfat_node node;
	memset(&node, 0, sizeof(node));
	node.is_dir = asDirectory;
	node.attributes = attributes;
	if (asDirectory)
		node.attributes = (uint16)(node.attributes | kAttrDirectory | kAttrArchive);
	else
		node.attributes = (uint16)(node.attributes | kAttrArchive);
	node.flags = kFlagAlloc;
	if (asDirectory) {
		status = link_new_clusters(&job, &node, 1);
		if (status != B_OK) {
			work_close(&job);
			return status;
		}
		status = zero_cluster(&job, node.first_cluster);
		if (status != B_OK) {
			exfat_free_allocation(store, disk, node.first_cluster,
				cluster_size(disk), node.flags);
			work_close(&job);
			return status;
		}
		node.data_length = cluster_size(disk);
		node.valid_length = node.data_length;
	}
	uint8* bytes = (uint8*)malloc((2 + (units + 14) / 15) * 32);
	if (bytes == NULL) {
		if (asDirectory) {
			exfat_free_allocation(store, disk, node.first_cluster,
				node.data_length, node.flags);
		}
		work_close(&job);
		return B_NO_MEMORY;
	}
	uint32 entries = 0;
	status = fill_set(disk, &node, unitsName, units, now, bytes, &entries);
	if (status == B_OK)
		status = publish_new(&job, parent, directory, bytes, entries, created);
	if (status == B_OK)
		created->up = directory;
	free(bytes);
	if (status != B_OK && asDirectory) {
		exfat_free_allocation(store, disk, node.first_cluster, node.data_length,
			node.flags);
	}
	work_close(&job);
	return status;
}


static status_t
directory_occupied(work* job, const exfat_node* directory)
{
	uint32 capacity = (uint32)(directory->data_length / 32);
	uint8 primary[32];
	dir_cursor cursor;
	memset(&cursor, 0, sizeof(cursor));
	for (uint32 index = 0; index < capacity; index++) {
		status_t status = dir_read_entry_seq(job, directory, &cursor, index,
			primary);
		if (status != B_OK)
			return status;
		if (primary[0] == 0)
			return B_OK;
		uint32 entries;
		bool cut;
		status = set_extent(job, directory, &cursor, index, primary, &entries,
			&cut);
		if (status != B_OK)
			return status;
		if (!cut && primary[0] == kTypeFile)
			return B_DIRECTORY_NOT_EMPTY;
		index += entries - 1;
	}
	return B_OK;
}


status_t
exfat_remove_entry(exfat_store* store, exfat_disk* disk, exfat_node* parent,
	exfat_node* directory, const char* name, exfat_node* removed)
{
	status_t status = exfat_lookup(store, disk, directory, name, removed);
	if (status != B_OK)
		return status;
	if (removed->is_dir) {
		work scan;
		status = work_open(store, disk, &scan);
		if (status != B_OK)
			return status;
		status = directory_occupied(&scan, removed);
		work_close(&scan);
		if (status != B_OK)
			return status;
	}
	work job;
	status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status == B_OK) {
		status = deactivate_set(&job, directory, removed->entry_index,
			(uint32)removed->secondary_count + 1);
	}
	(void)parent;
	work_close(&job);
	return status;
}


status_t
exfat_rename(exfat_store* store, exfat_disk* disk, exfat_node* fromParent,
	exfat_node* fromDir, const char* fromName, exfat_node* toParent,
	exfat_node* toDir, const char* toName, const exfat_time* now,
	exfat_node* moved)
{
	exfat_node source;
	status_t status = exfat_lookup(store, disk, fromDir, fromName, &source);
	if (status != B_OK)
		return status;
	uint16 unitsName[kNameMax];
	uint8 units = 0;
	status = new_name(toName, unitsName, &units);
	if (status != B_OK)
		return status;
	exfat_node dest;
	status = exfat_lookup(store, disk, toDir, toName, &dest);
	bool replacing = status == B_OK;
	if (status != B_OK && status != B_ENTRY_NOT_FOUND)
		return status;
	if (replacing && dest.entry_index == source.entry_index
		&& dest.entry_cluster == source.entry_cluster
		&& fromDir->first_cluster == toDir->first_cluster) {
		work job;
		status = work_open(store, disk, &job);
		if (status != B_OK)
			return status;
		status = mark_dirty(&job);
		if (status == B_OK) {
			fromDir->up = fromParent;
			source.up = fromDir;
			source.check_cluster = true;
			source.previous_cluster = source.first_cluster;
			job.new_name = true;
			status = write_node_entry(&job, fromDir, &source, now, 0, true,
				unitsName, units);
		}
		work_close(&job);
		if (status == B_OK)
			*moved = source;
		return status;
	}
	if (replacing) {
		if (dest.is_dir && !source.is_dir)
			return B_IS_A_DIRECTORY;
		if (!dest.is_dir && source.is_dir)
			return B_NOT_A_DIRECTORY;
		if (dest.is_dir) {
			work scan;
			status = work_open(store, disk, &scan);
			if (status != B_OK)
				return status;
			status = directory_occupied(&scan, &dest);
			work_close(&scan);
			if (status != B_OK)
				return status;
		}
		// dest is deactivated after the new set is published, so that its slot
		// is not used for that. The caller frees its clusters, when the vnode
		// is gone.
	}
	work job;
	status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	uint32 entries = 0;
	uint8* bytes = (uint8*)malloc((2 + (units + 14) / 15) * 32);
	if (bytes == NULL) {
		work_close(&job);
		return B_NO_MEMORY;
	}
	status = fill_set(disk, &source, unitsName, units, NULL, bytes, &entries);
	if (status == B_OK) {
		/* Keep the original timestamps from a freshly read set. fill_set
		   with a null time leaves zeros; reload by writing through
		   write_node_entry when the directory does not change and the
		   entry count matches. Cross-directory always publishes a copy. */
		uint8* old = (uint8*)malloc(((uint32)source.secondary_count + 1) * 32);
		if (old == NULL)
			status = B_NO_MEMORY;
		else {
			status = read_set(&job, fromDir, source.entry_index, old,
				(uint32)source.secondary_count + 1);
			if (status == B_OK) {
				memcpy(bytes + 8, old + 8, 17);
				w16(bytes + 2, entry_checksum(bytes, entries));
			}
			free(old);
		}
	}
	exfat_node published;
	if (status == B_OK)
		status = publish_new(&job, toParent, toDir, bytes, entries, &published);
	if (status == B_OK) {
		const entry_set added = { toDir, published.entry_index, entries };
		entry_set removed[2];
		removed[0].directory = fromDir;
		removed[0].index = source.entry_index;
		removed[0].entries = (uint32)source.secondary_count + 1;
		if (replacing) {
			removed[1].directory = toDir;
			removed[1].index = dest.entry_index;
			removed[1].entries = (uint32)dest.secondary_count + 1;
		}
		status = flush_before_removal(&job, added, removed, replacing ? 2 : 1);
	}
	if (status == B_OK) {
		// The source goes last: whatever error comes up here, the file is found
		// under one of its two names.
		bool replaced = false;
		if (replacing) {
			const entry_set first = { toDir, dest.entry_index,
				(uint32)dest.secondary_count + 1 };
			const entry_set second = { fromDir, source.entry_index,
				(uint32)source.secondary_count + 1 };
			bool together = true;
			status = same_block(&job, first, second, &together);
			if (status == B_OK) {
				status = deactivate_set(&job, first.directory, first.index,
					first.entries);
				replaced = status == B_OK;
			}
			// With the source gone and the file that was replaced still there,
			// its name could give the old contents.
			if (status == B_OK && !together)
				status = flush_blocks(&job, 0, 0);
		}
		if (status == B_OK) {
			status = deactivate_set(&job, fromDir, source.entry_index,
				(uint32)source.secondary_count + 1);
		}
		if (status != B_OK) {
			// Two entries have the same clusters or the same name now. Without
			// memory the old ones are still whole, and the new one can go.
			if (status != B_NO_MEMORY || replaced || !disk->can_write
				|| deactivate_set(&job, toDir, published.entry_index, entries)
					!= B_OK) {
				stop_writing(&job);
			}
		}
		published.first_cluster = source.first_cluster;
		published.data_length = source.data_length;
		published.valid_length = source.valid_length;
		published.flags = source.flags;
		published.attributes = source.attributes;
		published.is_dir = source.is_dir;
		published.up = toDir;
		*moved = published;
	}
	free(bytes);
	(void)fromParent;
	(void)now;
	work_close(&job);
	return status;
}


status_t
exfat_set_times(exfat_store* store, exfat_disk* disk, const exfat_node* parent,
	exfat_node* node, uint32 which, const exfat_time* time)
{
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = mark_dirty(&job);
	if (status == B_OK) {
		status = write_node_entry(&job, (exfat_node*)parent, node, time, which,
			false, NULL, 0);
	}
	work_close(&job);
	return status;
}


status_t
exfat_set_attributes(exfat_store* store, exfat_disk* disk,
	const exfat_node* parent, exfat_node* node, uint16 attributes)
{
	node->attributes = attributes;
	return exfat_set_times(store, disk, parent, node, 0, NULL);
}


status_t
exfat_map(exfat_store* store, exfat_disk* disk, uint32 first, uint64 dataLength,
	uint8 flags, uint64 pos, uint64* physical, uint64* length)
{
	if (pos >= dataLength || first < 2)
		return B_ENTRY_NOT_FOUND;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	uint32 cluster;
	uint32 within;
	status = cluster_at(&job, first, dataLength, flags, pos, &cluster, &within);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	*physical = cluster_block(disk, cluster) * disk->block_size + within;
	uint64 run = (uint64)cluster_size(disk) - within;
	uint32 index = (uint32)(pos / cluster_size(disk));
	uint32 current = cluster;
	while (run < dataLength - pos) {
		uint32 next;
		status = next_cluster(&job, first, dataLength, flags, current, index,
			&next);
		if (status != B_OK || next != current + 1)
			break;
		current = next;
		index++;
		run += cluster_size(disk);
	}
	if (run > dataLength - pos)
		run = dataLength - pos;
	*length = run;
	work_close(&job);
	return B_OK;
}


status_t
exfat_read_bytes(exfat_store* store, exfat_disk* disk, const exfat_node* node,
	uint64 pos, void* buffer, uint64 length, uint64* transferred)
{
	*transferred = 0;
	if (pos >= node->data_length || length == 0)
		return B_OK;
	if (pos + length > node->data_length)
		length = node->data_length - pos;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	uint8* out = (uint8*)buffer;
	uint64 done = 0;
	while (done < length) {
		uint32 piece = (uint32)((length - done) > 64 * 1024
			? 64 * 1024 : (length - done));
		status = stream_read(&job, node->first_cluster, node->data_length,
			node->flags, pos + done, out + done, piece);
		if (status != B_OK)
			break;
		done += piece;
	}
	work_close(&job);
	if (status != B_OK)
		return status;
	if (pos + done > node->valid_length) {
		uint64 zeroFrom = pos >= node->valid_length ? 0
			: node->valid_length - pos;
		if (zeroFrom < done)
			memset(out + zeroFrom, 0, (size_t)(done - zeroFrom));
	}
	*transferred = done;
	return B_OK;
}


status_t
exfat_write_bytes(exfat_store* store, exfat_disk* disk, exfat_node* parent,
	exfat_node* node, uint64 pos, const void* buffer, uint64 length,
	const exfat_time* now, uint64* transferred)
{
	*transferred = 0;
	if (node->is_dir)
		return B_IS_A_DIRECTORY;
	if (length == 0)
		return B_OK;
	if (pos + length < pos)
		return B_BAD_VALUE;
	if (pos + length > (uint64)disk->cluster_count * cluster_size(disk))
		return B_DEVICE_FULL;
	uint64 end = pos + length;
	uint64 oldValid = node->valid_length;
	if (end > node->data_length) {
		status_t status = exfat_set_size(store, disk, parent, node, end,
			oldValid, now, false);
		if (status != B_OK)
			return status;
	}
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	if (pos > oldValid) {
		uint64 gap = pos - oldValid;
		while (gap > 0) {
			uint32 piece = gap > 64 * 1024 ? 64 * 1024 : (uint32)gap;
			status = stream_write(&job, node->first_cluster, node->data_length,
				node->flags, oldValid + (pos - oldValid - gap), NULL, piece,
				false);
			if (status != B_OK)
				break;
			gap -= piece;
		}
	}
	if (status == B_OK) {
		const uint8* incoming = (const uint8*)buffer;
		uint64 left = length;
		uint64 at = pos;
		while (left > 0) {
			uint32 piece = left > 1024 * 1024 ? 1024 * 1024 : (uint32)left;
			status = stream_write(&job, node->first_cluster, node->data_length,
				node->flags, at, incoming, piece, false);
			if (status != B_OK)
				break;
			incoming += piece;
			at += piece;
			left -= piece;
		}
	}
	if (status == B_OK)
		status = flush_blocks(&job, 0, 0);
	work_close(&job);
	if (status != B_OK)
		return status;
	uint64 newValid = oldValid;
	if (pos <= oldValid) {
		if (end > oldValid)
			newValid = end;
	} else
		newValid = end;
	status = exfat_set_size(store, disk, parent, node, node->data_length,
		newValid, now, true);
	if (status == B_OK)
		*transferred = length;
	return status;
}


status_t
exfat_sync(exfat_store* store, exfat_disk* disk)
{
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	status = flush_blocks(&job, 0, 0);
	if (status == B_OK && store->drive_flush != NULL)
		status = store->drive_flush(store->cookie);
	if (status != B_OK || !disk->dirty || !disk->can_write) {
		work_close(&job);
		return status;
	}
	status = read_block(&job, 0);
	if (status != B_OK) {
		work_close(&job);
		return status;
	}
	uint16 flags = (uint16)(disk->volume_flags
		& ~EXFAT_VOLUME_FLAG_VOLUME_DIRTY);
	w16(job.block + 106, flags);
	uint8 percent = 0xff;
	if (disk->cluster_count != 0) {
		uint64 used = disk->cluster_count - disk->free_clusters;
		percent = (uint8)((used * 100) / disk->cluster_count);
	}
	job.block[112] = percent;
	status = write_block(&job, 0);
	if (status == B_OK)
		status = flush_blocks(&job, 0, 1);
	if (status == B_OK) {
		disk->volume_flags = flags;
		disk->dirty = false;
	}
	work_close(&job);
	return status;
}


// With n clusters and x(n-1) the last one, the first n clusters of a chain
// repeat a cluster only if x(n-1) lies on a loop of some length L <= n - 1
// and x(n-1-L) is x(n-1). A chain without a loop ends at its end mark, so a
// good chain costs one walk plus one step. Memory use is constant.
status_t
exfat_chain_loops(exfat_store* store, exfat_disk* disk, uint32 first,
	uint64 dataLength, uint8 flags, bool* loops)
{
	*loops = false;
	if ((flags & kFlagNoFat) != 0)
		return B_OK;
	uint64 count = dataLength == 0 ? 0
		: (dataLength - 1) / cluster_size(disk) + 1;
	if (count > disk->cluster_count)
		count = disk->cluster_count;
	if (count < 2 || !cluster_ok(disk, first))
		return B_OK;
	work job;
	status_t status = work_open(store, disk, &job);
	if (status != B_OK)
		return status;
	// A chain that ends early has no loop; the reader reports it there.
	uint32 last = first;
	uint64 index = 0;
	for (; index + 1 < count; index++) {
		uint32 next;
		status = fat_get(&job, last, &next);
		if (status != B_OK || !cluster_ok(disk, next))
			break;
		last = next;
	}
	uint64 loop = 0;
	if (status == B_OK && index + 1 == count) {
		uint32 cursor = last;
		for (uint64 step = 1; step < count; step++) {
			status = fat_get(&job, cursor, &cursor);
			if (status != B_OK || !cluster_ok(disk, cursor))
				break;
			if (cursor == last) {
				loop = step;
				break;
			}
		}
	}
	if (loop != 0) {
		uint32 early = first;
		status = B_OK;
		for (uint64 step = 0; status == B_OK && step + 1 + loop < count; step++)
			status = fat_get(&job, early, &early);
		if (status == B_OK && early == last)
			*loops = true;
	}
	work_close(&job);
	return status == B_IO_ERROR || status == B_NO_MEMORY ? status : B_OK;
}
