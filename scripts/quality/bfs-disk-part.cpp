/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Makes an image file look like a disk to bfs_shell, for
	run_bfs_part_of_disk() in host-tests.py (#6234): with R5_DISK_SIZE in the
	environment its size only comes from an ioctl(), and its stat data has none.
*/


#include <errno.h>
#include <linux/fs.h>
#include <stdarg.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <unistd.h>

#include "fssh_stat.h"


extern "C" int
ioctl(int fd, unsigned long op, ...) noexcept
{
	va_list list;
	va_start(list, op);
	void* argument = va_arg(list, void*);
	va_end(list);

	const char* size = getenv("R5_DISK_SIZE");
	if (op == BLKGETSIZE64 && size != NULL) {
		*(unsigned long long*)argument = strtoull(size, NULL, 10);
		return 0;
	}
	return syscall(SYS_ioctl, fd, op, argument);
}


// FSShell::unrestricted_stat(const char*, fssh_stat*)
extern "C" int __real__ZN7FSShell17unrestricted_statEPKcP9fssh_stat(
	const char* path, struct fssh_stat* st);


extern "C" int
__wrap__ZN7FSShell17unrestricted_statEPKcP9fssh_stat(const char* path,
	struct fssh_stat* st)
{
	int result = __real__ZN7FSShell17unrestricted_statEPKcP9fssh_stat(path, st);
	if (result == 0 && getenv("R5_DISK_SIZE") != NULL) {
		st->fssh_st_mode = (st->fssh_st_mode & ~FSSH_S_IFMT) | FSSH_S_IFBLK;
		st->fssh_st_size = 0;
	}
	return result;
}
