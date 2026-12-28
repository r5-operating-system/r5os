/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * r5_update_install_offline(): package files onto an R5 volume that is not
 * running (step 4 of docs/design/X1-TEST-UPDATER.md; the recovery
 * partition, docs/design/INSTALLER.md section 16). No package_daemon runs
 * for that volume, so this writes what package_daemon's
 * CommitTransactionHandler writes, in the same layout: the packages in
 * system/packages, the list of active ones in administrative/
 * activated-packages, and the replaced ones with the old list in
 * administrative/state_<date>. packagefs reads exactly that at the next
 * start of that volume (Volume::_AddInitialPackagesFromActivationFile()),
 * and the loader reads the state folders (package_support.cpp).
 */


#include "R5Update.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <fs_info.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include <new>

#include <ObjectList.h>
#include <Path.h>
#include <String.h>
#include <StringList.h>

#include <package/PackageInfo.h>

#include <package/PackageSource.h>
#include <SHA256.h>

#include "PackageRequirements.h"


using BPackageKit::BPackageInfo;


static const char* const kActivationFile = "activated-packages";
static const off_t kRoomMargin = 16 * 1024 * 1024;
static const size_t kDigestSize = 32;


namespace {


struct OfflinePackage {
	BString		source;
	BString		name;
	BString		oldFile;
	BString		newFile;
	off_t		size;
	uint8		sha256[kDigestSize];
};


status_t
hash_file(const char* path, uint8* digest, off_t* _size)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno;

	SHA256 sha;
	sha.Init();
	off_t total = 0;
	uint8 buffer[64 * 1024];
	for (;;) {
		ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			if (errno == EINTR)
				continue;
			status_t error = errno;
			close(fd);
			return error;
		}
		if (bytesRead == 0)
			break;
		sha.Update(buffer, bytesRead);
		total += bytesRead;
	}
	close(fd);
	memcpy(digest, sha.Digest(), kDigestSize);
	if (_size != NULL)
		*_size = total;
	return B_OK;
}


status_t
copy_file(const char* source, const char* target)
{
	int in = open(source, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0)
		return errno;
	int out = open(target, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (out < 0) {
		status_t error = errno;
		close(in);
		return error;
	}

	status_t status = B_OK;
	uint8 buffer[64 * 1024];
	for (;;) {
		ssize_t bytesRead = read(in, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			if (errno == EINTR)
				continue;
			status = errno;
			break;
		}
		if (bytesRead == 0)
			break;
		ssize_t done = 0;
		while (done < bytesRead) {
			ssize_t written = write(out, buffer + done, bytesRead - done);
			if (written < 0) {
				if (errno == EINTR)
					continue;
				status = errno;
				break;
			}
			done += written;
		}
		if (status != B_OK)
			break;
	}
	if (status == B_OK && fsync(out) != 0)
		status = errno;
	close(in);
	if (close(out) != 0 && status == B_OK)
		status = errno;
	if (status != B_OK)
		unlink(target);
	return status;
}


status_t
write_text_file(const char* path, const BString& text)
{
	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);
	if (fd < 0)
		return errno;
	status_t status = B_OK;
	ssize_t written = write(fd, text.String(), text.Length());
	if (written < 0)
		status = errno;
	else if (written != text.Length())
		status = B_IO_ERROR;
	if (status == B_OK && fsync(fd) != 0)
		status = errno;
	if (close(fd) != 0 && status == B_OK)
		status = errno;
	return status;
}


