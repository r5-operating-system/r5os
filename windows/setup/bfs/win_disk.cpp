/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	A window of a physical disk for fs_shell on Windows (win_disk.h).

	Windows lets an administrator write the sectors of a disk that belong
	to no mounted volume, and refuses writes inside a mounted one. The R5
	partition has a type Windows does not mount. This file makes sure that
	nothing outside that partition is read or written, whatever fs_shell or
	BFS ask for.
*/


#include <windows.h>
#include <winioctl.h>

#include "win_disk.h"

#include <errno.h>
#include <io.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>


#undef stat


static const char kDiskPrefix[] = "\\\\.\\PhysicalDrive";
static const size_t kBounceSize = 1024 * 1024;
static const int kMaxDisks = 16;
static const uint32_t kDiskDevice = 0x52354b44;
	// st_dev of a disk: no volume serial number can be asked for one


struct DiskWindow {
	char		path[64];
	int64_t		start;
	int64_t		end;
	uint32_t	sectorSize;
};

struct OpenDisk {
	int			fd;
	uint32_t	number;
	int64_t		start;
	int64_t		end;
	uint32_t	sectorSize;
	uint8_t*	bounce;
};


static DiskWindow sWindow;
static OpenDisk sDisks[kMaxDisks];
static int sDiskCount = 0;


static bool
disk_number(const char* path, uint32_t& number)
{
	if (_strnicmp(path, kDiskPrefix, sizeof(kDiskPrefix) - 1) != 0)
		return false;

	const char* digits = path + sizeof(kDiskPrefix) - 1;
	if (*digits == '\0')
		return false;

	number = 0;
	for (; *digits != '\0'; digits++) {
		if (*digits < '0' || *digits > '9' || number > 1000)
			return false;
		number = number * 10 + (*digits - '0');
	}
	return true;
}


static OpenDisk*
find_disk(int fd)
{
	for (int i = 0; i < sDiskCount; i++) {
		if (sDisks[i].fd == fd)
			return &sDisks[i];
	}
	return NULL;
}


static int
win32_error_to_errno(DWORD error)
{
	switch (error) {
		case ERROR_FILE_NOT_FOUND:
		case ERROR_PATH_NOT_FOUND:
			return ENOENT;
		case ERROR_ACCESS_DENIED:
		case ERROR_WRITE_PROTECT:
		case ERROR_SHARING_VIOLATION:
			return EACCES;
		case ERROR_INVALID_PARAMETER:
			return EINVAL;
		case ERROR_NOT_ENOUGH_MEMORY:
		case ERROR_OUTOFMEMORY:
			return ENOMEM;
		default:
			return EIO;
	}
}


static bool
disk_geometry(HANDLE handle, uint32_t& sectorSize, int64_t& size)
{
	DISK_GEOMETRY_EX geometry;
	DWORD returned = 0;
	if (!DeviceIoControl(handle, IOCTL_DISK_GET_DRIVE_GEOMETRY_EX, NULL, 0,
			&geometry, sizeof(geometry), &returned, NULL)) {
		return false;
	}

	sectorSize = geometry.Geometry.BytesPerSector;
	size = geometry.DiskSize.QuadPart;
	return sectorSize >= 512 && (sectorSize & (sectorSize - 1)) == 0
		&& size > 0;
}


static bool
sector_io(HANDLE handle, int64_t offset, void* buffer, DWORD length,
	bool write)
{
	OVERLAPPED overlapped = {};
	overlapped.Offset = (DWORD)offset;
	overlapped.OffsetHigh = (DWORD)((uint64_t)offset >> 32);
	DWORD done = 0;
	BOOL ok = write
		? WriteFile(handle, buffer, length, &done, &overlapped)
		: ReadFile(handle, buffer, length, &done, &overlapped);
	if (!ok) {
		errno = win32_error_to_errno(GetLastError());
		return false;
	}
	if (done != length) {
		errno = EIO;
		return false;
	}
	return true;
}


extern "C" int
r5_win_set_disk_window(const char* path, int64_t start, int64_t end)
{
	uint32_t number;
	if (path == NULL || !disk_number(path, number) || start <= 0
		|| end <= start || strlen(path) >= sizeof(sWindow.path)) {
		errno = EINVAL;
		return -1;
	}

	strcpy(sWindow.path, path);
	sWindow.start = start;
	sWindow.end = end;
	sWindow.sectorSize = 0;
	return 0;
}


