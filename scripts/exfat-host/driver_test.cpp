/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs the driver's DirectoryIterator.cpp and exfat_transfer.cpp on a disk in
 * memory. The vector I/O stand-in moves the caller's position the way
 * common_file_io_vec_pages() in vfs.cpp does, which is not always.
 */

#include <assert.h>

#include <map>
#include <string>
#include <vector>

#include "Inode.h"


static uint8 sDisk[256 * 512];
static std::map<off_t, std::vector<uint8> > sDirty;
static int sFailures = 0;
static int sDiscards = 0;


static void
check(bool ok, const char* what)
{
	if (!ok) {
		fprintf(stderr, "fail: %s\n", what);
		sFailures++;
	}
}


//	#pragma mark - kernel stand-ins


status_t
block_cache_get_etc(void*, off_t block, const void** _data)
{
	*_data = sDirty.count(block) != 0 ? sDirty[block].data()
		: sDisk + block * 512;
	return B_OK;
}


void
block_cache_put(void*, off_t)
{
}


void
block_cache_discard(void*, off_t block, size_t count)
{
	sDiscards++;
	for (size_t i = 0; i < count; i++)
		sDirty.erase(block + i);
}


// The block writer: every block that is still dirty goes to the disk.
static void
write_back()
{
	for (auto& entry : sDirty)
		memcpy(sDisk + entry.first * 512, entry.second.data(), 512);
	sDirty.clear();
}


static void
copy_vecs(off_t at, size_t length, const iovec* vecs, size_t count,
	uint32& index, size_t& offset, bool write)
{
	while (length > 0 && index < count) {
		size_t piece = vecs[index].iov_len - offset;
		if (piece == 0) {
			index++;
			offset = 0;
			continue;
		}
		if (piece > length)
			piece = length;
		uint8* memory = (uint8*)vecs[index].iov_base + offset;
		if (write)
			memcpy(sDisk + at, memory, piece);
		else
			memcpy(memory, sDisk + at, piece);
		at += piece;
		offset += piece;
		length -= piece;
	}
}


static status_t
vec_io(const file_io_vec* fileVecs, const iovec* vecs, size_t count,
	uint32* _index, size_t* _offset, size_t* _bytes, bool write)
{
	uint32 index = *_index;
	size_t offset = *_offset;
	size_t length = *_bytes;
	// A read that starts at the beginning of a vec which fits in the file vec
	// goes to the device as whole vecs, and returns without moving the
	// caller's position if that was all of it.
	bool direct = !write && offset == 0
		&& fileVecs[0].length >= (off_t)vecs[index].iov_len;
	if (direct) {
		size_t size = 0;
		for (uint32 i = index; i < count; i++) {
			if (size + vecs[i].iov_len > (size_t)fileVecs[0].length)
				break;
			size += vecs[i].iov_len;
		}
		if (size == length || size == (size_t)fileVecs[0].length) {
			copy_vecs(fileVecs[0].offset, size, vecs, count, index, offset,
				false);
			*_bytes = size;
			return B_OK;
		}
	}
	copy_vecs(fileVecs[0].offset, length, vecs, count, index, offset, write);
	*_index = index;
	*_offset = offset;
	return B_OK;
}


status_t
read_file_io_vec_pages(int, const file_io_vec* fileVecs, size_t,
	const iovec* vecs, size_t count, uint32* index, size_t* offset,
	size_t* bytes)
{
	return vec_io(fileVecs, vecs, count, index, offset, bytes, false);
}


status_t
write_file_io_vec_pages(int, const file_io_vec* fileVecs, size_t,
	const iovec* vecs, size_t count, uint32* index, size_t* offset,
	size_t* bytes)
{
	return vec_io(fileVecs, vecs, count, index, offset, bytes, true);
}


