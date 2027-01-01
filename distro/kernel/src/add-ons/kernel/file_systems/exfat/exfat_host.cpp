/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host exercise for the exFAT writer. It speaks to a disk image through the
 * same exfat_update.cpp the kernel add-on uses. mkfs.exfat and fsck.exfat
 * are external tools; their source is not compiled in.
 */

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>

#include <map>
#include <string>
#include <vector>

#define EXFAT_HOST_TEST 1
#include "exfat.h"
#include "exfat_update.h"

struct image {
	int		fd;
	uint32	block_size;
	int		writes_left;
	bool	flush_fails;
	std::string	order;
		// W for each block written, F for each flush
	bool	keep_back;
		// Writes stay here until a flush, as in the block cache.
	std::map<uint64, std::vector<uint8> >	waiting;
	uint64	last_block;
};


static status_t
image_read(void* cookie, uint64 block, void* buffer, uint32 blocks)
{
	image* disk = (image*)cookie;
	uint64 offset = block * disk->block_size;
	size_t length = (size_t)blocks * disk->block_size;
	uint8* out = (uint8*)buffer;
	std::map<uint64, std::vector<uint8> >::iterator found
		= disk->waiting.find(block);
	if (blocks == 1 && found != disk->waiting.end()) {
		memcpy(buffer, &found->second[0], length);
		return B_OK;
	}
	while (length > 0) {
		ssize_t got = pread(disk->fd, out, length, (off_t)offset);
		if (got < 0)
			return B_IO_ERROR;
		if (got == 0)
			return B_IO_ERROR;
		out += got;
		offset += (uint64)got;
		length -= (size_t)got;
	}
	return B_OK;
}


static status_t
image_write(void* cookie, uint64 block, const void* buffer, uint32 blocks)
{
	image* disk = (image*)cookie;
	if (disk->writes_left == 0)
		return B_IO_ERROR;
	if (disk->writes_left > 0)
		disk->writes_left--;
	disk->order += 'W';
	uint64 offset = block * disk->block_size;
	size_t length = (size_t)blocks * disk->block_size;
	const uint8* in = (const uint8*)buffer;
	if (disk->keep_back && blocks == 1) {
		disk->waiting[block].assign(in, in + length);
		disk->last_block = block;
		return B_OK;
	}
	while (length > 0) {
		ssize_t put = pwrite(disk->fd, in, length, (off_t)offset);
		if (put < 0)
			return B_IO_ERROR;
		if (put == 0)
			return B_IO_ERROR;
		in += put;
		offset += (uint64)put;
		length -= (size_t)put;
	}
	return B_OK;
}


static status_t
image_flush(void* cookie, uint64 block, uint32 blocks)
{
	image* disk = (image*)cookie;
	if (disk->flush_fails)
		return B_IO_ERROR;
	disk->order += 'F';
	std::map<uint64, std::vector<uint8> >::iterator next
		= disk->waiting.begin();
	while (next != disk->waiting.end()) {
		if (blocks != 0 && (next->first < block
				|| next->first >= block + blocks)) {
			next++;
			continue;
		}
		if (pwrite(disk->fd, &next->second[0], next->second.size(),
				(off_t)(next->first * disk->block_size))
				!= (ssize_t)next->second.size())
			return B_IO_ERROR;
		disk->waiting.erase(next++);
	}
	if (fsync(disk->fd) != 0)
		return B_IO_ERROR;
	return B_OK;
}


static exfat_time
now_time(void)
{
	exfat_time time;
	memset(&time, 0, sizeof(time));
	time.unix_seconds = 1764086880; /* 2026-11-25 16:08:00 UTC */
	time.offset_minutes = 60;
	time.offset_valid = true;
	return time;
}


static int
fail(const char* what, status_t status)
{
	fprintf(stderr, "fail: %s (%d)\n", what, status);
	return 1;
}