extern "C" uint32_t
r5_win_disk_sector_size(void)
{
	return sWindow.sectorSize;
}


bool
r5_disk_is_path(const char* path)
{
	uint32_t number;
	return path != NULL && disk_number(path, number);
}


bool
r5_disk_is_fd(int fd)
{
	return find_disk(fd) != NULL;
}


int
r5_disk_open(const char* path, int openMode)
{
	uint32_t number;
	uint32_t windowNumber;
	if (!disk_number(path, number) || sWindow.path[0] == '\0'
		|| !disk_number(sWindow.path, windowNumber) || number != windowNumber) {
		// No window was named for this disk: it is not opened at all.
		errno = EACCES;
		return -1;
	}
	if (sDiskCount == kMaxDisks) {
		errno = EMFILE;
		return -1;
	}

	bool writable = (openMode & (O_WRONLY | O_RDWR)) != 0;
	HANDLE handle = CreateFileA(path,
		GENERIC_READ | (writable ? GENERIC_WRITE : 0),
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING,
		FILE_FLAG_NO_BUFFERING | FILE_FLAG_WRITE_THROUGH, NULL);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = win32_error_to_errno(GetLastError());
		return -1;
	}

	uint32_t sectorSize;
	int64_t diskSize;
	if (!disk_geometry(handle, sectorSize, diskSize)
		|| sWindow.start % sectorSize != 0 || sWindow.end % sectorSize != 0
		|| sWindow.end > diskSize) {
		fprintf(stderr, "disk window %lld to %lld does not fit %s\n",
			(long long)sWindow.start, (long long)sWindow.end, path);
		CloseHandle(handle);
		errno = EINVAL;
		return -1;
	}

	uint8_t* bounce = (uint8_t*)VirtualAlloc(NULL, kBounceSize,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (bounce == NULL) {
		CloseHandle(handle);
		errno = ENOMEM;
		return -1;
	}

	int fd = _open_osfhandle((intptr_t)handle,
		O_BINARY | (writable ? 0 : O_RDONLY));
	if (fd < 0) {
		VirtualFree(bounce, 0, MEM_RELEASE);
		CloseHandle(handle);
		errno = EMFILE;
		return -1;
	}

	OpenDisk& disk = sDisks[sDiskCount++];
	disk.fd = fd;
	disk.number = number;
	disk.start = sWindow.start;
	disk.end = sWindow.end;
	disk.sectorSize = sectorSize;
	sWindow.sectorSize = sectorSize;
	disk.bounce = bounce;
	return fd;
}


/*!	Reads or writes \a count bytes at the disk offset \a pos, which must lie
	in the window. Unaligned starts and ends are read first and written
	back whole.
*/
ssize_t
r5_disk_io(int fd, int64_t pos, void* buffer, size_t count, bool write)
{
	OpenDisk* disk = find_disk(fd);
	if (disk == NULL) {
		errno = EBADF;
		return -1;
	}
	if (count == 0)
		return 0;
	if (pos < disk->start || pos > disk->end
		|| (uint64_t)count > (uint64_t)(disk->end - pos)) {
		// Outside the R5 partition: refused before Windows sees it.
		errno = EINVAL;
		return -1;
	}

	HANDLE handle = (HANDLE)_get_osfhandle(fd);
	const int64_t sector = disk->sectorSize;
	int64_t alignedStart = pos / sector * sector;
	int64_t alignedEnd = (pos + (int64_t)count + sector - 1) / sector * sector;
		// The window is in whole sectors, so these stay inside it.

	size_t done = 0;
	for (int64_t chunkStart = alignedStart; chunkStart < alignedEnd;) {
		int64_t chunkEnd = chunkStart + (int64_t)kBounceSize;
		if (chunkEnd > alignedEnd)
			chunkEnd = alignedEnd;
		DWORD chunkLength = (DWORD)(chunkEnd - chunkStart);

		// The part of the caller's range in this chunk.
		int64_t from = pos > chunkStart ? pos : chunkStart;
		int64_t to = pos + (int64_t)count < chunkEnd
			? pos + (int64_t)count : chunkEnd;
		size_t bufferOffset = (size_t)(from - pos);
		size_t length = (size_t)(to - from);

		if (write) {
			if (from != chunkStart || to != chunkEnd) {
				if (!sector_io(handle, chunkStart, disk->bounce, chunkLength,
						false)) {
					return done > 0 ? (ssize_t)done : -1;
				}
			}
			memcpy(disk->bounce + (from - chunkStart),
				(const uint8_t*)buffer + bufferOffset, length);
			if (!sector_io(handle, chunkStart, disk->bounce, chunkLength,
					true)) {
				return done > 0 ? (ssize_t)done : -1;
			}
		} else {
			if (!sector_io(handle, chunkStart, disk->bounce, chunkLength,
					false)) {
				return done > 0 ? (ssize_t)done : -1;
			}
			memcpy((uint8_t*)buffer + bufferOffset,
				disk->bounce + (from - chunkStart), length);
		}

		done += length;
		chunkStart = chunkEnd;
	}

	return (ssize_t)done;
}


