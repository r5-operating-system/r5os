/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A disk that refuses writes, for the BFS test of host-tests.py.

	The linker sends the writes of bfs_shell through the functions here
	(--wrap). The environment variable R5_WRITE_FAULTS names a file. While that
	file exists, writes that touch the bytes it names fail:

		error <first> <last>	the write fails, nothing is written
		error:<n> <first> <last>	only the write number <n>, counted from 1
		short <first> <last>	only the start is written

		flush-error 0 0		the drive cannot write its cache
		flush-unknown 0 0	the drive does not know that command
		flush-timeout 0 0	the drive does not answer in time
		flush-once 0 0		the drive is busy the first time
		flush-reset 0 0		the drive is not ready the first time: it was reset

	A flush or a write while the block cache of the kernel holds one of the locks
	that it has for all volumes ends the program: every volume would wait.

	The same for the journal of a volume, when the block allocator is locked and
	the journal was not: everybody else takes them the other way round.

	R5_WRITE_RECORD names a file, too. While it exists, every write that worked is
	added to it: the position, the number of bytes (64 bit each), and the bytes.
	Position -1 with 0 bytes is a flush of the drive's cache that worked.
*/


#include "compatibility.h"

#include "fssh_drivers.h"
#include "fssh_errno.h"
#include "fssh_lock.h"
#include "fssh_uio.h"
#include "fssh_unistd.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>


extern "C" fssh_ssize_t __real_fssh_write_pos(int fd, fssh_off_t pos,
	const void* buffer, fssh_size_t count);
extern "C" fssh_ssize_t __real_fssh_writev_pos(int fd, fssh_off_t pos,
	const struct fssh_iovec* vecs, int count);
extern "C" int __real_fssh_ioctl(int fd, unsigned long op, ...);


// from kernel_block_cache.h, only in the bfs_shell that has that block cache
extern "C" __attribute__((weak)) int r5_held_mutexes;


static void
check_locks(const char* what)
{
	if (&r5_held_mutexes != NULL && r5_held_mutexes != 0) {
		fprintf(stderr, "runtime error: %s with a lock of all volumes held\n",
			what);
		abort();
	}
}


extern "C" void __real_fssh_recursive_lock_init(fssh_recursive_lock* lock,
	const char* name);
extern "C" fssh_status_t __real_fssh_recursive_lock_lock(
	fssh_recursive_lock* lock);

// of the volume that is mounted: there is only one
static fssh_recursive_lock* sAllocatorLock;
static fssh_recursive_lock* sJournalLock;


extern "C" void
__wrap_fssh_recursive_lock_init(fssh_recursive_lock* lock, const char* name)
{
	if (strcmp(name, "bfs allocator") == 0)
		sAllocatorLock = lock;
	else if (strcmp(name, "bfs journal") == 0)
		sJournalLock = lock;
	__real_fssh_recursive_lock_init(lock, name);
}


extern "C" fssh_status_t
__wrap_fssh_recursive_lock_lock(fssh_recursive_lock* lock)
{
	if (lock == sJournalLock && fssh_recursive_lock_get_recursion(lock) <= 0
		&& sAllocatorLock != NULL
		&& fssh_recursive_lock_get_recursion(sAllocatorLock) > 0) {
		fprintf(stderr, "runtime error: the journal is locked after the block "
			"allocator\n");
		abort();
	}
	return __real_fssh_recursive_lock_lock(lock);
}


enum fault {
	NO_FAULT,
	WRITE_ERROR,
	SHORT_WRITE
};


static bool
read_faults(char (&kind)[16], long long& first, long long& last)
{
	const char* path = getenv("R5_WRITE_FAULTS");
	FILE* file = path != NULL ? fopen(path, "r") : NULL;
	if (file == NULL)
		return false;

	int fields = fscanf(file, "%15s %lld %lld", kind, &first, &last);
	fclose(file);
	return fields == 3;
}


