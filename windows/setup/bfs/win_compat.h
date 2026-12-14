/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_WIN_COMPAT_H
#define R5_WIN_COMPAT_H

/*!	Included first in every file of the Windows build of Haiku's fs_shell
	and BFS (CMakeLists.txt, -include). It gives MinGW-w64 the POSIX pieces
	those files expect and that Windows lacks, without changing a Haiku
	file (docs/design/WINDOWS-SETUP.md, section 5).

	The host side of fs_shell goes through the _kernbuild_*() calls of
	Haiku's libroot_build; win_host.cpp is that layer for Windows. "struct
	stat" is renamed to struct r5_win_stat, which has the fields fs_shell
	reads (st_blksize, a real st_ino), after the system's sys/stat.h was
	read once.
*/

#include <sys/types.h>
#include <sys/stat.h>
#include <sys/uio.h>
#include <sys/time.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <direct.h>
#include <limits.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
#include <pthread.h>


typedef uint32_t uid_t;
typedef uint32_t gid_t;

#ifndef NAME_MAX
#	define NAME_MAX	255
#endif


#ifdef __cplusplus
extern "C" {
#endif


struct r5_win_stat {
	uint32_t	st_dev;
	uint64_t	st_ino;
	uint32_t	st_mode;
	uint32_t	st_nlink;
	uint32_t	st_uid;
	uint32_t	st_gid;
	int64_t		st_size;
	int32_t		st_blksize;
	int64_t		st_blocks;
	time_t		st_atime;
	time_t		st_mtime;
	time_t		st_ctime;
};

int		r5_win_stat(const char* path, struct r5_win_stat* st);
int		r5_win_stat_path(const char* path, struct r5_win_stat* st);
int		r5_win_create_image(const char* path, int64_t size);
int		r5_win_random(void* buffer, size_t size);
ssize_t	readlink(const char* path, char* buffer, size_t size);
int		symlink(const char* target, const char* path);
int		r5_win_fstat(int fd, struct r5_win_stat* st);
int		r5_win_mkdir(const char* path, unsigned int mode);
int		r5_win_ioctl(int fd, unsigned long op, ...);
ssize_t	r5_win_readv(int fd, const struct iovec* vecs, int count);
ssize_t	r5_win_writev(int fd, const struct iovec* vecs, int count);

int		r5_win_ffs(int value);
char*	r5_win_index(const char* string, int c);
char*	r5_win_rindex(const char* string, int c);
char*	r5_win_strcasestr(const char* string, const char* searchFor);
int		r5_win_strerror_r(int error, char* buffer, size_t bufferSize);
char*	r5_win_stpcpy(char* dest, const char* source);
char*	r5_win_strtok_r(char* string, const char* separators, char** next);
void*	r5_win_memccpy(void* dest, const void* source, int c, size_t length);


#ifdef __cplusplus
}
#endif


#define stat		r5_win_stat
#define lstat(path, st)	r5_win_stat_path(path, st)
	// Windows has no symlinks here; stat() is r5_win_stat() through the
	// struct's name.
#define fstat(fd, st)	r5_win_fstat(fd, st)
#define mkdir(path, mode)	r5_win_mkdir(path, mode)
#define ioctl		r5_win_ioctl
#define readv		r5_win_readv
#define writev		r5_win_writev
#define ffs			r5_win_ffs
#define index		r5_win_index
#define rindex		r5_win_rindex
#define strcasestr	r5_win_strcasestr
#define strerror_r	r5_win_strerror_r
#define stpcpy		r5_win_stpcpy
#define strtok_r	r5_win_strtok_r
#define memccpy		r5_win_memccpy


// POSIX mode bits Windows does not have.
#ifndef S_IFLNK
#	define S_IFLNK	0120000
#endif
#ifndef S_IFSOCK
#	define S_IFSOCK	0140000
#endif
#ifndef S_ISLNK
#	define S_ISLNK(mode)	(((mode) & S_IFMT) == S_IFLNK)
#endif
#ifndef S_ISUID
#	define S_ISUID	04000
#endif
#ifndef S_ISGID
#	define S_ISGID	02000
#endif
#ifndef S_ISVTX
#	define S_ISVTX	01000
#endif
#ifndef S_IRWXG
#	define S_IRWXG	00070
#endif
#ifndef S_IRGRP
#	define S_IRGRP	00040
#endif
#ifndef S_IWGRP
#	define S_IWGRP	00020
#endif
#ifndef S_IXGRP
#	define S_IXGRP	00010
#endif
#ifndef S_IRWXO
#	define S_IRWXO	00007
#endif
#ifndef S_IROTH
#	define S_IROTH	00004
#endif
#ifndef S_IWOTH
#	define S_IWOTH	00002
#endif
#ifndef S_IXOTH
#	define S_IXOTH	00001
#endif

#ifndef O_NOCTTY
#	define O_NOCTTY	0x40000000
		// BeOSBuildCompatibility.h uses it for O_NOTRAVERSE;
		// win_host.cpp clears it before Windows sees the flags.
#endif
#ifndef O_NONBLOCK
#	define O_NONBLOCK	0x20000000
		// Also cleared by win_host.cpp.
#endif

#ifndef ENOTSUP
#	define ENOTSUP	ENOSYS
#endif


#endif	// R5_WIN_COMPAT_H
