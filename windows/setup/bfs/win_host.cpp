/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The host layer of Haiku's fs_shell on Windows: what libroot_build gives
	fs_shell on Linux (src/build/libroot), done with the Windows API. Only
	what fs_shell, the BFS add-on and command_cp call is here.

	Files are opened in binary mode. Reads and writes at a position use the
	file's handle with an OVERLAPPED offset. Unlike pread() and pwrite() this
	does move the file position of such a handle; nothing here mixes the two
	kinds on one FD, and a disk's position is set again after each call. A
	file's identity
	(st_dev, st_ino) is the volume serial number and the file index, which
	fs_shell's file restrictions (partition_support.cpp) compare.

	Errors are returned as Haiku error codes (fssh_errors.h), as
	libroot_build does.
*/


#include <windows.h>
#include <bcrypt.h>

#include "SystemLibrary.h"
#include "win_compat.h"
#include "win_disk.h"

#include <dirent.h>
#include <fnmatch.h>
#include <stdarg.h>

#include "fssh_errors.h"


#undef stat
	// The system's struct stat is not used here; r5_win_stat is.


static int
to_haiku_error(int error)
{
	switch (error) {
		case 0:
			return FSSH_B_OK;
		case ENOENT:
			return FSSH_B_ENTRY_NOT_FOUND;
		case EACCES:
		case EPERM:
			return FSSH_B_PERMISSION_DENIED;
		case EEXIST:
			return FSSH_B_FILE_EXISTS;
		case ENOSPC:
			return FSSH_B_DEVICE_FULL;
		case EINVAL:
			return FSSH_B_BAD_VALUE;
		case ENOMEM:
			return FSSH_B_NO_MEMORY;
		case EBADF:
			return FSSH_B_FILE_ERROR;
		case ENOTDIR:
			return FSSH_B_NOT_A_DIRECTORY;
		case EISDIR:
			return FSSH_B_IS_A_DIRECTORY;
		case EBUSY:
			return FSSH_B_BUSY;
		case ENOSYS:
			return FSSH_B_NOT_SUPPORTED;
		default:
			return FSSH_B_ERROR;
	}
}


static int
win32_to_errno(DWORD error)
{
	switch (error) {
		case ERROR_FILE_NOT_FOUND:
		case ERROR_PATH_NOT_FOUND:
			return ENOENT;
		case ERROR_ACCESS_DENIED:
		case ERROR_WRITE_PROTECT:
			return EACCES;
		case ERROR_DISK_FULL:
		case ERROR_HANDLE_DISK_FULL:
			return ENOSPC;
		case ERROR_INVALID_PARAMETER:
			return EINVAL;
		case ERROR_NOT_ENOUGH_MEMORY:
		case ERROR_OUTOFMEMORY:
			return ENOMEM;
		case ERROR_INVALID_HANDLE:
			return EBADF;
		default:
			return EIO;
	}
}


static time_t
to_time_t(const FILETIME& fileTime)
{
	ULARGE_INTEGER value;
	value.LowPart = fileTime.dwLowDateTime;
	value.HighPart = fileTime.dwHighDateTime;
	// 100 ns steps since 1601 to seconds since 1970.
	return (time_t)(value.QuadPart / 10000000ULL - 11644473600ULL);
}


static int
fill_stat(HANDLE handle, struct r5_win_stat* st)
{
	BY_HANDLE_FILE_INFORMATION info;
	if (!GetFileInformationByHandle(handle, &info)) {
		errno = win32_to_errno(GetLastError());
		return -1;
	}

	memset(st, 0, sizeof(*st));
	st->st_dev = info.dwVolumeSerialNumber;
	st->st_ino = ((uint64_t)info.nFileIndexHigh << 32) | info.nFileIndexLow;
	if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0)
		st->st_mode = S_IFDIR | 0755;
	else
		st->st_mode = S_IFREG | 0644;
	if ((info.dwFileAttributes & FILE_ATTRIBUTE_READONLY) != 0)
		st->st_mode &= ~0222;
	st->st_nlink = info.nNumberOfLinks;
	st->st_size = ((int64_t)info.nFileSizeHigh << 32) | info.nFileSizeLow;
	st->st_blksize = 4096;
	st->st_blocks = (st->st_size + 511) / 512;
	st->st_atime = to_time_t(info.ftLastAccessTime);
	st->st_mtime = to_time_t(info.ftLastWriteTime);
	st->st_ctime = to_time_t(info.ftCreationTime);
	return 0;
}