static int
run(const char* path, bool large)
{
	int fd = open(path, O_RDWR);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	uint8 boot[512];
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot)) {
		perror("boot");
		close(fd);
		return 1;
	}
	uint8 shift = boot[108];
	if (shift < 9 || shift > 12) {
		fprintf(stderr, "unexpected sector shift %u\n", shift);
		close(fd);
		return 1;
	}
	image media;
	media.fd = fd;
	media.block_size = 1u << shift;
	media.writes_left = -1;
	media.flush_fails = false;
	media.keep_back = false;
	exfat_store store;
	store.cookie = &media;
	store.read = image_read;
	store.write = image_write;
	store.flush = image_flush;
	store.drive_flush = NULL;
	exfat_disk disk;
	status_t status = exfat_disk_open(&store, boot, &disk);
	if (status != B_OK) {
		close(fd);
		return fail("open", status);
	}
	if (!disk.can_write) {
		fprintf(stderr, "not writable: %s\n", disk.read_only_reason);
		exfat_disk_close(&disk);
		close(fd);
		return 1;
	}
	exfat_node root;
	status = exfat_root(&store, &disk, &root);
	if (status != B_OK) {
		exfat_disk_close(&disk);
		close(fd);
		return fail("root", status);
	}
	exfat_time time = now_time();
	exfat_node file;
	status = exfat_create(&store, &disk, NULL, &root, "hello.txt", false, 0,
		&time, &file);
	if (status != B_OK)
		return fail("create", status);
	const char* text = "hello exfat";
	uint64 moved = 0;
	status = exfat_write_bytes(&store, &disk, &root, &file, 0, text,
		strlen(text), &time, &moved);
	if (status != B_OK || moved != strlen(text))
		return fail("write", status);
	char back[32];
	memset(back, 0, sizeof(back));
	status = exfat_read_bytes(&store, &disk, &file, 0, back, strlen(text),
		&moved);
	if (status != B_OK || memcmp(back, text, strlen(text)) != 0)
		return fail("read back", status);

	exfat_node renamed;
	status = exfat_rename(&store, &disk, NULL, &root, "hello.txt", NULL, &root,
		"Hello.TXT", &time, &renamed);
	if (status != B_OK)
		return fail("rename same dir", status);
	exfat_node found;
	status = exfat_lookup(&store, &disk, &root, "hello.txt", &found);
	if (status != B_OK)
		return fail("case lookup", status);

	exfat_node folder;
	status = exfat_create(&store, &disk, NULL, &root, "Album", true, 0, &time,
		&folder);
	if (status != B_OK)
		return fail("mkdir", status);
	folder.up = &root;
	exfat_node nested;
	status = exfat_create(&store, &disk, &root, &folder, "photo.bin", false, 0,
		&time, &nested);
	if (status != B_OK)
		return fail("create nested", status);
	uint8 block[4096];
	memset(block, 0x5a, sizeof(block));
	status = exfat_write_bytes(&store, &disk, &folder, &nested, 0, block,
		sizeof(block), &time, &moved);
	if (status != B_OK)
		return fail("write nested", status);
	exfat_node note;
	status = exfat_create(&store, &disk, &root, &folder, "note.txt", false, 0,
		&time, &note);
	if (status != B_OK)
		return fail("note", status);
	note.up = &folder;
	status = exfat_rename(&store, &disk, &root, &folder, "note.txt", &root,
		&folder, "NOTE.TXT", &time, &renamed);
	if (status != B_OK)
		return fail("case in subdir", status);
	status = exfat_lookup(&store, &disk, &folder, "NOTE.TXT", &found);
	if (status != B_OK)
		return fail("case lookup", status);
	status = exfat_lookup(&store, &disk, &root, "Album", &found);
	if (status != B_OK || !found.is_dir)
		return fail("parent intact", status);
	exfat_node drop;
	status = exfat_create(&store, &disk, &root, &folder, "drop.txt", false, 0,
		&time, &drop);
	if (status != B_OK)
		return fail("drop", status);
	exfat_node keep;
	status = exfat_create(&store, &disk, &root, &folder, "keep.txt", false, 0,
		&time, &keep);
	if (status != B_OK)
		return fail("keep", status);
	const char* mark = "K";
	status = exfat_write_bytes(&store, &disk, &folder, &keep, 0, mark, 1,
		&time, &moved);
	if (status != B_OK)
		return fail("mark", status);
	status = exfat_rename(&store, &disk, &root, &folder, "keep.txt", &root,
		&folder, "drop.txt", &time, &renamed);
	if (status != B_OK)
		return fail("rename over", status);
	status = exfat_free_allocation(&store, &disk, drop.first_cluster,
		drop.data_length, drop.flags);
	if (status != B_OK)
		return fail("free drop", status);
	status = exfat_lookup(&store, &disk, &folder, "drop.txt", &found);
	if (status != B_OK)
		return fail("drop remains", status);
	status = exfat_read_bytes(&store, &disk, &found, 0, block, 1, &moved);
	if (status != B_OK || moved != 1 || block[0] != 'K')
		return fail("renamed bytes", status);
	uint64 physical = 0;
	uint64 run = 0;
	status = exfat_map(&store, &disk, found.first_cluster, found.data_length,
		found.flags, 0, &physical, &run);
	if (status != B_OK || physical < (uint64)disk.data_block * disk.block_size
		|| run == 0)
		return fail("map bytes", status);
	status = exfat_remove_entry(&store, &disk, &root, &folder, "NOTE.TXT",
		&found);
	if (status != B_OK)
		return fail("unlink note", status);
	status = exfat_free_allocation(&store, &disk, found.first_cluster,
		found.data_length, found.flags);
	if (status != B_OK)
		return fail("free note", status);
	status = exfat_remove_entry(&store, &disk, &root, &folder, "drop.txt",
		&found);
	if (status != B_OK)
		return fail("unlink drop", status);
	status = exfat_free_allocation(&store, &disk, found.first_cluster,
		found.data_length, found.flags);
	if (status != B_OK)
		return fail("free renamed", status);
	/* The new name has to be on the disk before the old one goes (#6082). When
	that fails, the file keeps its old name. */
	media.flush_fails = true;
	status = exfat_rename(&store, &disk, &root, &folder, "photo.bin", NULL,
		&root, "moved.bin", &time, &renamed);
	media.flush_fails = false;
	if (status == B_OK || !disk.can_write)
		return fail("rename without a flush", status);
	if (exfat_lookup(&store, &disk, &folder, "photo.bin", &found) != B_OK
		|| exfat_lookup(&store, &disk, &root, "moved.bin", &found)
			!= B_ENTRY_NOT_FOUND)
		return fail("the name after that", B_IO_ERROR);
	media.order.clear();
	status = exfat_rename(&store, &disk, &root, &folder, "photo.bin", NULL,
		&root, "moved.bin", &time, &renamed);
	if (status != B_OK)
		return fail("rename across", status);
	if (media.order.find("WFW") == std::string::npos
		|| media.order.back() != 'W') {
		fprintf(stderr, "the rename did %s\n", media.order.c_str());
		return 1;
	}
	status = exfat_set_size(&store, &disk, &root, &renamed, 100, 100, &time,
		EXFAT_TIME_MODIFY | EXFAT_TIME_ACCESS);
	if (status != B_OK)
		return fail("truncate", status);
	status = exfat_read_bytes(&store, &disk, &renamed, 0, block, 100, &moved);
	if (status != B_OK || moved != 100 || block[0] != 0x5a)
		return fail("truncated read", status);

	char longName[256];
	memset(longName, 'n', 255);
	longName[255] = '\0';
	exfat_node longFile;
	status = exfat_create(&store, &disk, NULL, &root, longName, false, 0,
		&time, &longFile);
	if (status != B_OK)
		return fail("long name", status);
	exfat_node longRead;
	status = exfat_read_entry(&store, &disk, &root, longFile.entry_index,
		&longRead);
	if (status != B_OK || longRead.secondary_count != 18)
		return fail("read 255-char entry", status);
	status = exfat_remove_entry(&store, &disk, NULL, &root, longName, &found);
	if (status != B_OK)
		return fail("unlink long", status);

	exfat_node child;
	status = exfat_create(&store, &disk, &root, &folder, "only", false, 0,
		&time, &child);
	if (status != B_OK)
		return fail("child", status);
	status = exfat_remove_entry(&store, &disk, &root, &folder, "only", &found);
	if (status != B_OK)
		return fail("unlink child", status);
	status = exfat_free_allocation(&store, &disk, found.first_cluster,
		found.data_length, found.flags);
	if (status != B_OK)
		return fail("free child", status);
	status = exfat_remove_entry(&store, &disk, NULL, &root, "Album", &found);
	if (status != B_OK)
		return fail("rmdir", status);
	status = exfat_free_allocation(&store, &disk, found.first_cluster,
		found.data_length, found.flags);
	if (status != B_OK)
		return fail("free dir", status);

	exfat_node has;
	status = exfat_create(&store, &disk, NULL, &root, "Has", true, 0, &time,
		&has);
	if (status != B_OK)
		return fail("has", status);
	has.up = &root;
	exfat_node inside;
	status = exfat_create(&store, &disk, &root, &has, "inside.txt", false, 0,
		&time, &inside);
	if (status != B_OK)
		return fail("inside", status);
	exfat_node emptyDir;
	status = exfat_create(&store, &disk, NULL, &root, "Empty", true, 0, &time,
		&emptyDir);
	if (status != B_OK)
		return fail("empty dir", status);
	emptyDir.up = &root;
	status = exfat_rename(&store, &disk, &root, &root, "Empty", NULL, &root,
		"Has", &time, &renamed);
	if (status != B_DIRECTORY_NOT_EMPTY)
		return fail("rename onto full dir", status);
	status = exfat_lookup(&store, &disk, &has, "inside.txt", &found);
	if (status != B_OK)
		return fail("inside remains", status);
	status = exfat_rename(&store, &disk, &root, &root, "Has", NULL, &root,
		"Empty", &time, &renamed);
	if (status != B_OK)
		return fail("rename onto empty dir", status);
	status = exfat_free_allocation(&store, &disk, emptyDir.first_cluster,
		emptyDir.data_length, emptyDir.flags);
	if (status != B_OK)
		return fail("free empty", status);

	exfat_node box;
	status = exfat_create(&store, &disk, NULL, &root, "Packed", true, 0,
		&time, &box);
	if (status != B_OK)
		return fail("packed", status);
	box.up = &root;
	uint64 packedLength = box.data_length;
	int growths = 0;
	int fit = 0;
	// A file takes three entries of 32 bytes. This many are more than what two
	// clusters can hold.
	const int most = (int)((disk.block_size << disk.blocks_per_cluster_shift)
		/ 32) + 8;
	for (int made = 0; made < most && growths < 2; made++) {
		char name[32];
		snprintf(name, sizeof(name), "p%04d", made);
		exfat_node one;
		status = exfat_create(&store, &disk, &root, &box, name, false, 0,
			&time, &one);
		if (status != B_OK)
			return fail("pack file", status);
		if (box.data_length != packedLength) {
			if (growths == 0)
				fit = made;
			growths++;
			packedLength = box.data_length;
		}
	}
	if (growths < 2 || fit < 1)
		return fail("pack grow", growths);
	for (int extra = 0; extra < fit - 1; extra++) {
		char name[32];
		snprintf(name, sizeof(name), "q%04d", extra);
		exfat_node one;
		status = exfat_create(&store, &disk, &root, &box, name, false, 0,
			&time, &one);
		if (status != B_OK)
			return fail("pack fill", status);
	}
	uint64 beforeRename = box.data_length;
	status = exfat_rename(&store, &disk, &root, &box, "p0000", &root, &box,
		"moved000", &time, &renamed);
	if (status != B_OK)
		return fail("rename full", status);
	if (box.data_length < beforeRename)
		return fail("folder shrank", status);
	status = exfat_lookup(&store, &disk, &box, "moved000", &found);
	if (status != B_OK)
		return fail("moved in full dir", status);
	status = exfat_lookup(&store, &disk, &box, "p0001", &found);
	if (status != B_OK)
		return fail("neighbor in full dir", status);

	for (int index = 0; index < 300; index++) {
		char name[32];
		snprintf(name, sizeof(name), "f%03d.dat", index);
		exfat_node many;
		status = exfat_create(&store, &disk, NULL, &root, name, false, 0,
			&time, &many);
		if (status != B_OK)
			return fail(name, status);
	}

	exfat_node chain[12];
	exfat_node* parent = &root;
	for (int level = 0; level < 12; level++) {
		char name[32];
		snprintf(name, sizeof(name), "d%d", level);
		status = exfat_create(&store, &disk, parent->up, parent, name, true, 0,
			&time, &chain[level]);
		if (status != B_OK)
			return fail(name, status);
		chain[level].up = parent;
		parent = &chain[level];
	}

	if (large) {
		exfat_node big;
		status = exfat_create(&store, &disk, NULL, &root, "big.bin", false, 0,
			&time, &big);
		if (status != B_OK)
			return fail("big create", status);
		uint64 at = 4ull * 1024ull * 1024ull * 1024ull + 64;
		uint8 mark[16];
		memset(mark, 0x11, sizeof(mark));
		status = exfat_write_bytes(&store, &disk, &root, &big, at, mark,
			sizeof(mark), &time, &moved);
		if (status != B_OK)
			return fail("big write", status);
		if (big.data_length <= 4ull * 1024ull * 1024ull * 1024ull)
			return fail("big size", B_BAD_DATA);
	}

	/* Fill the rest of a small image. Stop when a one-cluster extend fails. */
	exfat_node filler;
	status = exfat_create(&store, &disk, NULL, &root, "fill.bin", false, 0,
		&time, &filler);
	if (status != B_OK)
		return fail("fill create", status);
	uint32 cluster = disk.block_size << disk.blocks_per_cluster_shift;
	uint8* chunk = (uint8*)malloc(cluster);
	if (chunk == NULL)
		return fail("chunk", B_NO_MEMORY);
	memset(chunk, 0x22, cluster);
	uint64 filled = 0;
	for (;;) {
		status = exfat_write_bytes(&store, &disk, &root, &filler, filled, chunk,
			cluster, &time, &moved);
		if (status == B_DEVICE_FULL)
			break;
		if (status != B_OK) {
			free(chunk);
			return fail("fill", status);
		}
		filled += cluster;
		if (large || filled > 8ull * 1024ull * 1024ull)
			break;
	}
	free(chunk);
	exfat_node rejected;
	status = exfat_create(&store, &disk, NULL, &root, "nospace", true, 0,
		&time, &rejected);
	if (disk.free_clusters == 0 && status != B_DEVICE_FULL && status != B_OK) {
		/* An empty directory needs a cluster. Anything but success or full
		   is a real error. A success means a hole in the directory itself. */
	}
	if (disk.free_clusters == 0 && status != B_DEVICE_FULL && status != B_OK)
		return fail("full create", status);

	status = exfat_sync(&store, &disk);
	if (status != B_OK)
		return fail("sync", status);
	exfat_disk_close(&disk);
	close(fd);
	printf("wrote %s\n", path);
	return 0;
}