ssize_t
utf16le_to_utf8(const uint16* source, size_t units, char* target,
	size_t targetLength)
{
	// Only the BMP, which is all this test uses.
	size_t length = 0;
	for (size_t i = 0; i < units; i++) {
		uint32 c = source[i];
		size_t bytes = c < 0x80 ? 1 : c < 0x800 ? 2 : 3;
		if (length + bytes >= targetLength
			|| length + bytes >= B_FILE_NAME_LENGTH) {
			target[length] = '\0';
			return B_NAME_TOO_LONG;
		}
		if (bytes == 1)
			target[length++] = (char)c;
		else if (bytes == 2) {
			target[length++] = (char)(0xc0 | (c >> 6));
			target[length++] = (char)(0x80 | (c & 0x3f));
		} else {
			target[length++] = (char)(0xe0 | (c >> 12));
			target[length++] = (char)(0x80 | ((c >> 6) & 0x3f));
			target[length++] = (char)(0x80 | (c & 0x3f));
		}
	}
	target[length] = '\0';
	return (ssize_t)length;
}


//	#pragma mark - directories


static const uint32 kFirstCluster = 2;
static uint32 sEntries = 0;


static void
add_name(const std::vector<uint16>& name)
{
	exfat_entry* entry = (exfat_entry*)(sDisk) + sEntries;
	uint32 chunks = (name.size() + 14) / 15;
	entry->type = EXFAT_ENTRY_TYPE_FILE;
	entry->file.chunkCount = 1 + chunks;
	entry++;
	entry->type = EXFAT_ENTRY_TYPE_FILEINFO;
	entry->file_info.name_length = name.size();
	for (uint32 i = 0; i < name.size(); i++) {
		if (i % 15 == 0)
			(++entry)->type = EXFAT_ENTRY_TYPE_FILENAME;
		entry->file_name.name[i % 15] = name[i];
	}
	sEntries += 2 + chunks;
}


static std::vector<uint16>
units(const std::string& text)
{
	return std::vector<uint16>(text.begin(), text.end());
}


// What exfat_read_dir() does: an entry that did not fit comes again.
static std::vector<std::string>
list(DirectoryIterator& iterator, size_t firstTry)
{
	std::vector<std::string> names;
	while (names.size() < 1000) {
		char name[512];
		ino_t id;
		size_t length = firstTry;
		status_t status = iterator.GetNext(name, &length, &id);
		if (status == B_BUFFER_OVERFLOW) {
			length = sizeof(name);
			status = iterator.GetNext(name, &length, &id);
		}
		if (status == B_ENTRY_NOT_FOUND)
			break;
		if (status != B_OK) {
			fprintf(stderr, "GetNext: %d\n", status);
			sFailures++;
			continue;
		}
		names.push_back(std::string(name, length));
	}
	return names;
}


static void
test_directory()
{
	memset(sDisk, 0, sizeof(sDisk));
	sEntries = 0;
	std::vector<std::string> expected = { "..", "." };
	for (int i = 0; i < 40; i++) {
		// 1 to 4 name entries, so sets start and end on every side of a
		// cluster border.
		std::string name = "n" + std::to_string(i)
			+ std::string((i * 7) % 50, 'x');
		add_name(units(name));
		expected.push_back(name);
		if (i == 5) {
			// 300 bytes in UTF-8: longer than any file name here.
			add_name(std::vector<uint16>(100, 0x4e00));
		}
	}

	Volume volume;
	memset(&volume.superBlock, 0, sizeof(volume.superBlock));
	volume.superBlock.cluster_count = 250;
	Inode directory;
	directory.volume = &volume;
	directory.first = kFirstCluster;
	uint32 clusters = sEntries / 16 + 1;
	directory.size = clusters * 512;
	for (uint32 i = 0; i + 1 < clusters; i++)
		directory.chain[kFirstCluster + i] = kFirstCluster + i + 1;

	DirectoryIterator iterator(&directory);
	check(list(iterator, 512) == expected, "list a directory");
	iterator.Rewind();
	check(list(iterator, 512) == expected, "list again after rewinddir");
	for (size_t small = 3; small < 60; small += 4) {
		iterator.Rewind();
		check(list(iterator, small) == expected,
			"names that do not fit the buffer come again");
	}
}