extern "C" {


// #pragma mark - stat, mkdir, ioctl


int
r5_win_stat_path(const char* path, struct r5_win_stat* st)
{
	if (r5_disk_is_path(path))
		return r5_disk_stat_path(path, st);

	HANDLE handle = CreateFileA(path, 0,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, NULL);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = win32_to_errno(GetLastError());
		return -1;
	}

	int result = fill_stat(handle, st);
	CloseHandle(handle);
	return result;
}


int
r5_win_stat(const char* path, struct r5_win_stat* st)
{
	return r5_win_stat_path(path, st);
}


/*!	Makes \a path a file of \a size bytes, sparse where Windows can, so a
	test image takes only the room its data needs.
*/
int
r5_win_create_image(const char* path, int64_t size)
{
	HANDLE handle = CreateFileA(path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (handle == INVALID_HANDLE_VALUE)
		return -1;

	DWORD returned = 0;
	DeviceIoControl(handle, FSCTL_SET_SPARSE, NULL, 0, NULL, 0, &returned,
		NULL);

	LARGE_INTEGER end;
	end.QuadPart = size;
	BOOL ok = SetFilePointerEx(handle, end, NULL, FILE_BEGIN)
		&& SetEndOfFile(handle);
	CloseHandle(handle);
	return ok ? 0 : -1;
}


/*!	\a size random bytes from Windows' system generator (a password's
	salt).
*/
int
r5_win_random(void* buffer, size_t size)
{
	return R5_SYSTEM_CALL("bcrypt.dll", BCryptGenRandom)(NULL, (PUCHAR)buffer, (ULONG)size,
		BCRYPT_USE_SYSTEM_PREFERRED_RNG) == 0 ? 0 : -1;
}


int
r5_win_fstat(int fd, struct r5_win_stat* st)
{
	if (r5_disk_is_fd(fd))
		return r5_disk_fstat(fd, st);

	HANDLE handle = (HANDLE)_get_osfhandle(fd);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = EBADF;
		return -1;
	}

	return fill_stat(handle, st);
}


int
r5_win_mkdir(const char* path, unsigned int mode)
{
	(void)mode;
	return _mkdir(path);
}


int
r5_win_ioctl(int fd, unsigned long op, ...)
{
	(void)fd;
	(void)op;
	errno = ENOTTY;
	return -1;
}


// #pragma mark - positional and vector I/O


ssize_t
read_pos(int fd, off_t pos, void* buffer, size_t count)
{
	if (pos < 0 || (ssize_t)count < 0) {
		errno = EINVAL;
		return -1;
	}
	if (r5_disk_is_fd(fd))
		return r5_disk_io(fd, pos, buffer, count, false);

	HANDLE handle = (HANDLE)_get_osfhandle(fd);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = EBADF;
		return -1;
	}

	size_t done = 0;
	while (done < count) {
		OVERLAPPED overlapped = {};
		uint64_t offset = (uint64_t)pos + done;
		overlapped.Offset = (DWORD)offset;
		overlapped.OffsetHigh = (DWORD)(offset >> 32);
		DWORD chunk = (DWORD)((count - done) > 0x40000000
			? 0x40000000 : (count - done));
		DWORD bytesRead = 0;
		if (!ReadFile(handle, (char*)buffer + done, chunk, &bytesRead,
				&overlapped)) {
			DWORD error = GetLastError();
			if (error == ERROR_HANDLE_EOF)
				break;
			errno = win32_to_errno(error);
			return done > 0 ? (ssize_t)done : -1;
		}
		if (bytesRead == 0)
			break;
		done += bytesRead;
	}

	return (ssize_t)done;
}


ssize_t
write_pos(int fd, off_t pos, const void* buffer, size_t count)
{
	if (pos < 0 || (ssize_t)count < 0) {
		errno = EINVAL;
		return -1;
	}
	if (r5_disk_is_fd(fd))
		return r5_disk_io(fd, pos, (void*)buffer, count, true);

	HANDLE handle = (HANDLE)_get_osfhandle(fd);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = EBADF;
		return -1;
	}

	size_t done = 0;
	while (done < count) {
		OVERLAPPED overlapped = {};
		uint64_t offset = (uint64_t)pos + done;
		overlapped.Offset = (DWORD)offset;
		overlapped.OffsetHigh = (DWORD)(offset >> 32);
		DWORD chunk = (DWORD)((count - done) > 0x40000000
			? 0x40000000 : (count - done));
		DWORD written = 0;
		if (!WriteFile(handle, (const char*)buffer + done, chunk, &written,
				&overlapped)) {
			errno = win32_to_errno(GetLastError());
			return done > 0 ? (ssize_t)done : -1;
		}
		if (written == 0)
			break;
		done += written;
	}

	return (ssize_t)done;
}