static int
cut_power(const char* path)
{
	int fd = open(path, O_RDWR);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	uint8 boot[512];
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot)) {
		close(fd);
		return fail("boot", B_IO_ERROR);
	}
	image media;
	media.fd = fd;
	media.block_size = 1u << boot[108];
	/* The first write marks the boot sector dirty. Later writes fail, which
	   is the power loss. */
	media.writes_left = 1;
	media.flush_fails = false;
	media.keep_back = false;
	exfat_store store;
	store.cookie = &media;
	store.read = image_read;
	store.write = image_write;
	store.flush = image_flush;
	store.drive_flush = NULL;
	exfat_disk disk;
	status_t status = exfat_disk_open(&store, boot, &disk);
	if (status != B_OK || !disk.can_write) {
		close(fd);
		return fail("cut open", status);
	}
	exfat_node root;
	exfat_root(&store, &disk, &root);
	exfat_time time = now_time();
	exfat_node file;
	status = exfat_create(&store, &disk, NULL, &root, "cut.bin", false, 0,
		&time, &file);
	close(fd);
	if (status == B_OK)
		return fail("cut should have stopped", status);
	fd = open(path, O_RDWR);
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot)) {
		close(fd);
		return fail("reread boot", B_IO_ERROR);
	}
	media.fd = fd;
	media.writes_left = -1;
	media.flush_fails = false;
	store.cookie = &media;
	exfat_disk again;
	status = exfat_disk_open(&store, boot, &again);
	if (status != B_OK) {
		close(fd);
		return fail("reopen", status);
	}
	bool dirty = !again.can_write;
	fprintf(stderr, "after cut: %s\n", again.read_only_reason);
	exfat_disk_close(&again);
	close(fd);
	if (!dirty)
		return fail("expected read-only", B_BAD_DATA);
	printf("cut %s\n", path);
	return 0;
}