// A file that is made after the end of the folder was read is listed, wherever
// that end is: also at the start of a block and of a new cluster.
static void
test_made_while_listing()
{
	memset(sDisk, 0, sizeof(sDisk));
	sEntries = 0;
	Volume volume;
	memset(&volume.superBlock, 0, sizeof(volume.superBlock));
	volume.superBlock.cluster_count = 250;
	Inode directory;
	directory.volume = &volume;
	directory.first = kFirstCluster;
	directory.size = 512;

	DirectoryIterator iterator(&directory);
	check(list(iterator, 512).size() == 2, "an empty folder");
	for (int i = 0; i < 60; i++) {
		const std::string name = "m" + std::to_string(i)
			+ std::string((i * 7) % 50, 'x');
		add_name(units(name));
		while (directory.size < (off_t)sEntries * 32) {
			const cluster_t last = kFirstCluster + directory.size / 512 - 1;
			directory.chain[last] = last + 1;
			directory.size += 512;
		}
		const std::vector<std::string> expected = { name };
		check(list(iterator, 512) == expected, "a file made while listing");
		check(list(iterator, 512).empty(), "and then the end again");
	}
}


// A block that cannot be read once: the file is listed when it can be again.
static void
test_read_error()
{
	std::vector<std::string> expected = { "..", "." };
	memset(sDisk, 0, sizeof(sDisk));
	sEntries = 0;
	for (int i = 0; i < 12; i++) {
		const std::string name = "e" + std::to_string(i) + std::string(20, 'x');
		add_name(units(name));
		expected.push_back(name);
	}
	Volume volume;
	memset(&volume.superBlock, 0, sizeof(volume.superBlock));
	volume.superBlock.cluster_count = 250;
	for (int bad = 1; bad < 4; bad++) {
		Inode directory;
		directory.volume = &volume;
		directory.first = kFirstCluster;
		directory.size = 4 * 512;
		for (int i = 0; i < 3; i++)
			directory.chain[kFirstCluster + i] = kFirstCluster + i + 1;
		DirectoryIterator iterator(&directory);
		// The chain is broken there: the same error as a bad block.
		const cluster_t next = directory.chain[kFirstCluster + bad - 1];
		directory.chain[kFirstCluster + bad - 1] = 1000;
		std::vector<std::string> names;
		bool failed = false;
		while (names.size() < 100) {
			char name[256];
			size_t length = sizeof(name);
			ino_t id;
			const status_t status = iterator.GetNext(name, &length, &id);
			if (status == B_ENTRY_NOT_FOUND)
				break;
			if (status == B_OK) {
				names.push_back(name);
				continue;
			}
			check(!failed, "one error");
			failed = true;
			directory.chain[kFirstCluster + bad - 1] = next;
		}
		check(failed && names == expected, "all files after a read error");
	}
}


// A folder without a cluster, as other systems make it, gets its first file.
static void
test_no_cluster()
{
	memset(sDisk, 0, sizeof(sDisk));
	sEntries = 0;
	add_name(units("first"));
	Volume volume;
	memset(&volume.superBlock, 0, sizeof(volume.superBlock));
	volume.superBlock.cluster_count = 250;
	Inode directory;
	directory.volume = &volume;
	directory.first = 0;
	directory.size = 0;
	DirectoryIterator iterator(&directory);
	char name[256];
	ino_t id;
	size_t length;
	for (int i = 0; i < 2; i++) {
		length = sizeof(name);
		check(iterator.GetNext(name, &length, &id) == B_OK, "dots");
	}
	length = sizeof(name);
	check(iterator.GetNext(name, &length, &id) == B_ENTRY_NOT_FOUND,
		"nothing in it yet");
	directory.first = kFirstCluster;
	directory.size = 512;
	length = sizeof(name);
	check(iterator.GetNext(name, &length, &id) == B_OK
		&& strcmp(name, "first") == 0, "the first file");
}


// What a power cut can leave: a set without its first or its last entries.
static void
test_cut_sets()
{
	const std::string longName(40, 'c');
	for (int first = 0; first < 5; first++) {
		for (int last = first + 1; last <= 5; last++) {
			for (int gone = 0; gone < 2; gone++) {
				memset(sDisk, 0, sizeof(sDisk));
				sEntries = 0;
				add_name(units("before"));
				exfat_entry* set = (exfat_entry*)(sDisk) + sEntries;
				add_name(units(longName));
				for (int i = first; i < last; i++) {
					// not in use, or of an older file
					set[i].type = gone != 0 ? EXFAT_ENTRY_TYPE_FILENAME
						: set[i].type & ~EXFAT_ENTRY_TYPE_IN_USE;
				}
				add_name(units("after"));

				Volume volume;
				memset(&volume.superBlock, 0, sizeof(volume.superBlock));
				volume.superBlock.cluster_count = 250;
				Inode directory;
				directory.volume = &volume;
				directory.first = kFirstCluster;
				directory.size = 1024;
				directory.chain[kFirstCluster] = kFirstCluster + 1;
				DirectoryIterator iterator(&directory);
				std::vector<std::string> expected = { "..", ".", "before",
					"after" };
				if (gone != 0 && first >= 2) {
					// names that are still names
					expected.insert(expected.begin() + 3, longName);
				}
				check(list(iterator, 512) == expected,
					"the files around a set that is cut");
			}
		}
	}
}