static fault
fault_for(fssh_off_t pos, fssh_size_t size)
{
	char kind[16];
	long long first;
	long long last;
	if (!read_faults(kind, first, last) || strncmp(kind, "flush", 5) == 0
		|| pos > last || pos + (fssh_off_t)size <= first) {
		return NO_FAULT;
	}
	if (strncmp(kind, "error:", 6) == 0) {
		static int sCount;
		return ++sCount == atoi(kind + 6) ? WRITE_ERROR : NO_FAULT;
	}
	return strcmp(kind, "short") == 0 ? SHORT_WRITE : WRITE_ERROR;
}


static fssh_ssize_t
record(fssh_off_t pos, const struct fssh_iovec* vecs, int count,
	fssh_ssize_t written)
{
	const char* path = getenv("R5_WRITE_RECORD");
	FILE* file = path != NULL && written >= 0 ? fopen(path, "r+b") : NULL;
	if (file == NULL)
		return written;

	fseek(file, 0, SEEK_END);
	const long long head[2] = {pos, written};
	fwrite(head, sizeof(head), 1, file);
	fssh_size_t left = written;
	for (int i = 0; i < count && left > 0; i++) {
		fssh_size_t bytes = left < vecs[i].iov_len ? left : vecs[i].iov_len;
		fwrite(vecs[i].iov_base, 1, bytes, file);
		left -= bytes;
	}
	fclose(file);
	return written;
}


extern "C" int
__wrap_fssh_ioctl(int fd, unsigned long op, void* argument)
{
	if (op != FSSH_B_FLUSH_DRIVE_CACHE)
		return __real_fssh_ioctl(fd, op, argument);

	check_locks("a flush of the drive");
	char kind[16];
	long long first;
	long long last;
	if (read_faults(kind, first, last) && strncmp(kind, "flush", 5) == 0) {
		errno = FSSH_ENOTTY;
		if (strcmp(kind, "flush-error") == 0)
			errno = FSSH_B_IO_ERROR;
		else if (strcmp(kind, "flush-timeout") == 0)
			errno = FSSH_B_DEV_TIMEOUT;
		else if (strcmp(kind, "flush-once") == 0
			|| strcmp(kind, "flush-reset") == 0) {
			errno = strcmp(kind, "flush-once") == 0
				? FSSH_B_BUSY : FSSH_B_DEV_NOT_READY;
			const char* path = getenv("R5_WRITE_FAULTS");
			if (path != NULL)
				unlink(path);
		}
		return -1;
	}
	record(-1, NULL, 0, 0);
	return 0;
}


extern "C" fssh_ssize_t
__wrap_fssh_write_pos(int fd, fssh_off_t pos, const void* buffer,
	fssh_size_t count)
{
	check_locks("a write");
	switch (fault_for(pos, count)) {
		case NO_FAULT:
			break;
		case WRITE_ERROR:
			errno = EIO;
			return -1;
		case SHORT_WRITE:
			count /= 2;
			break;
	}
	fssh_iovec vec = {const_cast<void*>(buffer), count};
	return record(pos, &vec, 1, __real_fssh_write_pos(fd, pos, buffer, count));
}


extern "C" fssh_ssize_t
__wrap_fssh_writev_pos(int fd, fssh_off_t pos, const struct fssh_iovec* vecs,
	int count)
{
	check_locks("a write");
	fssh_size_t size = 0;
	for (int i = 0; i < count; i++)
		size += vecs[i].iov_len;

	switch (fault_for(pos, size)) {
		case NO_FAULT:
			break;
		case WRITE_ERROR:
			errno = EIO;
			return -1;
		case SHORT_WRITE:
		{
			fssh_iovec half = vecs[0];
			half.iov_len /= 2;
			return record(pos, &half, 1,
				__real_fssh_writev_pos(fd, pos, &half, 1));
		}
	}
	return record(pos, vecs, count,
		__real_fssh_writev_pos(fd, pos, vecs, count));
}