static uint16
seed_name_hash(const char* ascii)
{
	uint16 hash = 0;
	for (size_t i = 0; ascii[i] != '\0'; i++) {
		uint8 c = (uint8)ascii[i];
		if (c >= 'a' && c <= 'z')
			c = (uint8)(c - 32);
		hash = (uint16)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + c);
		hash = (uint16)(((hash & 1) ? 0x8000 : 0) + (hash >> 1) + 0);
	}
	return hash;
}


static uint16
seed_entry_checksum(const uint8* bytes, uint32 entries)
{
	uint32 length = entries * 32;
	uint16 sum = 0;
	for (uint32 i = 0; i < length; i++) {
		if (i == 2 || i == 3)
			continue;
		sum = (uint16)(((sum & 1) ? 0x8000 : 0) + (sum >> 1) + bytes[i]);
	}
	return sum;
}


static int
seed(const char* path)
{
	int fd = open(path, O_RDWR);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	uint8 boot[512];
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot)) {
		perror("boot");
		close(fd);
		return 1;
	}
	uint8 shift = boot[108];
	if (shift < 9 || shift > 12) {
		fprintf(stderr, "unexpected sector shift %u\n", shift);
		close(fd);
		return 1;
	}
	image media;
	media.fd = fd;
	media.block_size = 1u << shift;
	media.writes_left = -1;
	media.flush_fails = false;
	media.keep_back = false;
	exfat_store store;
	store.cookie = &media;
	store.read = image_read;
	store.write = image_write;
	store.flush = image_flush;
	store.drive_flush = NULL;
	exfat_disk disk;
	status_t status = exfat_disk_open(&store, boot, &disk);
	if (status != B_OK || !disk.can_write) {
		fprintf(stderr, "seed open %d %s\n", status, disk.read_only_reason);
		exfat_disk_close(&disk);
		close(fd);
		return 1;
	}
	exfat_node root;
	status = exfat_root(&store, &disk, &root);
	if (status != B_OK) {
		exfat_disk_close(&disk);
		close(fd);
		return fail("seed root", status);
	}
	exfat_time time = now_time();
	exfat_node file;
	status = exfat_create(&store, &disk, NULL, &root, "hello.txt", false, 0,
		&time, &file);
	const char* text = "hello exfat\n";
	uint64 moved = 0;
	if (status == B_OK) {
		status = exfat_write_bytes(&store, &disk, &root, &file, 0, text,
			strlen(text), &time, &moved);
	}
	/* Plant CritSec folder for the QEMU guest DirectoryIterator test:
	   alpha.txt, then a 5-entry set (0x85, 0xC0, 0xC1 "bad", 0xC2, 0xE0)
	   so DirectoryIterator::_GetNext() hits the unknown 0xC2 critical
	   secondary with one entry left and must enter its skipSet path to
	   consume the trailing 0xE0 entry, then omega.txt. */
	if (status == B_OK) {
		exfat_node critDir;
		status = exfat_create(&store, &disk, NULL, &root, "CritSec", true, 0,
			&time, &critDir);
		if (status == B_OK) {
			critDir.up = &root;
			exfat_node alpha;
			status = exfat_create(&store, &disk, &root, &critDir, "alpha.txt",
				false, 0, &time, &alpha);
			if (status == B_OK) {
				uint64 wrote = 0;
				status = exfat_write_bytes(&store, &disk, &critDir, &alpha, 0,
					"alpha\n", 6, &time, &wrote);
			}
			if (status == B_OK) {
				uint32 badSlot = alpha.entry_index + alpha.secondary_count + 1;
				uint64 badOff = (uint64)badSlot * 32;
				uint64 phys = 0;
				uint64 run = 0;
				status = exfat_map(&store, &disk, critDir.first_cluster,
					critDir.data_length, critDir.flags, badOff, &phys, &run);
				if (status == B_OK) {
					uint8 badSet[5 * 32];
					memset(badSet, 0, sizeof(badSet));
					badSet[0] = 0x85;
					badSet[1] = 4;
					badSet[32] = 0xc0;
					badSet[32 + 1] = 0x01;
					badSet[32 + 3] = 3;
					uint16 nh = seed_name_hash("bad");
					badSet[32 + 4] = (uint8)nh;
					badSet[32 + 5] = (uint8)(nh >> 8);
					badSet[64] = 0xc1;
					badSet[64 + 2] = 'b';
					badSet[64 + 4] = 'a';
					badSet[64 + 6] = 'd';
					badSet[96] = 0xc2; /* unknown critical secondary */
					badSet[128] = 0xe0; /* trailing entry consumed by skipSet */
					uint16 sum = seed_entry_checksum(badSet, 5);
					badSet[2] = (uint8)sum;
					badSet[3] = (uint8)(sum >> 8);
					if (pwrite(fd, badSet, sizeof(badSet), (off_t)phys)
							!= (ssize_t)sizeof(badSet))
						status = B_IO_ERROR;
				}
			}
			if (status == B_OK) {
				exfat_node omega;
				status = exfat_create(&store, &disk, &root, &critDir,
					"omega.txt", false, 0, &time, &omega);
				if (status == B_OK) {
					uint64 wrote = 0;
					status = exfat_write_bytes(&store, &disk, &critDir, &omega,
						0, "omega\n", 6, &time, &wrote);
				}
			}
		}
	}
	// Plant Custom, a folder with the read-only attribute, as Windows leaves
	// a folder it has customised (desktop.ini). It must stay writable.
	if (status == B_OK) {
		exfat_node customDir;
		status = exfat_create(&store, &disk, NULL, &root, "Custom", true,
			EXFAT_ENTRY_ATTRIB_READ_ONLY, &time, &customDir);
	}
	if (status == B_OK)
		status = exfat_sync(&store, &disk);
	exfat_disk_close(&disk);
	close(fd);
	if (status != B_OK || moved != strlen(text))
		return fail("seed", status);
	printf("seed %s\n", path);
	return 0;
}


static int
expect_mark(exfat_store* store, exfat_disk* disk, exfat_node* root,
	const char* name, unsigned char mark, uint64 length)
{
	exfat_node found;
	status_t status = exfat_lookup(store, disk, root, name, &found);
	if (status != B_OK)
		return fail(name, status);
	printf("%s valid %llu data %llu flags 0x%x first %u\n", name,
		(unsigned long long)found.valid_length,
		(unsigned long long)found.data_length, found.flags,
		found.first_cluster);
	if (found.valid_length != length || found.data_length < length)
		return fail(name, B_BAD_DATA);
	uint8* buf = (uint8*)malloc((size_t)length);
	if (buf == NULL)
		return fail(name, B_NO_MEMORY);
	uint64 moved = 0;
	status = exfat_read_bytes(store, disk, &found, 0, buf, length, &moved);
	int bad = status != B_OK || moved != length;
	for (uint64 i = 0; !bad && i < length; i++) {
		if (buf[i] != mark)
			bad = 1;
	}
	free(buf);
	if (bad)
		return fail(name, status == B_OK ? B_BAD_DATA : status);
	if ((found.flags & 0x02) == 0)
		printf("%s is FAT-chained\n", name);
	else
		printf("%s is contiguous\n", name);
	return 0;
}


