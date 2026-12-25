/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Counts and erases the files of one person. The walk is that of
 * remove_dir_contents_nofollow() in distro/users/AccountAdmin.cpp, which
 * wipes the guest's home: every step goes through the open folder, so a
 * folder that is replaced by a link meanwhile leads nowhere.
 */


#include "Eraser.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <vector>


Eraser::Result::Result()
	:
	files(0),
	bytes(0),
	failed(0),
	firstError(0)
{
}


void
Eraser::Result::Add(const Result& other)
{
	if (failed == 0 && other.failed > 0) {
		firstFailed = other.firstFailed;
		firstError = other.firstError;
	}
	files += other.files;
	bytes += other.bytes;
	failed += other.failed;
}


Eraser::Eraser(uid_t owner, const std::atomic<bool>& stop)
	:
	fOwner(owner),
	fStop(stop),
	fErase(false),
	fAnyOwner(false),
	fDevice(0)
{
}


Eraser::~Eraser()
{
}


Eraser::Result
Eraser::Count(const char* path, Kind kind, bool anyOwner)
{
	return _Run(path, kind, anyOwner, false);
}


Eraser::Result
Eraser::Erase(const char* path, Kind kind, bool anyOwner)
{
	return _Run(path, kind, anyOwner, true);
}


bool
Eraser::Accept(int, const char*)
{
	return true;
}


void
Eraser::Progress(const Result&)
{
}


Eraser::Result
Eraser::_Run(const char* path, Kind kind, bool anyOwner, bool erase)
{
	fErase = erase;
	fAnyOwner = anyOwner;

	Result result;
	struct stat info;
	if (lstat(path, &info) != 0) {
		// What is not there needs no erasing.
		if (errno != ENOENT && errno != ENOTDIR)
			_Fail(result, path, errno);
		return result;
	}

	if (kind == kFile) {
		if (!S_ISREG(info.st_mode) || (!fAnyOwner && info.st_uid != fOwner)) {
			_Fail(result, path, EPERM);
			return result;
		}
		if (fStop)
			return result;
		if (fErase && unlink(path) != 0) {
			if (errno != ENOENT)
				_Fail(result, path, errno);
			return result;
		}
		result.files = 1;
		result.bytes = info.st_size;
		Progress(result);
		return result;
	}

	const int folder = open(path,
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	if (folder < 0) {
		_Fail(result, path, errno);
		return result;
	}
	if (fstat(folder, &info) != 0)
		_Fail(result, path, errno);
	else if (!fAnyOwner && info.st_uid != fOwner)
		_Fail(result, path, EPERM);
	else {
		fDevice = info.st_dev;
		_Folder(folder, path, kind, result);
	}
	close(folder);
	return result;
}


void
Eraser::_Folder(int folder, const std::string& path, Kind kind,
	Result& result)
{
	// The names first: what a folder lists while files disappear from it
	// is not defined.
	std::vector<std::string> names;
	const int copy = openat(folder, ".",
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
	DIR* directory = copy >= 0 ? fdopendir(copy) : NULL;
	if (directory == NULL) {
		_Fail(result, path, errno);
		if (copy >= 0)
			close(copy);
		return;
	}
	while (struct dirent* entry = readdir(directory)) {
		if (strcmp(entry->d_name, ".") != 0
			&& strcmp(entry->d_name, "..") != 0) {
			names.push_back(entry->d_name);
		}
	}
	closedir(directory);

	for (const std::string& name : names) {
		if (fStop)
			return;

		const std::string full = path + "/" + name;
		struct stat info;
		if (fstatat(folder, name.c_str(), &info, AT_SYMLINK_NOFOLLOW) != 0) {
			if (errno != ENOENT)
				_Fail(result, full, errno);
			continue;
		}
		if (kind == kFolderFiles && (!S_ISREG(info.st_mode)
				|| !Accept(folder, name.c_str()))) {
			continue;
		}
		if (info.st_dev != fDevice
			|| (!fAnyOwner && info.st_uid != fOwner)) {
			_Fail(result, full, EPERM);
			continue;
		}

		if (S_ISDIR(info.st_mode)) {
			const int inner = openat(folder, name.c_str(),
				O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
			if (inner < 0) {
				if (errno != ENOENT)
					_Fail(result, full, errno);
				continue;
			}
			struct stat opened;
			if (fstat(inner, &opened) != 0 || opened.st_dev != fDevice
				|| opened.st_ino != info.st_ino) {
				close(inner);
				_Fail(result, full, EPERM);
				continue;
			}
			const int64_t failed = result.failed;
			_Folder(inner, full, kind, result);
			close(inner);
			// With something left in it a folder stays, and that is
			// already in the count of what failed.
			if (fErase && !fStop && result.failed == failed
				&& unlinkat(folder, name.c_str(), AT_REMOVEDIR) != 0
				&& errno != ENOENT) {
				_Fail(result, full, errno);
			}
			continue;
		}

		if (fErase && unlinkat(folder, name.c_str(), 0) != 0) {
			if (errno != ENOENT)
				_Fail(result, full, errno);
			continue;
		}
		result.files++;
		if (S_ISREG(info.st_mode))
			result.bytes += info.st_size;
		Progress(result);
	}
}


void
Eraser::_Fail(Result& result, const std::string& path, int error)
{
	if (result.failed++ == 0) {
		result.firstFailed = path;
		result.firstError = error;
	}
}