//	#pragma mark - file data


static void
test_transfer()
{
	Volume volume;
	Inode file;
	file.volume = &volume;
	// Three fragments of four sectors, out of order.
	const uint64 kStart[] = { 40, 20, 80 };
	for (uint64 i = 0; i < 12; i++)
		file.sectors[i] = kStart[i / 4] + i % 4;

	std::vector<uint8> data(12 * 512);
	for (size_t i = 0; i < data.size(); i++)
		data[i] = (uint8)(i / 7 + i / 512 * 31);

	const size_t kVec[] = { 4096, 1024, 512, 300 };
	for (size_t vecSize : kVec) {
		std::vector<uint8> back(data.size(), 0);
		std::vector<iovec> vecs;
		for (size_t at = 0; at < back.size(); at += vecSize) {
			size_t length = back.size() - at;
			vecs.push_back({ back.data() + at,
				length < vecSize ? length : vecSize });
		}

		memset(sDisk, 0, sizeof(sDisk));
		for (uint64 i = 0; i < 12; i++)
			memcpy(sDisk + file.sectors[i] * 512, &data[i * 512], 512);
		size_t bytes = back.size();
		status_t status = exfat_device_transfer(&volume, &file, 0,
			vecs.data(), vecs.size(), &bytes, false);
		check(status == B_OK && bytes == data.size() && back == data,
			"read a fragmented file");

		// Each sector still has the old contents of a removed directory
		// waiting in the block cache.
		memset(sDisk, 0, sizeof(sDisk));
		for (uint64 i = 0; i < 12; i++) {
			sDirty[file.sectors[i]] = std::vector<uint8>(512, 0x85);
			volume.Cached().Add(file.sectors[i]);
		}
		back = data;
		bytes = back.size();
		status = exfat_device_transfer(&volume, &file, 0, vecs.data(),
			vecs.size(), &bytes, true);
		write_back();
		bool same = status == B_OK && bytes == data.size();
		for (uint64 i = 0; i < 12; i++) {
			same = same && memcmp(sDisk + file.sectors[i] * 512,
				&data[i * 512], 512) == 0;
		}
		check(same, "cached directory blocks do not overwrite file data");

		// Nothing of a new volume was ever in the block cache.
		Volume fresh;
		sDiscards = 0;
		bytes = back.size();
		status = exfat_device_transfer(&fresh, &file, 0, vecs.data(),
			vecs.size(), &bytes, true);
		check(status == B_OK && bytes == data.size() && sDiscards == 0,
			"no discard where no directory was");
	}

	// A write that starts and ends inside a sector.
	memset(sDisk, 0, sizeof(sDisk));
	sDirty[file.sectors[0]] = std::vector<uint8>(512, 0x85);
	sDirty[file.sectors[1]] = std::vector<uint8>(512, 0x85);
	volume.Cached().Add(file.sectors[0]);
	volume.Cached().Add(file.sectors[1]);
	iovec vec = { data.data(), 600 };
	size_t bytes = 600;
	status_t status = exfat_device_transfer(&volume, &file, 100, &vec, 1,
		&bytes, true);
	write_back();
	check(status == B_OK
			&& memcmp(sDisk + file.sectors[0] * 512 + 100, &data[0], 412) == 0
			&& memcmp(sDisk + file.sectors[1] * 512, &data[412], 188) == 0,
		"an unaligned write is not overwritten from the block cache");
}


int
main()
{
	test_directory();
	test_made_while_listing();
	test_cut_sets();
	test_read_error();
	test_no_cluster();
	test_transfer();
	if (sFailures != 0) {
		fprintf(stderr, "exfat driver test: %d failures\n", sFailures);
		return 1;
	}
	printf("exfat driver test: clean\n");
	return 0;
}
