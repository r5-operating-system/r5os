/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A damaged volume: a FAT chain that loops, under a file whose size is far
 * beyond the volume. The write code must refuse it instead of walking on.
 */

#include <stdio.h>
#include <string.h>

#include "exfat_update.h"


static int sReads = 0;


static status_t
read_blocks(void*, uint64, void* buffer, uint32 blocks)
{
	// Every FAT entry of clusters 2 and 3 points at the other one.
	memset(buffer, 0, (size_t)blocks * 512);
	uint8* fat = (uint8*)buffer;
	fat[2 * 4] = 3;
	fat[3 * 4] = 2;
	// The walk never ends by itself; stop it so the test can fail.
	return ++sReads > 1000 ? B_IO_ERROR : B_OK;
}


int
main()
{
	exfat_store store;
	memset(&store, 0, sizeof(store));
	store.read = read_blocks;
	exfat_disk disk;
	memset(&disk, 0, sizeof(disk));
	disk.block_size = 512;
	disk.cluster_count = 100;
	disk.fat_block = 1;
	disk.data_block = 2;
	exfat_node node;
	memset(&node, 0, sizeof(node));
	node.first_cluster = 2;
	node.data_length = node.valid_length = (uint64)1 << 40;
	node.flags = 0x01;

	char byte;
	uint64 moved = 0;
	status_t status = exfat_read_bytes(&store, &disk, &node,
		(uint64)1 << 39, &byte, 1, &moved);
	if (status != B_BAD_DATA || sReads != 0) {
		fprintf(stderr, "fail: a looping chain was walked (%d, %d reads)\n",
			status, sReads);
		return 1;
	}
	printf("exfat bounds test: clean\n");
	return 0;
}
