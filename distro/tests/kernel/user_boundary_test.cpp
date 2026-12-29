/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The kernel/user boundary audit of December 2026
 * (docs/reviews/AUDIT-KERNEL-USER-BOUNDARY-2026-12.md): calls the paths
 * that were fixed with an address that is not the program's, and with a
 * normal buffer, and checks the answers.
 *
 * The bad address is non-canonical on x86_64 (between the user and the
 * kernel half). Before the fixes a copy to it stopped the machine with a
 * general protection fault; after them the call answers B_BAD_ADDRESS
 * before anything is copied. No kernel memory is written either way.
 *
 * Usage: user_boundary_test [fat <file on a FAT volume>]
 *        user_boundary_test gp
 * Run it once as a standard account and once as root. Each line of output
 * starts with "boundary:". A part whose device is missing (no AMD GPU in
 * QEMU, no FAT volume given) says "skip". Exit 0 when nothing failed.
 *
 * "gp" checks the x86_64 general protection fix: Haiku drivers that copy
 * to their ioctl buffer without a range check (terminal, accelerants),
 * with the same address. Without that fix each call stops the machine, so
 * run it last.
 */


#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <termios.h>
#include <unistd.h>

#include <Drivers.h>
#include <OS.h>
#include <graphic_driver.h>

#include <arp_control.h>
#include <r5_gpu.h>
#include <r5_gpu_node.h>


extern "C" status_t _kern_generic_syscall(const char* subsystem,
	uint32 function, void* buffer, size_t bufferSize);


// x86_64: above USER_TOP and below KERNEL_BASE.
static void* const kBadAddress = (void*)(addr_t)0x0000900000000000ull;

// src/add-ons/kernel/file_systems/fat/dosfs.h
static const uint32 kFatDumpDir = B_DEVICE_OP_CODES_END + 1;
static const uint32 kFatGetLongName = B_DEVICE_OP_CODES_END + 2;

static int sFailures = 0;
static bool sRoot = false;


static void
check(const char* what, status_t got, status_t want)
{
	bool good = got == want;
	printf("boundary: %s %s (%s, want %s)\n", what, good ? "ok" : "FAIL",
		strerror(got), strerror(want));
	if (!good)
		sFailures++;
}


static void
check_either(const char* what, status_t got, status_t want1, status_t want2)
{
	check(what, got, got == want2 ? want2 : want1);
}


static void
skip(const char* what, const char* why)
{
	printf("boundary: %s skip (%s)\n", what, why);
}


static status_t
call(int fd, uint32 op, void* buffer, size_t length)
{
	if (ioctl(fd, op, buffer, length) < 0)
		return errno;
	return B_OK;
}


// K4, K8: the ARP generic syscall.
static void
test_arp()
{
	arp_control control;
	memset(&control, 0, sizeof(control));

	check("K4 arp get entries, bad buffer",
		_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRIES, kBadAddress,
			sizeof(control)), B_BAD_ADDRESS);
	check("K4 arp get entry, bad buffer",
		_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRY, kBadAddress,
			sizeof(control)), B_BAD_ADDRESS);

	// Reading stays open to everyone: the first entry or "none".
	check_either("K4 arp get entries, own buffer",
		_kern_generic_syscall(ARP_SYSCALLS, ARP_GET_ENTRIES, &control,
			sizeof(control)), B_OK, B_ENTRY_NOT_FOUND);

	if (sRoot) {
		skip("K8 arp changes", "root may change the table");
		return;
	}
	memset(&control, 0, sizeof(control));
	control.address = htonl(0x0a0000fe);
	check("K8 arp set entry", _kern_generic_syscall(ARP_SYSCALLS,
		ARP_SET_ENTRY, &control, sizeof(control)), B_NOT_ALLOWED);
	check("K8 arp delete entry", _kern_generic_syscall(ARP_SYSCALLS,
		ARP_DELETE_ENTRY, &control, sizeof(control)), B_NOT_ALLOWED);
	check("K8 arp flush", _kern_generic_syscall(ARP_SYSCALLS,
		ARP_FLUSH_ENTRIES, &control, sizeof(control)), B_NOT_ALLOWED);
	control.flags = 1;
	check("K8 arp ignore replies", _kern_generic_syscall(ARP_SYSCALLS,
		ARP_IGNORE_REPLIES, &control, sizeof(control)), B_NOT_ALLOWED);
}


