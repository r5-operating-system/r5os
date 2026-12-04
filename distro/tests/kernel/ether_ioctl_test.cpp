/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Calls the ethernet driver ioctls with buffers in user memory, the way a
 * program does, to check that the drivers copy them with user_memcpy().
 * Under SMAP a driver that loads or stores through the pointer directly
 * enters the kernel debugger.
 *
 * Usage: ether_ioctl_test [device ...]
 * Without arguments it tests every device under /dev/net.
 * Each line of output starts with "ether:". Exit 0 when every device passed.
 *
 * Only calls without lasting effect are made: the address, the frame size,
 * the link state, and a multicast address that is added and removed again.
 * Promiscuous mode, non-blocking mode and the link-state semaphore belong
 * to the network stack and are left alone.
 */


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>
#include <ether_driver.h>


static int sFailures = 0;


static void
report(const char* device, const char* call, status_t status, bool good,
	const char* detail = "")
{
	printf("ether: %s %s %s (%s)%s%s\n", device, call, good ? "ok" : "FAIL",
		strerror(status), detail[0] != '\0' ? " " : "", detail);
	if (!good)
		sFailures++;
}


static status_t
call(int fd, uint32 op, void* buffer, size_t length)
{
	if (ioctl(fd, op, buffer, length) < 0)
		return errno;
	return B_OK;
}


static void
test_device(const char* device)
{
	int fd = open(device, O_RDWR);
	if (fd < 0) {
		printf("ether: %s open FAIL (%s)\n", device, strerror(errno));
		sFailures++;
		return;
	}

	// A fresh page from mmap(): certainly user memory, never on the stack
	// of a kernel thread.
	uint8* page = (uint8*)mmap(NULL, B_PAGE_SIZE, PROT_READ | PROT_WRITE,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (page == MAP_FAILED) {
		printf("ether: mmap FAIL\n");
		sFailures++;
		close(fd);
		return;
	}

	// The address
	memset(page, 0, B_PAGE_SIZE);
	status_t status = call(fd, ETHER_GETADDR, page, 6);
	char detail[64];
	snprintf(detail, sizeof(detail), "%02x:%02x:%02x:%02x:%02x:%02x",
		page[0], page[1], page[2], page[3], page[4], page[5]);
	bool empty = true;
	for (int i = 0; i < 6; i++) {
		if (page[i] != 0)
			empty = false;
	}
	report(device, "ETHER_GETADDR", status, status == B_OK && !empty, detail);

	// The frame size
	uint32* frameSize = (uint32*)(page + 64);
	*frameSize = 0;
	status = call(fd, ETHER_GETFRAMESIZE, frameSize, sizeof(uint32));
	snprintf(detail, sizeof(detail), "%" B_PRIu32, *frameSize);
	report(device, "ETHER_GETFRAMESIZE", status,
		status == B_OK && *frameSize >= 64, detail);

	// The link state (not every driver has it)
	ether_link_state* state = (ether_link_state*)(page + 128);
	memset(state, 0, sizeof(*state));
	status = call(fd, ETHER_GET_LINK_STATE, state, sizeof(*state));
	snprintf(detail, sizeof(detail), "media 0x%" B_PRIx32 " speed %" B_PRIu64,
		state->media, state->speed);
	report(device, "ETHER_GET_LINK_STATE", status,
		status == B_OK || status == B_DEV_INVALID_IOCTL
			|| status == B_BAD_VALUE, detail);

	// A multicast address, added and removed again. A driver may not support
	// multicast; then both calls fail without touching anything.
	uint8* group = page + 256;
	const uint8 kGroup[6] = { 0x01, 0x00, 0x5e, 0x7f, 0x52, 0x35 };
	memcpy(group, kGroup, sizeof(kGroup));
	status = call(fd, ETHER_ADDMULTI, group, 6);
	bool added = status == B_OK;
	report(device, "ETHER_ADDMULTI", status, added
		|| status == B_NOT_SUPPORTED || status == B_DEV_INVALID_IOCTL
		|| status == B_ERROR);
	if (added) {
		status = call(fd, ETHER_REMMULTI, group, 6);
		report(device, "ETHER_REMMULTI", status, status == B_OK);
	}

	// A pointer to an unmapped page: the driver must return an error, not
	// stop in the debugger.
	munmap(page, B_PAGE_SIZE);
	status = call(fd, ETHER_GETADDR, page, 6);
	report(device, "ETHER_GETADDR(unmapped)", status, status != B_OK);
	status = call(fd, ETHER_GET_LINK_STATE, page, sizeof(ether_link_state));
	report(device, "ETHER_GET_LINK_STATE(unmapped)", status, status != B_OK);
	status = call(fd, ETHER_ADDMULTI, page, 6);
	report(device, "ETHER_ADDMULTI(unmapped)", status, status != B_OK);

	close(fd);
}


static int
find_devices(const char* path, int found)
{
	DIR* dir = opendir(path);
	if (dir == NULL)
		return found;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		char child[B_PATH_NAME_LENGTH];
		snprintf(child, sizeof(child), "%s/%s", path, entry->d_name);
		DIR* sub = opendir(child);
		if (sub != NULL) {
			closedir(sub);
			found = find_devices(child, found);
		} else {
			test_device(child);
			found++;
		}
	}
	closedir(dir);
	return found;
}


int
main(int argc, char** argv)
{
	int found = 0;
	if (argc > 1) {
		for (int i = 1; i < argc; i++, found++)
			test_device(argv[i]);
	} else
		found = find_devices("/dev/net", 0);

	if (found == 0) {
		printf("ether: no device FAIL\n");
		return 1;
	}
	printf("ether: %d device(s), %d failure(s)\n", found, sFailures);
	return sFailures == 0 ? 0 : 1;
}