static void
fill_disk_stat(uint32_t number, int64_t size, struct r5_win_stat* st)
{
	memset(st, 0, sizeof(*st));
	st->st_dev = kDiskDevice;
	st->st_ino = number;
	st->st_mode = S_IFREG | 0600;
	st->st_nlink = 1;
	st->st_size = size;
	st->st_blksize = 4096;
	st->st_blocks = size / 512;
}


static bool
disk_size(HANDLE handle, int64_t& size)
{
	GET_LENGTH_INFORMATION length;
	DWORD returned = 0;
	if (!DeviceIoControl(handle, IOCTL_DISK_GET_LENGTH_INFO, NULL, 0,
			&length, sizeof(length), &returned, NULL)) {
		return false;
	}
	size = length.Length.QuadPart;
	return true;
}


int
r5_disk_stat_path(const char* path, struct r5_win_stat* st)
{
	uint32_t number;
	if (!disk_number(path, number)) {
		errno = ENOENT;
		return -1;
	}

	HANDLE handle = CreateFileA(path, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (handle == INVALID_HANDLE_VALUE) {
		errno = win32_error_to_errno(GetLastError());
		return -1;
	}

	int64_t size;
	bool ok = disk_size(handle, size);
	CloseHandle(handle);
	if (!ok) {
		errno = EIO;
		return -1;
	}

	fill_disk_stat(number, size, st);
	return 0;
}


int
r5_disk_fstat(int fd, struct r5_win_stat* st)
{
	OpenDisk* disk = find_disk(fd);
	if (disk == NULL) {
		errno = EBADF;
		return -1;
	}

	int64_t size;
	if (!disk_size((HANDLE)_get_osfhandle(fd), size)) {
		errno = EIO;
		return -1;
	}

	fill_disk_stat(disk->number, size, st);
	return 0;
}


bool
r5_disk_duped(int oldFD, int newFD)
{
	OpenDisk* disk = find_disk(oldFD);
	if (disk == NULL)
		return true;
	if (sDiskCount == kMaxDisks) {
		errno = EMFILE;
		return false;
	}

	uint8_t* bounce = (uint8_t*)VirtualAlloc(NULL, kBounceSize,
		MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
	if (bounce == NULL) {
		errno = ENOMEM;
		return false;
	}

	OpenDisk& copy = sDisks[sDiskCount++];
	copy = *disk;
	copy.fd = newFD;
	copy.bounce = bounce;
	return true;
}


void
r5_disk_closed(int fd)
{
	for (int i = 0; i < sDiskCount; i++) {
		if (sDisks[i].fd != fd)
			continue;
		VirtualFree(sDisks[i].bounce, 0, MEM_RELEASE);
		sDisks[i] = sDisks[--sDiskCount];
		return;
	}
}


extern "C" int
r5_win_disk_guard_test(const char* path)
{
	int fd = r5_disk_open(path, O_RDONLY);
	if (fd < 0)
		return -1;

	OpenDisk* disk = find_disk(fd);
	uint8_t probe[512];
	bool beforeRefused = r5_disk_io(fd, disk->start - (int64_t)sizeof(probe),
		probe, sizeof(probe), false) < 0;
	bool endRefused = r5_disk_io(fd, disk->end, probe, sizeof(probe), false)
		< 0;
	bool acrossRefused = r5_disk_io(fd, disk->end - 256, probe, sizeof(probe),
		false) < 0;
	// A size that is negative as a signed number, from inside a sector.
	bool hugeRefused = r5_disk_io(fd, disk->start + 100, probe, (size_t)-5,
		false) < 0;
	bool insideRead = r5_disk_io(fd, disk->start, probe, sizeof(probe), false)
		== (ssize_t)sizeof(probe);

	r5_disk_closed(fd);
	_close(fd);
	return beforeRefused && endRefused && acrossRefused && hugeRefused
		&& insideRead ? 0 : -1;
}