// K1, K10: the R5 GPU render node of any vendor, by the rule every R5 GPU
// program uses (r5_gpu_node.h). The syncobj calls and the open limit are
// the common calls of the GPU core.
static void
test_gpu()
{
	char path[B_PATH_NAME_LENGTH];
	int fd = -1;
	if (r5_gpu_render_node(path, sizeof(path), NULL, 0) == 0)
		fd = open(path, O_RDWR);
	if (fd < 0) {
		skip("K1 gpu", "no render node");
		return;
	}

	r5_gpu_syncobj sync;
	memset(&sync, 0, sizeof(sync));
	sync.size = sizeof(sync);
	sync.version = 1;
	status_t status = call(fd, R5_GPU_SYNCOBJ_CREATE, &sync, sizeof(sync));
	if (status != B_OK) {
		skip("K1 gpu", strerror(status));
	} else {
		uint32 handle = sync.handle;
		uint64 point = 0;
		r5_gpu_syncobj_batch batch;
		memset(&batch, 0, sizeof(batch));
		batch.size = sizeof(batch);
		batch.version = 1;
		batch.op = R5_GPU_SYNCOBJ_OP_QUERY;
		batch.count = 1;
		batch.handles = (uint64)(addr_t)&handle;
		batch.points = (uint64)(addr_t)kBadAddress;
		check("K1 gpu syncobj query, bad points", call(fd,
			R5_GPU_SYNCOBJ_BATCH, &batch, sizeof(batch)), B_BAD_ADDRESS);
		batch.points = (uint64)(addr_t)&point;
		check("K1 gpu syncobj query, own points", call(fd,
			R5_GPU_SYNCOBJ_BATCH, &batch, sizeof(batch)), B_OK);
	}

	// K10: the 17th file of one program of an account other than root.
	if (sRoot) {
		skip("K10 gpu open limit", "root has none");
	} else {
		int fds[32];
		int opened = 0;
		status_t last = B_OK;
		// fd itself is the first one.
		while (opened < 31) {
			int more = open(path, O_RDWR);
			if (more < 0) {
				last = errno;
				break;
			}
			fds[opened++] = more;
		}
		check("K10 gpu open limit (16 per program)",
			opened == 15 ? last : B_ERROR, B_NO_MORE_FDS);
		for (int i = 0; i < opened; i++)
			close(fds[i]);
	}
	close(fd);
}


// K6: the radeon_hd accelerant device.
static void
test_radeon_accelerant()
{
	DIR* dir = opendir("/dev/graphics");
	if (dir == NULL) {
		skip("K6 radeon_hd", "no /dev/graphics");
		return;
	}
	bool found = false;
	while (dirent* entry = readdir(dir)) {
		if (strncmp(entry->d_name, "radeon_hd", 9) != 0)
			continue;
		char path[B_PATH_NAME_LENGTH];
		snprintf(path, sizeof(path), "/dev/graphics/%s", entry->d_name);
		int fd = open(path, O_RDWR);
		if (fd < 0) {
			skip("K6 radeon_hd", strerror(errno));
			found = true;
			break;
		}
		check("K6 radeon_hd signature, bad buffer", call(fd,
			B_GET_ACCELERANT_SIGNATURE, kBadAddress, 64), B_BAD_ADDRESS);
		char signature[B_FILE_NAME_LENGTH];
		check("K6 radeon_hd signature, own buffer", call(fd,
			B_GET_ACCELERANT_SIGNATURE, signature, sizeof(signature)), B_OK);
		close(fd);
		found = true;
		break;
	}
	closedir(dir);
	if (!found)
		skip("K6 radeon_hd", "no radeon_hd device");
}


// K7: a seat device the caller owns cannot be opened to others.
static void
test_seat()
{
	if (sRoot) {
		skip("K7 seat chmod", "root may chmod");
		return;
	}
	const char* dirs[] = { "/dev/graphics", "/dev/joystick", "/dev/ports" };
	for (size_t d = 0; d < sizeof(dirs) / sizeof(dirs[0]); d++) {
		DIR* dir = opendir(dirs[d]);
		if (dir == NULL)
			continue;
		while (dirent* entry = readdir(dir)) {
			if (entry->d_name[0] == '.')
				continue;
			char path[B_PATH_NAME_LENGTH];
			snprintf(path, sizeof(path), "%s/%s", dirs[d], entry->d_name);
			struct stat st;
			if (stat(path, &st) != 0 || !S_ISCHR(st.st_mode)
				|| st.st_uid != geteuid())
				continue;
			closedir(dir);
			status_t status = chmod(path, 0666) == 0 ? B_OK : errno;
			if (status == B_OK)
				chmod(path, st.st_mode & 07777);
			check("K7 seat chmod 666 by its owner", status, B_NOT_ALLOWED);
			return;
		}
		closedir(dir);
	}
	skip("K7 seat chmod", "no seat device owned by this account");
}


