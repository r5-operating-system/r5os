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

#include <algorithm>
#include <vector>


Eraser::Place::Place(const std::string& path, Kind kind)
	:
	path(path),
	kind(kind),
	device(-1),
	counted(false)
{
}


Eraser::Result::Result()
	:
	files(0),
	folders(0),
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
	folders += other.folders;
	bytes += other.bytes;
	failed += other.failed;
}


Eraser::Eraser(uid_t owner, const std::atomic<bool>& stop)
	:
	fOwner(owner),
	fStop(stop),
	fErase(false),
	fDevice(0)
{
}


Eraser::~Eraser()
{
}


Eraser::Result
Eraser::Count(Place& place)
{
	fErase = false;
	place.counted = false;
	place.found.clear();
	return _Run(place, &place);
}


Eraser::Result
Eraser::Erase(const Place& place)
{
	fErase = true;
	return place.counted ? _Run(place, NULL) : Result();
}


int
Eraser::Accept(int, const char*, bool& accepted)
{
	accepted = true;
	return 0;
}


void
Eraser::Progress(const Result&)
{
}


Eraser::Result
Eraser::_File(const Place& place)
{
	Result result;
	const char* path = place.path.c_str();
	struct stat info;
	if (lstat(path, &info) != 0) {
		// What is not there needs no erasing.
		if (errno != ENOENT && errno != ENOTDIR)
			_Fail(result, path, errno);
		return result;
	}
	if (!S_ISREG(info.st_mode) || info.st_uid != fOwner) {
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


// Counting is the place to write down what is found, NULL to erase.
Eraser::Result
Eraser::_Run(const Place& place, Place* counting)
{
	if (place.kind == kFile) {
		const Result result = _File(place);
		if (counting != NULL)
			counting->counted = result.files > 0;
		return result;
	}

	Result result;
	const int folder = _Open(place);
	if (folder < 0) {
		if (errno != ENOENT)
			_Fail(result, place.path, errno);
		return result;
	}
	struct stat info;
	if (fstat(folder, &info) != 0)
		_Fail(result, place.path, errno);
	else if (info.st_uid != fOwner)
		_Fail(result, place.path, EPERM);
	else {
		if (counting != NULL)
			counting->counted = true;
		fDevice = info.st_dev;
		_Folder(folder, place.path, place, counting, false, result);
	}
	close(folder);
	return result;
}


// Opens the folder of a place; below a top one name at a time. Whoever made
// the disk can have put a link at any of them.
int
Eraser::_Open(const Place& place) const
{
	const int flags = O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC;
	const std::string& path = place.path;
	const std::string& top = place.top;
	if (top.empty()) {
		struct stat info;
		if (lstat(path.c_str(), &info) != 0) {
			if (errno == ENOTDIR)
				errno = ENOENT;
			return -1;
		}
		return open(path.c_str(), flags);
	}

	if (path.compare(0, top.size(), top) != 0 || (top[top.size() - 1] != '/'
			&& path.size() > top.size() && path[top.size()] != '/')) {
		errno = EINVAL;
		return -1;
	}

	const std::string rest(path, top.size());
	int folder = open(top.c_str(), flags);
	size_t start = 0;
	while (folder >= 0) {
		struct stat info;
		int error = 0;
		if (fstat(folder, &info) != 0)
			error = errno;
		else if (info.st_dev != place.device)
			error = EPERM;
		if (error != 0) {
			close(folder);
			errno = error;
			return -1;
		}

		start = rest.find_first_not_of('/', start);
		if (start == std::string::npos)
			break;
		const size_t end = std::min(rest.find('/', start), rest.size());
		const std::string name = rest.substr(start, end - start);
		start = end;
		const int inner = name == ".." ? -1
			: openat(folder, name.c_str(), flags);
		error = name == ".." ? EINVAL : errno;
		close(folder);
		folder = inner;
		errno = error;
	}
	return folder;
}


void
Eraser::_Folder(int folder, const std::string& path, const Place& place,
	Place* counting, bool inside, Result& result)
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
	while (true) {
		errno = 0;
		const struct dirent* entry = readdir(directory);
		if (entry == NULL) {
			// The end, or the rest cannot be read.
			if (errno != 0)
				_Fail(result, path, errno);
			break;
		}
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
		if (!inside) {
			const std::pair<std::string, ino_t> entry(name, info.st_ino);
			if (counting != NULL)
				counting->found.insert(entry);
			else if (place.found.count(entry) == 0)
				continue;
		}
		if (place.kind == kFolderFiles) {
			if (!S_ISREG(info.st_mode))
				continue;
			bool accepted = false;
			const int error = Accept(folder, name.c_str(), accepted);
			if (error != 0 && error != ENOENT)
				_Fail(result, full, error);
			if (error != 0 || !accepted)
				continue;
		}
		if (info.st_dev != fDevice || info.st_uid != fOwner) {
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
			_Folder(inner, full, place, counting, true, result);
			close(inner);
			// With something left in it a folder stays, and that is
			// already in the count of what failed.
			if (fStop || result.failed != failed)
				continue;
			if (fErase && unlinkat(folder, name.c_str(), AT_REMOVEDIR) != 0) {
				if (errno != ENOENT)
					_Fail(result, full, errno);
				continue;
			}
			result.folders++;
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