static int
pull(const char* path)
{
	int fd = open(path, O_RDONLY);
	if (fd < 0) {
		perror(path);
		return 1;
	}
	uint8 boot[512];
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot)) {
		perror("boot");
		close(fd);
		return 1;
	}
	uint8 shift = boot[108];
	if (shift < 9 || shift > 12) {
		close(fd);
		return fail("sector shift", B_BAD_DATA);
	}
	image media;
	media.fd = fd;
	media.block_size = 1u << shift;
	media.writes_left = -1;
	media.flush_fails = false;
	media.keep_back = false;
	exfat_store store;
	store.cookie = &media;
	store.read = image_read;
	store.write = image_write;
	store.flush = image_flush;
	store.drive_flush = NULL;
	exfat_disk disk;
	status_t status = exfat_disk_open(&store, boot, &disk);
	if (status != B_OK) {
		close(fd);
		return fail("pull open", status);
	}
	fprintf(stderr, "pull open: %s\n", disk.read_only_reason);
	exfat_node root;
	status = exfat_root(&store, &disk, &root);
	int result = 0;
	if (status != B_OK)
		result = fail("pull root", status);
	if (result == 0)
		result = expect_mark(&store, &disk, &root, "even.bin", 'a', 1500);
	if (result == 0)
		result = expect_mark(&store, &disk, &root, "sync.bin", 'T', 1000);
	if (result == 0)
		result = expect_mark(&store, &disk, &root, "pull.bin", 'P', 4196);
	if (result == 0)
		result = expect_mark(&store, &disk, &root, "frag.bin", 'F',
			3u * 32768u);
	// Written by scripts/exfat-guest.sh: a times or mode change while the
	// data was still in the file cache kept its valid length.
	static const struct {
		const char*		name;
		unsigned char	mark;
	} kChanged[] = {
		{ "vdl-touch-open", 'O' },
		{ "vdl-chmod-open", 'M' },
		{ "vdl-touch-closed", 'C' },
		{ "vdl-chmod-closed", 'D' },
		{ "vdl-mv-moved", 'V' }
	};
	for (size_t i = 0; result == 0
			&& i < sizeof(kChanged) / sizeof(kChanged[0]); i++) {
		result = expect_mark(&store, &disk, &root, kChanged[i].name,
			kChanged[i].mark, 5000);
	}
	// The guest changed the mode of this folder, made a file in it, and gave it
	// another name and back.
	if (result == 0) {
		exfat_node custom;
		status = exfat_lookup(&store, &disk, &root, "Custom", &custom);
		if (status == B_OK
			&& (custom.attributes & EXFAT_ENTRY_ATTRIB_READ_ONLY) == 0) {
			status = B_BAD_DATA;
		}
		if (status != B_OK)
			result = fail("Custom keeps its attribute", status);
	}
	exfat_disk_close(&disk);
	close(fd);
	if (result == 0)
		printf("pull %s\n", path);
	return result;
}


static int
test_bitmap_next_free_edge(void)
{
	/* Regression test for bitmap_next_free(): pass 1 limit in the middle of a
	   byte (cluster 7 = bit 5), bit 0 (cluster 2) free, bits 1-5 (clusters 3-7)
	   used, hint at cluster 8 (bits 6-7 used), plus one more free cluster (10)
	   so free_clusters == 2. Allocating count = 2 must not loop forever. */
	const uint32 blockSize = 512;
	const uint32 totalBlocks = 64;
	uint8* mem = (uint8*)calloc(totalBlocks, blockSize);
	if (mem == NULL)
		return fail("bitmap edge alloc", B_NO_MEMORY);

	struct mem_store {
		uint8*	data;
		uint32	block_size;
		uint32	blocks;
	} state = { mem, blockSize, totalBlocks };

	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.cookie = &state;
	store.read = [](void* cookie, uint64 block, void* buf, uint32 blocks) -> status_t {
		mem_store* s = (mem_store*)cookie;
		if (block + blocks > s->blocks)
			return B_IO_ERROR;
		memcpy(buf, s->data + block * s->block_size, (size_t)blocks * s->block_size);
		return B_OK;
	};
	store.write = [](void* cookie, uint64 block, const void* buf, uint32 blocks) -> status_t {
		mem_store* s = (mem_store*)cookie;
		if (block + blocks > s->blocks)
			return B_IO_ERROR;
		memcpy(s->data + block * s->block_size, buf, (size_t)blocks * s->block_size);
		return B_OK;
	};
	store.flush = [](void*, uint64, uint32) -> status_t { return B_OK; };

	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = blockSize;
	disk.blocks_per_cluster_shift = 0; /* 1 block (512 B) per cluster */
	disk.cluster_count = 16; /* clusters 2..17 */
	disk.fat_block = 4;
	disk.data_block = 8;
	disk.root_cluster = 3;
	disk.can_write = true;
	disk.dirty = true;
	disk.bitmap_bytes = 2; /* 16 bits */
	disk.bitmap = (uint8*)calloc(1, disk.bitmap_bytes);
	disk.bitmap_clusters = (uint32*)calloc(1, sizeof(uint32));
	if (disk.bitmap == NULL || disk.bitmap_clusters == NULL) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("bitmap edge disk", B_NO_MEMORY);
	}
	disk.bitmap_clusters[0] = 4;
	disk.bitmap_cluster_count = 1;
	/* Byte 0 (clusters 2..9): bit 0 (cluster 2) FREE, bits 1..7 (3..9) USED -> 0xFE */
	disk.bitmap[0] = 0xfe;
	/* Byte 1 (clusters 10..17): bit 0 (cluster 10) FREE, bits 1..7 (11..17) USED -> 0xFE */
	disk.bitmap[1] = 0xfe;
	disk.free_clusters = 2;
	disk.hint = 8; /* pass 0 scans 8..17, pass 1 scans 2..7 (limit=7, bit 5) */

	exfat_node node;
	memset(&node, 0, sizeof(node));
	node.detached = true; /* avoid directory write; exercises alloc_run + alloc_one */
	node.flags = 0x01;
	status_t status = exfat_set_size(&store, &disk, NULL, &node,
		2u * blockSize, 0, NULL, 0);
	int result = 0;
	if (status != B_OK || disk.free_clusters != 0 || node.first_cluster < 2)
		result = fail("bitmap_next_free edge", status);
	exfat_disk_close(&disk);
	free(mem);
	return result;
}


