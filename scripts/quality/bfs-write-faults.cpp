/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A disk that refuses writes, for the BFS test of host-tests.py.

	The linker sends the writes of bfs_shell through the functions here
	(--wrap). The environment variable R5_WRITE_FAULTS names a file. While that
	file exists, writes that touch the bytes it names fail:

		error <first> <last>	the write fails, nothing is written
		short <first> <last>	only the start is written

	R5_WRITE_RECORD names a file, too. While it exists, every write that worked is
	added to it: the position, the number of bytes (64 bit each), and the bytes.
*/


#include "compatibility.h"

#include "fssh_errno.h"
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


enum fault {
	NO_FAULT,
	WRITE_ERROR,
	SHORT_WRITE
};


static fault
fault_for(fssh_off_t pos, fssh_size_t size)
{
	const char* path = getenv("R5_WRITE_FAULTS");
	if (path == NULL)
		return NO_FAULT;
	FILE* file = fopen(path, "r");
	if (file == NULL)
		return NO_FAULT;

	char kind[16];
	long long first;
	long long last;
	int fields = fscanf(file, "%15s %lld %lld", kind, &first, &last);
	fclose(file);

	if (fields != 3 || pos > last || pos + (fssh_off_t)size <= first)
		return NO_FAULT;
	return strcmp(kind, "short") == 0 ? SHORT_WRITE : WRITE_ERROR;
}


static fssh_ssize_t
record(fssh_off_t pos, const struct fssh_iovec* vecs, int count,
	fssh_ssize_t written)
{
	const char* path = getenv("R5_WRITE_RECORD");
	FILE* file = path != NULL && written > 0 ? fopen(path, "r+b") : NULL;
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


extern "C" fssh_ssize_t
__wrap_fssh_write_pos(int fd, fssh_off_t pos, const void* buffer,
	fssh_size_t count)
{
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