// K5: the FAT ioctls, on a file the caller names.
static void
test_fat(const char* path)
{
	if (path == NULL) {
		skip("K5 fat", "no FAT file given");
		return;
	}
	int fd = open(path, O_RDONLY);
	if (fd < 0) {
		skip("K5 fat", strerror(errno));
		return;
	}
	check("K5 fat long name, bad buffer", call(fd, kFatGetLongName,
		kBadAddress, 512), B_BAD_ADDRESS);
	uint16 name[256];
	memset(name, 0, sizeof(name));
	const char* leaf = strrchr(path, '/');
	strlcpy((char*)name, leaf != NULL ? leaf + 1 : path, sizeof(name));
	check("K5 fat long name, own buffer", call(fd, kFatGetLongName, name,
		sizeof(name)), B_OK);

	size_t count = 0;
	if (sRoot) {
		check("K5 fat dump dir as root, bad buffer", call(fd, kFatDumpDir,
			kBadAddress, sizeof(count)), B_BAD_ADDRESS);
	} else {
		check("K5 fat dump dir as a standard account", call(fd, kFatDumpDir,
			&count, sizeof(count)), B_NOT_ALLOWED);
	}
	close(fd);
}


// The #GP fix (descriptors.cpp, x86_64): a driver that copies to or from
// the ioctl buffer without a range check, given a non-canonical address,
// must answer B_BAD_ADDRESS. _user_ioctl() lets such an address through
// (it only refuses the kernel half). Before the fix each call below
// stopped the machine.
static int
test_gp()
{
	int fd = open("/dev/tty", O_RDWR);
	if (fd < 0) {
		skip("gp tty", "no controlling terminal; run it in Terminal");
	} else {
		printf("boundary: gp calls with a non-canonical buffer...\n");
		fflush(stdout);
		// Kernel writes to the buffer.
		check("gp tty TCGETA, bad buffer", call(fd, TCGETA, kBadAddress,
			sizeof(struct termios)), B_BAD_ADDRESS);
		// Kernel reads from the buffer.
		check("gp tty TCSETA, bad buffer", call(fd, TCSETA, kBadAddress,
			sizeof(struct termios)), B_BAD_ADDRESS);
		// The copy starts in user memory and runs into the non-canonical
		// half: the 2 MB hole below it gives a page fault first.
		check("gp tty TCGETA, buffer at USER_TOP", call(fd, TCGETA,
			(void*)(addr_t)(0x800000000000ull - 0x200000ull - 8),
			sizeof(struct termios)), B_BAD_ADDRESS);
		close(fd);
	}

	// Any accelerant device (vesa, framebuffer, radeon_hd) the seat user
	// may open: the Haiku drivers copy the signature unchecked.
	DIR* dir = opendir("/dev/graphics");
	if (dir != NULL) {
		while (dirent* entry = readdir(dir)) {
			if (entry->d_name[0] == '.')
				continue;
			char path[B_PATH_NAME_LENGTH];
			snprintf(path, sizeof(path), "/dev/graphics/%s", entry->d_name);
			int device = open(path, O_RDWR);
			if (device < 0)
				continue;
			check("gp graphics signature, bad buffer", call(device,
				B_GET_ACCELERANT_SIGNATURE, kBadAddress, 64), B_BAD_ADDRESS);
			close(device);
			break;
		}
		closedir(dir);
	}

	printf("boundary: gp %s, %d failed (the machine is still running)\n",
		sFailures == 0 ? "PASS" : "FAIL", sFailures);
	return sFailures == 0 ? 0 : 1;
}


int
main(int argc, char** argv)
{
	sRoot = geteuid() == 0;
	printf("boundary: running as uid %d\n", (int)geteuid());

	const char* fatFile = NULL;
	if (argc == 2 && strcmp(argv[1], "gp") == 0)
		return test_gp();
	if (argc == 3 && strcmp(argv[1], "fat") == 0)
		fatFile = argv[2];
	else if (argc != 1) {
		fprintf(stderr, "usage: %s [fat <file on a FAT volume> | gp]\n",
			argv[0]);
		return 2;
	}

	test_arp();
	test_gpu();
	test_radeon_accelerant();
	test_seat();
	test_fat(fatFile);

	printf("boundary: %s, %d failed\n", sFailures == 0 ? "PASS" : "FAIL",
		sFailures);
	return sFailures == 0 ? 0 : 1;
}