static int
test_unknown_critical_secondary(void)
{
	/* Lookup by name skips a set with an unknown critical secondary (0xC2):
	   a folder contains alpha.txt, a 4-entry set with a 0xC2 secondary, and
	   omega.txt. Both normal files must be found by name via exfat_lookup().
	   (DirectoryIterator listing is kernel-only and tested in QEMU via
	   scripts/exfat-guest.c.) */
	const uint32 blockSize = 512;
	const uint32 totalBlocks = 64;
	uint8* mem = (uint8*)calloc(totalBlocks, blockSize);
	if (mem == NULL)
		return fail("crit secondary alloc", B_NO_MEMORY);

	struct mem_store {
		uint8*	data;
		uint32	block_size;
		uint32	blocks;
	} state = { mem, blockSize, totalBlocks };

	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.cookie = &state;
	store.read = [](void* cookie, uint64 block, void* buf, uint32 blocks) -> status_t {
		mem_store* s = (mem_store*)cookie;
		if (block + blocks > s->blocks)
			return B_IO_ERROR;
		memcpy(buf, s->data + block * s->block_size, (size_t)blocks * s->block_size);
		return B_OK;
	};
	store.write = [](void* cookie, uint64 block, const void* buf, uint32 blocks) -> status_t {
		mem_store* s = (mem_store*)cookie;
		if (block + blocks > s->blocks)
			return B_IO_ERROR;
		memcpy(s->data + block * s->block_size, buf, (size_t)blocks * s->block_size);
		return B_OK;
	};
	store.flush = [](void*, uint64, uint32) -> status_t { return B_OK; };

	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = blockSize;
	disk.blocks_per_cluster_shift = 1; /* 1024 B per cluster (32 dir entries) */
	disk.cluster_count = 16;
	disk.fat_block = 4;
	disk.data_block = 8;
	disk.root_cluster = 3;
	disk.can_write = true;
	disk.dirty = true;
	disk.bitmap_bytes = 2;
	disk.bitmap = (uint8*)calloc(1, disk.bitmap_bytes);
	disk.bitmap_clusters = (uint32*)calloc(1, sizeof(uint32));
	if (disk.bitmap == NULL || disk.bitmap_clusters == NULL) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("crit secondary disk", B_NO_MEMORY);
	}
	disk.bitmap_clusters[0] = 2;
	disk.bitmap_cluster_count = 1;
	disk.bitmap[0] = 0x03; /* clusters 2 (bitmap) and 3 (root) used */
	disk.free_clusters = 14;
	disk.hint = 4;

	exfat_node dir;
	memset(&dir, 0, sizeof(dir));
	dir.root = true;
	dir.is_dir = true;
	dir.first_cluster = 3;
	dir.data_length = 1024;
	dir.valid_length = 1024;
	dir.flags = 0x03;

	exfat_time time = now_time();
	exfat_node firstFile;
	status_t status = exfat_create(&store, &disk, NULL, &dir, "alpha.txt",
		false, 0, &time, &firstFile);
	if (status != B_OK) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("crit alpha create", status);
	}

	/* Inject a 4-entry set right after alpha.txt (entries 3..6) containing an
	   unknown critical secondary entry (0xC2): 0x85 (chunkCount=3), 0xC0,
	   0xC2, 0xC1 ("bad"). */
	uint8* dirBytes = mem + (disk.data_block + (dir.first_cluster - 2) * 2) * blockSize;
	uint32 badSlot = firstFile.entry_index + firstFile.secondary_count + 1;
	uint8* badSet = dirBytes + badSlot * 32;
	memset(badSet, 0, 4 * 32);
	badSet[0] = 0x85;
	badSet[1] = 3;
	badSet[32] = 0xc0;
	badSet[32 + 1] = 0x01;
	badSet[32 + 3] = 3; /* name length */
	badSet[64] = 0xc2; /* unknown critical secondary */
	badSet[96] = 0xc1;
	badSet[96 + 2] = 'b';
	badSet[96 + 4] = 'a';
	badSet[96 + 6] = 'd';

	exfat_node secondFile;
	status = exfat_create(&store, &disk, NULL, &dir, "omega.txt",
		false, 0, &time, &secondFile);
	if (status != B_OK) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("crit omega create", status);
	}

	/* Both normal files must be found by name via exfat_lookup(). */
	exfat_node found;
	status = exfat_lookup(&store, &disk, &dir, "alpha.txt", &found);
	if (status != B_OK || found.entry_index != firstFile.entry_index) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("crit lookup alpha", status);
	}
	status = exfat_lookup(&store, &disk, &dir, "omega.txt", &found);
	if (status != B_OK || found.entry_index != secondFile.entry_index) {
		exfat_disk_close(&disk);
		free(mem);
		return fail("crit lookup omega", status);
	}

	exfat_disk_close(&disk);
	free(mem);
	return 0;
}


static int
test_chain_loops(void)
{
	// exfat_chain_loops() on a FAT in memory: 512-byte clusters, FAT in
	// block 4. Each case writes a chain and asks about a file length.
	const uint32 blockSize = 512;
	const uint32 totalBlocks = 64;
	uint8* mem = (uint8*)calloc(totalBlocks, blockSize);
	if (mem == NULL)
		return fail("chain loops alloc", B_NO_MEMORY);

	struct mem_store {
		uint8*	data;
		uint32	block_size;
		uint32	blocks;
	} state = { mem, blockSize, totalBlocks };

	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.cookie = &state;
	store.read = [](void* cookie, uint64 block, void* buf, uint32 blocks) -> status_t {
		mem_store* s = (mem_store*)cookie;
		if (block + blocks > s->blocks)
			return B_IO_ERROR;
		memcpy(buf, s->data + block * s->block_size, (size_t)blocks * s->block_size);
		return B_OK;
	};
	store.write = [](void*, uint64, const void*, uint32) -> status_t {
		return B_IO_ERROR;
	};
	store.flush = [](void*, uint64, uint32) -> status_t { return B_OK; };

	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = blockSize;
	disk.blocks_per_cluster_shift = 0;
	disk.cluster_count = 16; /* clusters 2..17 */
	disk.fat_block = 4;
	disk.data_block = 8;
	disk.root_cluster = 3;

	static const struct {
		const char*	what;
		uint32		chain[8];	/* next of cluster 2, 3, ... 9; 0 = free */
		uint32		clusters;	/* file length in clusters */
		uint8		flags;
		bool		loops;
	} kCases[] = {
		{ "good chain", { 3, 4, 0xffffffff }, 3, 0x01, false },
		{ "self loop", { 2 }, 2, 0x01, true },
		{ "self loop, one cluster", { 2 }, 1, 0x01, false },
		{ "loop inside the file", { 3, 4, 3 }, 4, 0x01, true },
		{ "loop after the file", { 3, 4, 5, 3 }, 3, 0x01, false },
		{ "loop at the last cluster", { 3, 4, 5, 3 }, 5, 0x01, true },
		{ "long tail loop", { 3, 4, 5, 6, 7, 8, 9, 5 }, 8, 0x01, false },
		{ "long tail loop, longer file", { 3, 4, 5, 6, 7, 8, 9, 5 }, 9, 0x01,
			true },
		{ "short chain", { 0xffffffff }, 3, 0x01, false },
		{ "chain into a free cluster", { 3, 0 }, 4, 0x01, false },
		{ "no FAT chain", { 2 }, 4, 0x03, false }
	};
	int result = 0;
	for (size_t i = 0; result == 0 && i < sizeof(kCases) / sizeof(kCases[0]);
			i++) {
		uint8* fat = mem + disk.fat_block * blockSize;
		memset(fat, 0, blockSize);
		for (uint32 c = 0; c < 8; c++) {
			uint32 next = kCases[i].chain[c];
			uint8* entry = fat + (2 + c) * 4;
			entry[0] = (uint8)next;
			entry[1] = (uint8)(next >> 8);
			entry[2] = (uint8)(next >> 16);
			entry[3] = (uint8)(next >> 24);
		}
		bool loops = !kCases[i].loops;
		status_t status = exfat_chain_loops(&store, &disk, 2,
			(uint64)kCases[i].clusters * blockSize - 7, kCases[i].flags,
			&loops);
		if (status != B_OK || loops != kCases[i].loops)
			result = fail(kCases[i].what, status == B_OK ? B_BAD_DATA : status);
	}
	free(mem);
	return result;
}