/*!	The active packages of the target, as packagefs would take them: the
	activation file, or every package file when there is none.
*/
status_t
read_active_files(const BString& packagesDir, const BString& adminDir,
	BStringList& files, BString& oldList, bool& hadList)
{
	BPath listPath(adminDir.String(), kActivationFile);
	int fd = open(listPath.Path(), O_RDONLY | O_CLOEXEC);
	if (fd >= 0) {
		struct stat st;
		if (fstat(fd, &st) != 0 || st.st_size > 1024 * 1024) {
			close(fd);
			return B_BAD_DATA;
		}
		char* text = oldList.LockBuffer(st.st_size + 1);
		if (text == NULL) {
			close(fd);
			return B_NO_MEMORY;
		}
		ssize_t bytesRead = read(fd, text, st.st_size);
		close(fd);
		oldList.UnlockBuffer(bytesRead >= 0 ? bytesRead : 0);
		if (bytesRead != st.st_size)
			return B_IO_ERROR;
		hadList = true;

		// Disks installed before 24 Dec 2026 name every package twice, as
		// package_daemon wrote the list at the first boot.
		BStringList lines;
		oldList.Split("\n", true, lines);
		for (int32 i = 0; i < lines.CountStrings(); i++) {
			if (!files.HasString(lines.StringAt(i)))
				files.Add(lines.StringAt(i));
		}
		return B_OK;
	}
	if (errno != ENOENT)
		return errno;

	hadList = false;
	DIR* dir = opendir(packagesDir.String());
	if (dir == NULL)
		return errno;
	while (dirent* entry = readdir(dir)) {
		BString name(entry->d_name);
		if (name.EndsWith(".hpkg"))
			files.Add(name);
	}
	closedir(dir);
	for (int32 i = 0; i < files.CountStrings(); i++)
		oldList << files.StringAt(i) << '\n';
	return B_OK;
}


void
remove_new_files(const BObjectList<OfflinePackage, true>& plan, int32 count,
	const BString& packagesDir)
{
	for (int32 i = 0; i < count; i++) {
		BPath path(packagesDir.String(), plan.ItemAt(i)->newFile.String());
		unlink(path.Path());
	}
}


status_t
remove_flat_directory(const char* path)
{
	DIR* dir = opendir(path);
	if (dir == NULL)
		return errno;
	while (dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		BPath file(path, entry->d_name);
		unlink(file.Path());
	}
	closedir(dir);
	return rmdir(path) == 0 ? B_OK : errno;
}


}	// namespace


