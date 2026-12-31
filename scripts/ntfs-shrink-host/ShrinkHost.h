/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* What NtfsResize.cpp needs of R5, for scripts/test-ntfs-shrink.cpp. The
 * partition is a file. The hold is a flock() on it: that also belongs to the
 * open file, goes to a child, and ends with the last descriptor, or for all of
 * them with LOCK_UN. */
#pragma once

#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdlib.h>
#include <sys/file.h>
#include <sys/types.h>
#include <unistd.h>

#include <string>
#include <vector>

typedef int32_t int32, status_t, partition_id;
typedef uint32_t uint32;

// Errors are negative in R5.
enum {
	B_OK = 0,
	B_ERROR = -1000,
	B_BAD_TYPE,
	B_READ_ONLY_DEVICE,
	B_DEV_NOT_READY,
	B_NOT_SUPPORTED,
	B_ERRORS_END = -500,
	B_NOT_ALLOWED = -EPERM,
	B_ENTRY_NOT_FOUND = -ENOENT,
	B_NO_MEMORY = -ENOMEM,
	B_BUSY = -EBUSY,
	B_BAD_VALUE = -EINVAL
};


static inline int
host_errno()
{
	return -*__errno_location();
}


#undef errno
#define errno host_errno()
#undef EINTR
#define EINTR (-4)


class BString {
public:
	void SetTo(const char* text) { fText = text; }
	const char* String() const { return fText.c_str(); }
	int32 Length() const { return (int32)fText.size(); }
	void Append(char c, int32 count) { fText.append(count, c); }
	void Truncate(int32 length) { fText.resize(length); }
	int32 FindFirst(const char* text) const
	{
		size_t at = fText.find(text);
		return at == std::string::npos ? -1 : (int32)at;
	}
	BString& operator<<(const char* text) { fText += text; return *this; }
	BString& operator<<(const BString& o) { fText += o.fText; return *this; }
	BString& operator<<(long long n)
	{
		fText += std::to_string(n);
		return *this;
	}
	BString& operator<<(long n) { return *this << (long long)n; }
	BString& operator<<(int n) { return *this << (long long)n; }
	BString& operator<<(unsigned n) { return *this << (long long)n; }

private:
	std::string fText;
};


class BPath {
public:
	void SetTo(const std::string& path) { fPath = path; }
	void Append(const char* leaf) { fPath += std::string("/") + leaf; }
	const char* Path() const { return fPath.c_str(); }
	bool operator!=(const BPath& other) const { return fPath != other.fPath; }

private:
	std::string fPath;
};


struct HostDisk {
	std::string	folder;			/* has ntfsresize and the partition */
	bool		mounted;
	bool		held;			/* by another program */
	int			changed;		/* after the hold, see below */
	bool		removable;
	uint32		flags;
	int			lookups;
};

extern HostDisk gDisk;

enum { CHANGED_PATH = 1, CHANGED_TYPE, CHANGED_OFFSET, CHANGED_SIZE };


/*!	The first look at the partition is right, the second one is not. */
static inline bool
host_changed(int what)
{
	return gDisk.changed == what && gDisk.lookups > 1;
}

enum { B_SYSTEM_BIN_DIRECTORY };


static inline status_t
find_directory(int, BPath* path)
{
	path->SetTo(gDisk.folder);
	return B_OK;
}


class BPartition {
public:
	const char* ContentType() const
		{ return host_changed(CHANGED_TYPE) ? "Be File System" : "NT File System"; }
	bool IsMounted() const { return gDisk.mounted; }
	bool IsReadOnly() const { return false; }
	off_t Offset() const { return host_changed(CHANGED_OFFSET) ? 4096 : 0; }
	off_t Size() const
		{ return host_changed(CHANGED_SIZE) ? 99LL << 30 : 100LL << 30; }
	status_t GetPath(BPath* path) const
	{
		path->SetTo(gDisk.folder + (host_changed(CHANGED_PATH)
			? "/other" : "/partition"));
		return B_OK;
	}
};


class BDiskDevice : public BPartition {
public:
	int32 ID() const { return 1; }
	bool IsRemovableMedia() const { return gDisk.removable; }
};


class BDiskDeviceRoster {
public:
	status_t GetPartitionWithID(partition_id, BDiskDevice* device,
		BPartition** partition)
	{
		gDisk.lookups++;
		*partition = device;
		return B_OK;
	}
};


namespace BStorageKit {

enum {
	B_SYSTEM_CHECK_BITLOCKER = 1, B_SYSTEM_CHECK_HIBERNATED = 2,
	B_SYSTEM_CHECK_CACHED_METADATA = 4, B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN = 8,
	B_SYSTEM_CHECK_READ_ERROR = 16, B_SYSTEM_CHECK_READ_ONLY = 32,
	B_SYSTEM_CHECK_NOT_INSPECTED = 64
};

struct system_check_partition {
	int32	id;
	uint32	flags;
};

struct system_check_health {
	status_t	media_status;
};

class BSystemCheck {
public:
	BSystemCheck(int32) : fPartition{1, gDisk.flags}, fHealth{B_OK} {}
	status_t InitCheck() const { return B_OK; }
	int32 CountPartitions() const { return 1; }
	const system_check_partition* PartitionAt(int32) const
		{ return &fPartition; }
	const system_check_health& Health() const { return fHealth; }

private:
	system_check_partition	fPartition;
	system_check_health		fHealth;
};

}	// namespace BStorageKit


static inline int
host_ioctl(int fd, unsigned long op)
{
	/* The file "writing" is there between the begin and the end of a write. */
	const std::string writing = gDisk.folder + "/writing";
	if (op == 0x52354257)
		return close(open(writing.c_str(), O_CREAT | O_WRONLY, 0600));
	if (op == 0x52354557)
		return unlink(writing.c_str());
	if (op == 0x52355250)
		return flock(fd, LOCK_UN);
	if (op != 0x52354850 || gDisk.mounted || gDisk.held
		|| flock(fd, LOCK_EX | LOCK_NB) != 0) {
		*__errno_location() = 16;
		return -1;
	}
	return 0;
}


#define ioctl host_ioctl