/*!	A file is moved, and the power goes when the disk has everything up to the
	last flush, and of the rest only the block that was written last: the one
	with the old name. The file has to be there under one of its names, in a new
	look at the disk.
*/
static int
move_and_cut(const char* path, const char* what, int files, bool replace)
{
	int fd = open(path, O_RDWR);
	uint8 boot[512];
	if (fd < 0 || pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot))
		return fail(path, B_IO_ERROR);
	image media;
	media.fd = fd;
	media.block_size = 1u << boot[108];
	media.writes_left = -1;
	media.flush_fails = false;
	media.keep_back = true;
	media.last_block = 0;
	exfat_store store;
	store.cookie = &media;
	store.read = image_read;
	store.write = image_write;
	store.flush = image_flush;
	store.drive_flush = NULL;
	exfat_disk disk;
	status_t status = exfat_disk_open(&store, boot, &disk);
	if (status != B_OK || !disk.can_write)
		return fail("move open", status);
	exfat_node root;
	exfat_root(&store, &disk, &root);
	exfat_time time = now_time();
	exfat_node from;
	exfat_node node;
	std::string folder(what);
	status = exfat_create(&store, &disk, NULL, &root, (folder + "-from").c_str(),
		true, 0, &time, &from);
	if (status == B_OK) {
		status = exfat_create(&store, &disk, &root, &from, "old.bin", false, 0,
			&time, &node);
	}
	if (status == B_OK)
		status = image_flush(&media, 0, 0);
	// Nothing of this folder is on the disk yet when the file moves into it.
	exfat_node to;
	if (status == B_OK) {
		status = exfat_create(&store, &disk, NULL, &root,
			(folder + "-to").c_str(), true, 0, &time, &to);
	}
	for (int i = 0; status == B_OK && i < files; i++) {
		status = exfat_create(&store, &disk, &root, &to,
			("file" + std::to_string(i)).c_str(), false, 0, &time, &node);
	}
	if (status == B_OK && replace) {
		status = exfat_create(&store, &disk, &root, &to, "new.bin", false, 0,
			&time, &node);
	}
	if (status != B_OK)
		return fail("move prepare", status);
	exfat_node moved;
	status = exfat_rename(&store, &disk, &root, &from, "old.bin", &root, &to,
		"new.bin", &time, &moved);
	if (status != B_OK)
		return fail("move", status);

	std::vector<uint8> last = media.waiting[media.last_block];
	media.waiting.clear();
	media.keep_back = false;
	if (last.size() != media.block_size
		|| pwrite(fd, &last[0], last.size(),
			(off_t)(media.last_block * media.block_size))
			!= (ssize_t)last.size())
		return fail("the last block", B_IO_ERROR);
	exfat_disk_close(&disk);

	// exfat_disk_open() refuses to write to a disk that was not unmounted, but
	// it can be read.
	exfat_disk again;
	if (pread(fd, boot, sizeof(boot), 0) != (ssize_t)sizeof(boot))
		return fail("move reread", B_IO_ERROR);
	status = exfat_disk_open(&store, boot, &again);
	if (status != B_OK)
		return fail("move reopen", status);
	exfat_root(&store, &again, &root);
	exfat_node found;
	bool there = false;
	if (exfat_lookup(&store, &again, &root, (folder + "-to").c_str(), &to)
			== B_OK
		&& exfat_lookup(&store, &again, &to, "new.bin", &found) == B_OK)
		there = true;
	if (exfat_lookup(&store, &again, &root, (folder + "-from").c_str(), &from)
			== B_OK
		&& exfat_lookup(&store, &again, &from, "old.bin", &found) == B_OK)
		there = true;
	exfat_disk_close(&again);
	// for the next one: as if the disk had been repaired
	boot[106] &= ~2;
	bool written = pwrite(fd, boot, sizeof(boot), 0) == (ssize_t)sizeof(boot);
	close(fd);
	if (!there || !written) {
		fprintf(stderr, "%s: ", what);
		return fail("the file is gone", B_ENTRY_NOT_FOUND);
	}
	printf("moved, %s\n", what);
	return 0;
}


struct block_store {
	std::vector<uint8>				bytes;
	std::map<uint64, std::vector<uint8> >	waiting;
		// written, but not on the disk until a flush
	std::vector<std::pair<std::vector<uint8>,
		std::map<uint64, std::vector<uint8> > > >	flushes;
		// how it was before each one
};


static status_t
block_read(void* cookie, uint64 block, void* buffer, uint32 blocks)
{
	block_store* store = (block_store*)cookie;
	for (uint32 i = 0; i < blocks; i++) {
		if ((block + i + 1) * 512 > store->bytes.size())
			return B_IO_ERROR;
		const uint8* from = &store->bytes[(block + i) * 512];
		if (store->waiting.count(block + i) != 0)
			from = &store->waiting[block + i][0];
		memcpy((uint8*)buffer + i * 512, from, 512);
	}
	return B_OK;
}


static status_t
block_write(void* cookie, uint64 block, const void* buffer, uint32 blocks)
{
	block_store* store = (block_store*)cookie;
	for (uint32 i = 0; i < blocks; i++) {
		if ((block + i + 1) * 512 > store->bytes.size())
			return B_IO_ERROR;
		const uint8* from = (const uint8*)buffer + i * 512;
		store->waiting[block + i].assign(from, from + 512);
	}
	return B_OK;
}


static status_t
block_flush(void* cookie, uint64, uint32)
{
	block_store* store = (block_store*)cookie;
	store->flushes.push_back(std::make_pair(store->bytes, store->waiting));
	std::map<uint64, std::vector<uint8> >::iterator next;
	for (next = store->waiting.begin(); next != store->waiting.end(); next++)
		memcpy(&store->bytes[next->first * 512], &next->second[0], 512);
	store->waiting.clear();
	return B_OK;
}


