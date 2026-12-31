/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DEVICE_FOLDERS_H
#define DEVICE_FOLDERS_H


// Which devices came or went in the folders of /dev that input_server
// watches. BPathMonitor only says when to look; the answer comes from the
// folders themselves, so it does not matter who sent that message or how
// often. Only POSIX calls: scripts/test-input-devices.cpp runs it on the host.


#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <string.h>
#include <sys/stat.h>

#include <map>
#include <string>
#include <vector>


class DeviceFolders {
public:
	struct Device {
		dev_t		device;
		ino_t		directory;
			// where its entry is
		dev_t		nodeDevice;
		ino_t		node;
	};
	typedef std::map<std::string, Device> DeviceMap;
		// by path

	struct Change {
		bool		added;
		std::string	folder;
		std::string	path;
		Device		device;
	};

	// Remembers what is in "folder" now: only what comes or goes after this
	// is a change. A folder that does not exist yet is empty. False when it
	// could not be read; it is watched all the same, and what is in it is
	// then reported at the next look.
	bool Watch(const char* folder)
	{
		DeviceMap& known = fFolders[folder];
		DeviceMap now;
		if (!_Read(folder, now))
			return false;
		known.swap(now);
		return true;
	}

	void Forget(const char* folder)
	{
		fFolders.erase(folder);
	}

	// Adds what is different since the last look to "changes", in each folder
	// first what is gone. A device that was pulled out and connected again
	// under the same name is another node: gone, and new. False when a folder
	// could not be read: nothing is known about it, so look once more later.
	bool Look(std::vector<Change>& changes)
	{
		bool complete = true;
		std::map<std::string, DeviceMap>::iterator folder = fFolders.begin();
		for (; folder != fFolders.end(); folder++) {
			DeviceMap now;
			if (!_Read(folder->first, now)) {
				complete = false;
				continue;
			}
			DeviceMap& known = folder->second;
			_AddMissing(changes, false, folder->first, known, now);
			_AddMissing(changes, true, folder->first, now, known);
			known.swap(now);
		}
		return complete;
	}

private:
	static void _AddMissing(std::vector<Change>& changes, bool added,
		const std::string& folder, const DeviceMap& devices,
		const DeviceMap& others)
	{
		DeviceMap::const_iterator it = devices.begin();
		for (; it != devices.end(); it++) {
			DeviceMap::const_iterator other = others.find(it->first);
			if (other != others.end()
				&& other->second.nodeDevice == it->second.nodeDevice
				&& other->second.node == it->second.node) {
				continue;
			}
			Change change;
			change.added = added;
			change.folder = folder;
			change.path = it->first;
			change.device = it->second;
			changes.push_back(change);
		}
	}

	static bool _Read(const std::string& folder, DeviceMap& devices)
	{
		DIR* dir = opendir(folder.c_str());
		if (dir == NULL)
			return errno == ENOENT;

		struct stat folderStat;
		bool complete = fstat(dirfd(dir), &folderStat) == 0;
		while (complete) {
			errno = 0;
			struct dirent* entry = readdir(dir);
			if (entry == NULL) {
				complete = errno == 0;
				break;
			}
			if (strcmp(entry->d_name, ".") == 0
				|| strcmp(entry->d_name, "..") == 0) {
				continue;
			}

			struct stat st;
			if (fstatat(dirfd(dir), entry->d_name, &st, AT_SYMLINK_NOFOLLOW)
					!= 0) {
				// gone meanwhile, or not readable now
				complete = errno == ENOENT;
				continue;
			}
			const std::string path = folder + "/" + entry->d_name;
			if (S_ISDIR(st.st_mode)) {
				complete = _Read(path, devices);
				continue;
			}
			Device device;
			device.device = folderStat.st_dev;
			device.directory = folderStat.st_ino;
			device.nodeDevice = st.st_dev;
			device.node = st.st_ino;
			devices[path] = device;
		}
		closedir(dir);
		return complete;
	}

	std::map<std::string, DeviceMap> fFolders;
};


#endif	// DEVICE_FOLDERS_H