ssize_t
readv_pos(int fd, off_t pos, const struct iovec* vecs, size_t count)
{
	ssize_t total = 0;
	for (size_t i = 0; i < count; i++) {
		ssize_t bytesRead = read_pos(fd, pos + total, vecs[i].iov_base,
			vecs[i].iov_len);
		if (bytesRead < 0)
			return total > 0 ? total : -1;
		total += bytesRead;
		if ((size_t)bytesRead < vecs[i].iov_len)
			break;
	}

	return total;
}


ssize_t
writev_pos(int fd, off_t pos, const struct iovec* vecs, size_t count)
{
	ssize_t total = 0;
	for (size_t i = 0; i < count; i++) {
		ssize_t written = write_pos(fd, pos + total, vecs[i].iov_base,
			vecs[i].iov_len);
		if (written < 0)
			return total > 0 ? total : -1;
		total += written;
		if ((size_t)written < vecs[i].iov_len)
			break;
	}

	return total;
}


ssize_t
r5_win_readv(int fd, const struct iovec* vecs, int count)
{
	if (r5_disk_is_fd(fd)) {
		off_t current = _lseeki64(fd, 0, SEEK_CUR);
		ssize_t result = readv_pos(fd, current, vecs, (size_t)count);
		if (result > 0)
			_lseeki64(fd, current + result, SEEK_SET);
		return result;
	}

	ssize_t total = 0;
	for (int i = 0; i < count; i++) {
		int bytesRead = _read(fd, vecs[i].iov_base,
			(unsigned int)vecs[i].iov_len);
		if (bytesRead < 0)
			return total > 0 ? total : -1;
		total += bytesRead;
		if ((size_t)bytesRead < vecs[i].iov_len)
			break;
	}

	return total;
}


ssize_t
r5_win_writev(int fd, const struct iovec* vecs, int count)
{
	if (r5_disk_is_fd(fd)) {
		off_t current = _lseeki64(fd, 0, SEEK_CUR);
		ssize_t result = writev_pos(fd, current, vecs, (size_t)count);
		if (result > 0)
			_lseeki64(fd, current + result, SEEK_SET);
		return result;
	}

	ssize_t total = 0;
	for (int i = 0; i < count; i++) {
		int written = _write(fd, vecs[i].iov_base,
			(unsigned int)vecs[i].iov_len);
		if (written < 0)
			return total > 0 ? total : -1;
		total += written;
		if ((size_t)written < vecs[i].iov_len)
			break;
	}

	return total;
}


// #pragma mark - libroot_build's _kernbuild_*() calls


int
_kernbuild_open(int fd, const char* path, int openMode, int perms)
{
	if (fd >= 0 && path != NULL && path[0] != '/' && path[0] != '\\'
		&& !(path[0] != '\0' && path[1] == ':')) {
		// Relative to a directory FD: fs_shell does not do this for host
		// files.
		return FSSH_B_NOT_SUPPORTED;
	}

	// O_NOCTTY stands for O_NOTRAVERSE (win_compat.h); Windows has no
	// symlinks for this layer to care about. O_NONBLOCK means nothing for
	// files. Both are bits _open() does not know.
	openMode &= ~(O_NOCTTY | O_NONBLOCK);

	if (r5_disk_is_path(path)) {
		// A physical disk: only through its window (win_disk.cpp).
		int diskFD = r5_disk_open(path, openMode);
		return diskFD < 0 ? to_haiku_error(errno) : diskFD;
	}

	int newFD = _open(path, openMode | O_BINARY | O_NOINHERIT,
		perms & (_S_IREAD | _S_IWRITE));
	if (newFD < 0)
		return to_haiku_error(errno);

	return newFD;
}


ssize_t
_kernbuild_read(int fd, off_t pos, void* buffer, size_t bufferSize)
{
	if (pos < 0 && r5_disk_is_fd(fd)) {
		off_t current = _lseeki64(fd, 0, SEEK_CUR);
		ssize_t result = r5_disk_io(fd, current, buffer, bufferSize, false);
		if (result > 0)
			_lseeki64(fd, current + result, SEEK_SET);
		return result < 0 ? to_haiku_error(errno) : result;
	}

	ssize_t result;
	if (pos < 0)
		result = _read(fd, buffer, (unsigned int)bufferSize);
	else
		result = read_pos(fd, pos, buffer, bufferSize);

	return result < 0 ? to_haiku_error(errno) : result;
}