/*!	Files in a folder of two blocks, one after the other. The size of each one
	changes, and the disk gets any one of the blocks that were written, or all but
	one: the file has to be there every time.
*/
static int
size_and_cut()
{
	block_store state;
	state.bytes.assign(64 * 512, 0);
	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.cookie = &state;
	store.read = block_read;
	store.write = block_write;
	store.flush = block_flush;

	uint8 bitmap[2] = { 0x03, 0 };
	uint32 bitmapCluster = 2;
	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = 512;
	disk.blocks_per_cluster_shift = 1;
	disk.cluster_count = 16;
	disk.fat_block = 4;
	disk.data_block = 8;
	disk.root_cluster = 3;
	disk.can_write = true;
	disk.dirty = true;
	disk.bitmap_bytes = 2;
	disk.bitmap = bitmap;
	disk.bitmap_clusters = &bitmapCluster;
	disk.bitmap_cluster_count = 1;
	disk.free_clusters = 14;
	disk.hint = 4;

	exfat_node dir;
	memset(&dir, 0, sizeof(dir));
	dir.root = true;
	dir.is_dir = true;
	dir.first_cluster = 3;
	dir.data_length = 1024;
	dir.valid_length = 1024;
	dir.flags = 0x03;

	exfat_time time = now_time();
	exfat_node node;
	for (int i = 0; i < 10; i++) {
		status_t status = exfat_create(&store, &disk, NULL, &dir,
			("file" + std::to_string(i)).c_str(), false, 0, &time, &node);
		if (status != B_OK)
			return fail("block end create", status);
	}
	if (dir.data_length != 1024)
		return fail("block end folder", B_BAD_VALUE);
	block_flush(&state, 0, 0);

	const std::vector<uint8> before = state.bytes;
	for (int i = 0; i < 10; i++) {
		const std::string name = "file" + std::to_string(i);
		state.bytes = before;
		state.waiting.clear();
		status_t status = exfat_lookup(&store, &disk, &dir, name.c_str(), &node);
		if (status == B_OK) {
			status = exfat_set_size(&store, &disk, NULL, &node, 700, 700, &time,
				EXFAT_TIME_MODIFY | EXFAT_TIME_ACCESS);
		}
		if (status != B_OK)
			return fail("block end size", status);
		const std::map<uint64, std::vector<uint8> > late = state.waiting;
		std::map<uint64, std::vector<uint8> >::const_iterator one;
		for (one = late.begin(); one != late.end(); one++) {
			for (int only = 0; only < 2; only++) {
				state.bytes = before;
				state.waiting = late;
				if (only != 0) {
					state.waiting.clear();
					state.waiting[one->first] = one->second;
				} else
					state.waiting.erase(one->first);
				block_flush(&state, 0, 0);
				exfat_node found;
				status = exfat_lookup(&store, &disk, &dir, name.c_str(), &found);
				if (status != B_OK)
					return fail("the file is gone after a new size", status);
			}
		}
	}
	return 0;
}


/*!	Entries that a power cut left behind the end of a folder: a whole file that
	is in the second block. New files fill the first block up to its end, and
	then it must not come back, also when only one block gets to the disk.
*/
static int
behind_the_end()
{
	block_store state;
	state.bytes.assign(64 * 512, 0);
	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.cookie = &state;
	store.read = block_read;
	store.write = block_write;
	store.flush = block_flush;

	uint8 bitmap[2] = { 0x03, 0 };
	uint32 bitmapCluster = 2;
	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = 512;
	disk.blocks_per_cluster_shift = 1;
	disk.cluster_count = 16;
	disk.fat_block = 4;
	disk.data_block = 8;
	disk.root_cluster = 3;
	disk.can_write = true;
	disk.dirty = true;
	disk.bitmap_bytes = 2;
	disk.bitmap = bitmap;
	disk.bitmap_clusters = &bitmapCluster;
	disk.bitmap_cluster_count = 1;
	disk.free_clusters = 14;
	disk.hint = 4;

	exfat_node dir;
	memset(&dir, 0, sizeof(dir));
	dir.root = true;
	dir.is_dir = true;
	dir.first_cluster = 3;
	dir.data_length = 1024;
	dir.valid_length = 1024;
	dir.flags = 0x03;

	exfat_time time = now_time();
	exfat_node node;
	status_t status = exfat_create(&store, &disk, NULL, &dir, "ghost", false, 0,
		&time, &node);
	if (status != B_OK)
		return fail("behind the end: create", status);
	block_flush(&state, 0, 0);
	// The first block of the folder is lost, and the second one is there.
	uint8* folder = &state.bytes[(8 + 2) * 512];
	memcpy(folder + 512, folder, 3 * 32);
	memset(folder, 0, 512);

	for (int i = 0; i < 5; i++) {
		state.flushes.clear();
		// 4 entries each: the fourth ends where the first block ends
		const std::string name = "a name of 20 units " + std::to_string(i);
		status = exfat_create(&store, &disk, NULL, &dir, name.c_str(), false, 0,
			&time, &node);
		if (status != B_OK)
			return fail("behind the end: new file", status);
		// The power can go before every flush, and before the next one.
		block_flush(&state, 0, 0);
		const std::vector<uint8> written = state.bytes;
		const std::vector<std::pair<std::vector<uint8>,
			std::map<uint64, std::vector<uint8> > > > cuts = state.flushes;
		for (size_t cut = 0; cut < cuts.size(); cut++) {
			std::map<uint64, std::vector<uint8> >::const_iterator one;
			for (one = cuts[cut].second.begin();
					one != cuts[cut].second.end(); one++) {
				state.bytes = cuts[cut].first;
				state.waiting.clear();
				state.waiting[one->first] = one->second;
				block_flush(&state, 0, 0);
				status = exfat_lookup(&store, &disk, &dir, "ghost", &node);
				if (status != B_ENTRY_NOT_FOUND)
					return fail("an old file came back after a cut", status);
			}
		}
		state.bytes = written;
		status = exfat_lookup(&store, &disk, &dir, "ghost", &node);
		if (status != B_ENTRY_NOT_FOUND)
			return fail("an old file came back", status);
		status = exfat_lookup(&store, &disk, &dir, name.c_str(), &node);
		if (status != B_OK)
			return fail("behind the end: the new file", status);
	}
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc < 2) {
		fprintf(stderr, "usage: exfat_host <image> [large|cut|move|seed|pull]\n");
		return 2;
	}
	if (argc > 2 && strcmp(argv[2], "cut") == 0)
		return cut_power(argv[1]);
	if (argc > 2 && strcmp(argv[2], "move") == 0) {
		return move_and_cut(argv[1], "new folder", 0, false)
			|| move_and_cut(argv[1], "longer folder", 200, false)
			|| move_and_cut(argv[1], "over another", 200, true);
	}
	if (argc > 2 && strcmp(argv[2], "seed") == 0)
		return seed(argv[1]);
	if (argc > 2 && strcmp(argv[2], "pull") == 0)
		return pull(argv[1]);
	if (test_bitmap_next_free_edge() != 0)
		return 1;
	if (test_unknown_critical_secondary() != 0)
		return 1;
	if (test_chain_loops() != 0)
		return 1;
	if (behind_the_end() != 0)
		return 1;
	if (size_and_cut() != 0)
		return 1;
	bool large = argc > 2 && strcmp(argv[2], "large") == 0;
	return run(argv[1], large);
}