extern "C" status_t
r5_update_install_offline(const char* targetRoot, const char* const* packages,
	int32 count, uint32 flags, char* oldState, size_t oldStateSize,
	int32* _replaced)
{
	if (oldState != NULL && oldStateSize > 0)
		oldState[0] = '\0';
	if (_replaced != NULL)
		*_replaced = 0;
	if (targetRoot == NULL || targetRoot[0] != '/' || count < 0
		|| (count > 0 && packages == NULL)) {
		return B_BAD_VALUE;
	}
	if (geteuid() != 0)
		return B_NOT_ALLOWED;

	// Never the running system: its packages are package_daemon's.
	dev_t targetDevice = dev_for_path(targetRoot);
	if (targetDevice < 0)
		return targetDevice;
	if (targetDevice == dev_for_path("/boot"))
		return B_NOT_ALLOWED;

	BString packagesDir(targetRoot);
	packagesDir << "/system/packages";
	struct stat st;
	if (stat(packagesDir.String(), &st) != 0)
		return errno == ENOENT ? B_ENTRY_NOT_FOUND : errno;
	if (!S_ISDIR(st.st_mode) || st.st_dev != targetDevice)
		return B_NOT_ALLOWED;
		// a packagefs or another volume mounted there

	BString adminDir(packagesDir);
	adminDir << "/administrative";
	if (mkdir(adminDir.String(), 0755) != 0 && errno != EEXIST)
		return errno;

	BStringList activeFiles;
	BString oldList;
	bool hadList = false;
	status_t status = read_active_files(packagesDir, adminDir, activeFiles,
		oldList, hadList);
	if (status != B_OK)
		return status;

	// Package name -> active file on the target.
	BStringList activeNames;
	PackageLinksList present(100);
	for (int32 i = 0; i < activeFiles.CountStrings(); i++) {
		BPath path(packagesDir.String(), activeFiles.StringAt(i).String());
		BPackageInfo info;
		if (info.ReadFromPackageFile(path.Path()) != B_OK) {
			// Damaged or gone, which is why a person restores R5: the file
			// name says which package it was ("name-version-..."; a package
			// name has no "-").
			BString name(activeFiles.StringAt(i));
			int32 dash = name.FindFirst('-');
			if (dash > 0)
				name.Truncate(dash);
			activeNames.Add(name);
		} else {
			activeNames.Add(info.Name());
			PackageLinks* links = new(std::nothrow) PackageLinks;
			if (links == NULL || !present.AddItem(links)) {
				delete links;
				return B_NO_MEMORY;
			}
			if ((status = links->SetTo(info)) != B_OK)
				return status;
		}
	}

	// The target gets the packages it has, and the ones those require. A
	// requirement that no package here meets does not stop the install: the
	// target may be damaged, and that is why it is installed again.
	PackageLinksList offered(100);
	for (int32 i = 0; i < count; i++) {
		if (packages[i] == NULL)
			return B_BAD_VALUE;
		BPackageInfo info;
		status = info.ReadFromPackageFile(packages[i]);
		if (status != B_OK)
			return status;
		PackageLinks* links = new(std::nothrow) PackageLinks;
		if (links == NULL || !offered.AddItem(links)) {
			delete links;
			return B_NO_MEMORY;
		}
		if ((status = links->SetTo(info)) != B_OK)
			return status;
		links->wanted = (flags & R5_UPDATE_OFFLINE_ADD_MISSING) != 0
			|| activeNames.HasString(links->name);
	}
	BString missing;
	want_required_packages(present, offered, missing);

	BObjectList<OfflinePackage, true> plan;
	off_t needed = 0;
	for (int32 i = 0; i < count; i++) {
		if (!offered.ItemAt(i)->wanted)
			continue;
				// the target does not have it and does not need it
		const BString& name = offered.ItemAt(i)->name;
		int32 index = activeNames.IndexOf(name);

		// The same package twice in the caller's list is installed once.
		bool planned = false;
		for (int32 j = 0; !planned && j < plan.CountItems(); j++)
			planned = plan.ItemAt(j)->name == name;
		if (planned)
			continue;

		OfflinePackage* package = new(std::nothrow) OfflinePackage;
		if (package == NULL || !plan.AddItem(package)) {
			delete package;
			return B_NO_MEMORY;
		}
		package->source = packages[i];
		package->name = name;
		if (index >= 0)
			package->oldFile = activeFiles.StringAt(index);
		status = hash_file(packages[i], package->sha256, &package->size);
		if (status != B_OK)
			return status;

		uint8 oldDigest[kDigestSize];
		off_t oldSize;
		BPath oldPath(packagesDir.String(), package->oldFile.String());
		if (index >= 0
			&& hash_file(oldPath.Path(), oldDigest, &oldSize) == B_OK
			&& oldSize == package->size
			&& memcmp(oldDigest, package->sha256, kDigestSize) == 0) {
			plan.RemoveItem(package, true);
			continue;
				// already this file
		}

		// A name of its own, as on the running system: never the name of a
		// file that is there (packagefs refuses a name in use).
		BPath sourcePath(packages[i]);
		package->newFile = sourcePath.Leaf();
		for (int32 n = 1;; n++) {
			BPath newPath(packagesDir.String(), package->newFile.String());
			bool taken = access(newPath.Path(), F_OK) == 0;
			for (int32 j = 0; !taken && j < plan.CountItems() - 1; j++)
				taken = plan.ItemAt(j)->newFile == package->newFile;
			if (!taken)
				break;
			package->newFile.SetToFormat("%s-r5u%" B_PRId32 "-%ld.hpkg",
				package->name.String(), n, (long)time(NULL));
		}
		needed += package->size;
	}

	if (plan.IsEmpty())
		return B_OK;

	fs_info volumeInfo;
	if (fs_stat_dev(targetDevice, &volumeInfo) == 0
		&& volumeInfo.free_blocks * volumeInfo.block_size
			< needed + kRoomMargin) {
		return B_DEVICE_FULL;
	}

	// 1. The new files, under names that are not active yet.
	for (int32 i = 0; i < plan.CountItems(); i++) {
		OfflinePackage* package = plan.ItemAt(i);
		BPath target(packagesDir.String(), package->newFile.String());
		BString partial(target.Path());
		partial << ".part";
		unlink(partial.String());
		status = copy_file(package->source.String(), partial.String());
		uint8 digest[kDigestSize];
		off_t size;
		if (status == B_OK)
			status = hash_file(partial.String(), digest, &size);
		if (status == B_OK && (size != package->size
				|| memcmp(digest, package->sha256, kDigestSize) != 0)) {
			status = B_BAD_DATA;
				// the source changed while it was copied
		}
		if (status == B_OK && rename(partial.String(), target.Path()) != 0)
			status = errno;
		if (status != B_OK) {
			unlink(partial.String());
			remove_new_files(plan, i, packagesDir);
			return status;
		}
		// an update of R5's own; without the mark it is only not known
		BPackageKit::BPrivate::PackageSource::SetToR5(target.Path());
	}

	// 2. The state folder with the old list, named as package_daemon names
	// it (CommitTransactionHandler::_CreateOldStateDirectory()).
	time_t stateTime = time(NULL);
	BPath listPath(adminDir.String(), kActivationFile);
	if (hadList && stat(listPath.Path(), &st) == 0)
		stateTime = st.st_mtime;
	struct tm when;
	BString baseName;
	if (localtime_r(&stateTime, &when) != NULL) {
		baseName.SetToFormat("state_%d-%02d-%02d_%02d:%02d:%02d",
			1900 + when.tm_year, when.tm_mon + 1, when.tm_mday, when.tm_hour,
			when.tm_min, when.tm_sec);
	} else
		baseName = "state";
	BString stateName(baseName);
	BPath statePath;
	for (int32 unique = 1;; unique++) {
		statePath.SetTo(adminDir.String(), stateName.String());
		if (mkdir(statePath.Path(), 0755) == 0)
			break;
		if (errno != EEXIST || unique > 1000) {
			status = errno;
			remove_new_files(plan, plan.CountItems(), packagesDir);
			return status;
		}
		stateName.SetToFormat("%s-%" B_PRId32, baseName.String(), unique);
	}
	BPath stateList(statePath.Path(), kActivationFile);
	status = write_text_file(stateList.Path(), oldList);
	if (status != B_OK) {
		remove_flat_directory(statePath.Path());
		remove_new_files(plan, plan.CountItems(), packagesDir);
		return status;
	}

	// 3. The new list, in one rename.
	BString newList;
	for (int32 i = 0; i < activeFiles.CountStrings(); i++) {
		BString file = activeFiles.StringAt(i);
		for (int32 j = 0; j < plan.CountItems(); j++) {
			if (plan.ItemAt(j)->oldFile == file) {
				file = plan.ItemAt(j)->newFile;
				break;
			}
		}
		newList << file << '\n';
	}
	for (int32 i = 0; i < plan.CountItems(); i++) {
		if (plan.ItemAt(i)->oldFile.IsEmpty())
			newList << plan.ItemAt(i)->newFile << '\n';
	}
	BString partialList(listPath.Path());
	partialList << ".part";
	status = write_text_file(partialList.String(), newList);
	if (status == B_OK && rename(partialList.String(), listPath.Path()) != 0)
		status = errno;
	if (status != B_OK) {
		unlink(partialList.String());
		remove_flat_directory(statePath.Path());
		remove_new_files(plan, plan.CountItems(), packagesDir);
		return status;
	}

	// 4. The new set is active. The old files go into the state folder; one
	// that does not stays in system/packages, where the loader also looks
	// for an old state's packages.
	for (int32 i = 0; i < plan.CountItems(); i++) {
		const BString& oldFile = plan.ItemAt(i)->oldFile;
		if (oldFile.IsEmpty())
			continue;
				// it came new
		BPath from(packagesDir.String(), oldFile.String());
		BPath to(statePath.Path(), oldFile.String());
		if ((flags & R5_UPDATE_OFFLINE_KEEP_OLD_STATE) != 0)
			rename(from.Path(), to.Path());
		else
			unlink(from.Path());
	}
	if ((flags & R5_UPDATE_OFFLINE_KEEP_OLD_STATE) == 0)
		remove_flat_directory(statePath.Path());
	else if (oldState != NULL && oldStateSize > 0)
		strlcpy(oldState, stateName.String(), oldStateSize);

	sync();
	if (_replaced != NULL)
		*_replaced = plan.CountItems();
	return B_OK;
}