ssize_t
_kernbuild_write(int fd, off_t pos, const void* buffer, size_t bufferSize)
{
	if (pos < 0 && r5_disk_is_fd(fd)) {
		off_t current = _lseeki64(fd, 0, SEEK_CUR);
		ssize_t result = r5_disk_io(fd, current, (void*)buffer, bufferSize,
			true);
		if (result > 0)
			_lseeki64(fd, current + result, SEEK_SET);
		return result < 0 ? to_haiku_error(errno) : result;
	}

	ssize_t result;
	if (pos < 0)
		result = _write(fd, buffer, (unsigned int)bufferSize);
	else
		result = write_pos(fd, pos, buffer, bufferSize);

	return result < 0 ? to_haiku_error(errno) : result;
}


ssize_t
_kernbuild_readv(int fd, off_t pos, const struct iovec* vecs, size_t count)
{
	ssize_t result = pos < 0 ? r5_win_readv(fd, vecs, (int)count)
		: readv_pos(fd, pos, vecs, count);
	return result < 0 ? to_haiku_error(errno) : result;
}


ssize_t
_kernbuild_writev(int fd, off_t pos, const struct iovec* vecs, size_t count)
{
	ssize_t result = pos < 0 ? r5_win_writev(fd, vecs, (int)count)
		: writev_pos(fd, pos, vecs, count);
	return result < 0 ? to_haiku_error(errno) : result;
}


int
_kernbuild_dup(int fd)
{
	int newFD = _dup(fd);
	if (newFD < 0)
		return to_haiku_error(errno);

	if (!r5_disk_duped(fd, newFD)) {
		int error = errno;
		_close(newFD);
		return to_haiku_error(error);
	}
	return newFD;
}


int
_kernbuild_close(int fd)
{
	r5_disk_closed(fd);
	return _close(fd) < 0 ? to_haiku_error(errno) : FSSH_B_OK;
}


int
_kernbuild_read_stat(int fd, const char* path, bool traverseLink,
	struct r5_win_stat* st, size_t statSize)
{
	(void)traverseLink;
	if (statSize < sizeof(struct r5_win_stat))
		return FSSH_B_BAD_VALUE;

	int result;
	if (path == NULL)
		result = r5_win_fstat(fd, st);
	else if (fd < 0 || path[0] == '/' || path[0] == '\\'
		|| (path[0] != '\0' && path[1] == ':'))
		result = r5_win_stat_path(path, st);
	else
		return FSSH_B_NOT_SUPPORTED;

	return result < 0 ? to_haiku_error(errno) : FSSH_B_OK;
}


// #pragma mark - libroot_build's misc.cpp


// errors.cpp of libroot_build is compiled as it is (CMakeLists.txt).


void
debugger(const char* message)
{
	fprintf(stderr, "debugger() called: %s\n", message);
	exit(1);
}


int
_debuggerAssert(const char* file, int line, const char* expression)
{
	fprintf(stderr, "%s:%d: %s\n", file, line, expression);
	exit(1);
	return 0;
}


int64_t
system_time(void)
{
	LARGE_INTEGER frequency;
	LARGE_INTEGER counter;
	QueryPerformanceFrequency(&frequency);
	QueryPerformanceCounter(&counter);
	return (int64_t)(counter.QuadPart / frequency.QuadPart) * 1000000
		+ (int64_t)(counter.QuadPart % frequency.QuadPart) * 1000000
			/ frequency.QuadPart;
}


int32_t
snooze(int64_t amount)
{
	if (amount > 0)
		Sleep((DWORD)((amount + 999) / 1000));
	return FSSH_B_OK;
}


int32_t
snooze_until(int64_t time, int timeBase)
{
	(void)timeBase;
	return snooze(time - system_time());
}


// #pragma mark - string functions MinGW does not have


size_t
strlcpy(char* dest, const char* source, size_t length)
{
	size_t sourceLength = strlen(source);
	if (length > 0) {
		size_t copy = sourceLength < length - 1 ? sourceLength : length - 1;
		memcpy(dest, source, copy);
		dest[copy] = '\0';
	}
	return sourceLength;
}


size_t
strlcat(char* dest, const char* source, size_t length)
{
	size_t destLength = strnlen(dest, length);
	if (destLength == length)
		return length + strlen(source);
	return destLength + strlcpy(dest + destLength, source,
		length - destLength);
}


int
r5_win_ffs(int value)
{
	if (value == 0)
		return 0;
	return __builtin_ffs(value);
}


char*
r5_win_index(const char* string, int c)
{
	return (char*)strchr(string, c);
}


char*
r5_win_rindex(const char* string, int c)
{
	return (char*)strrchr(string, c);
}


char*
r5_win_strcasestr(const char* string, const char* searchFor)
{
	size_t length = strlen(searchFor);
	for (; *string != '\0'; string++) {
		if (_strnicmp(string, searchFor, length) == 0)
			return (char*)string;
	}
	return length == 0 ? (char*)string : NULL;
}


int
r5_win_strerror_r(int error, char* buffer, size_t bufferSize)
{
	return strerror_s(buffer, bufferSize, error);
}


char*
r5_win_stpcpy(char* dest, const char* source)
{
	size_t length = strlen(source);
	memcpy(dest, source, length + 1);
	return dest + length;
}


char*
r5_win_strtok_r(char* string, const char* separators, char** next)
{
	return strtok_s(string, separators, next);
}


void*
r5_win_memccpy(void* dest, const void* source, int c, size_t length)
{
	return _memccpy(dest, source, c, length);
}


int
fnmatch(const char* pattern, const char* string, int flags)
{
	(void)flags;
	for (; *pattern != '\0'; pattern++, string++) {
		switch (*pattern) {
			case '*':
				while (pattern[1] == '*')
					pattern++;
				if (pattern[1] == '\0')
					return 0;
				for (; *string != '\0'; string++) {
					if (fnmatch(pattern + 1, string, flags) == 0)
						return 0;
				}
				return fnmatch(pattern + 1, string, flags);
			case '?':
				if (*string == '\0')
					return FNM_NOMATCH;
				break;
			case '[':
			{
				if (*string == '\0')
					return FNM_NOMATCH;
				const char* p = pattern + 1;
				bool negate = *p == '!' || *p == '^';
				if (negate)
					p++;
				bool found = false;
				for (; *p != '\0' && *p != ']'; p++) {
					if (p[1] == '-' && p[2] != '\0' && p[2] != ']') {
						if (*string >= p[0] && *string <= p[2])
							found = true;
						p += 2;
					} else if (*p == *string)
						found = true;
				}
				if (*p != ']' || found == negate)
					return FNM_NOMATCH;
				pattern = p;
				break;
			}
			default:
				if (*pattern != *string)
					return FNM_NOMATCH;
				break;
		}
	}

	return *string == '\0' ? 0 : FNM_NOMATCH;
}


// #pragma mark - links (command_cp's host side; Windows files are not links)


ssize_t
readlink(const char* path, char* buffer, size_t size)
{
	(void)path;
	(void)buffer;
	(void)size;
	errno = EINVAL;
	return -1;
}


int
symlink(const char* target, const char* path)
{
	(void)target;
	(void)path;
	errno = ENOSYS;
	return -1;
}


// #pragma mark - host attributes (command_cp's host side; not used)


struct attr_info;


DIR*
fs_fopen_attr_dir(int fd)
{
	(void)fd;
	errno = ENOTSUP;
	return NULL;
}


struct dirent*
fs_read_attr_dir(DIR* dir)
{
	(void)dir;
	return NULL;
}


int
fs_close_attr_dir(DIR* dir)
{
	(void)dir;
	return 0;
}


int
fs_stat_attr(int fd, const char* attribute, struct attr_info* info)
{
	(void)fd;
	(void)attribute;
	(void)info;
	errno = ENOTSUP;
	return -1;
}


ssize_t
fs_read_attr(int fd, const char* attribute, uint32_t type, off_t pos,
	void* buffer, size_t readBytes)
{
	(void)fd;
	(void)attribute;
	(void)type;
	(void)pos;
	(void)buffer;
	(void)readBytes;
	errno = ENOTSUP;
	return -1;
}


ssize_t
fs_write_attr(int fd, const char* attribute, uint32_t type, off_t pos,
	const void* buffer, size_t writeBytes)
{
	(void)fd;
	(void)attribute;
	(void)type;
	(void)pos;
	(void)buffer;
	(void)writeBytes;
	errno = ENOTSUP;
	return -1;
}


int
fs_remove_attr(int fd, const char* attribute)
{
	(void)fd;
	(void)attribute;
	errno = ENOTSUP;
	return -1;
}


}	// extern "C"
