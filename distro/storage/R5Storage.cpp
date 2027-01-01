/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5Storage.h"

#include <errno.h>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <CopyEngine.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <fs_info.h>
#include <Path.h>


// The standard folders, by r5_user_folder (R5Storage.h). Index 0 is not a
// folder.
static const char* const kUserFolders[] = {
	NULL,
	"Documents",
	"Pictures",
	"Videos",
	"Downloads",
	"Music"
};
static const int32 kUserFolderCount
	= sizeof(kUserFolders) / sizeof(kUserFolders[0]);


/*!	A folder that is opened and belongs to the account: never one that
	belongs to someone else, wherever a link pointed.
*/
static bool
owned_by(const BDirectory& folder, uid_t owner)
{
	uid_t folderOwner;
	return folder.InitCheck() == B_OK && folder.GetOwner(&folderOwner) == B_OK
		&& folderOwner == owner;
}


/*!	The folder "name" in a person's home: r5_find_documents_directory() and
	r5_find_user_folder().
*/
static status_t
find_home_folder(const char* name, BPath* path, bool create, uid_t user)
{
	if (name == NULL || path == NULL)
		return B_BAD_VALUE;

	// The home: find_directory() for the person this program runs as, the
	// passwd entry for an account a service works for.
	bool forAccount = user != R5_CURRENT_USER;
	gid_t group = 0;
	BPath homePath;
	status_t status;
	if (forAccount) {
		struct passwd* account = getpwuid(user);
		if (account == NULL || account->pw_dir == NULL
			|| account->pw_dir[0] == '\0')
			return B_NAME_NOT_FOUND;
		group = account->pw_gid;
		status = homePath.SetTo(account->pw_dir);
	} else
		status = find_directory(B_USER_DIRECTORY, &homePath);
	if (status != B_OK)
		return status;

	// The home, then the folder in it, each checked to belong to the account
	// once it is open.
	BDirectory home(homePath.Path());
	status = home.InitCheck();
	if (status != B_OK)
		return status;
	if (forAccount && !owned_by(home, user))
		return B_PERMISSION_DENIED;

	BDirectory folder;
	status = folder.SetTo(&home, name);
	if (status == B_ENTRY_NOT_FOUND && create) {
		status = home.CreateDirectory(name, &folder);
		if (status == B_OK) {
			if (forAccount) {
				folder.SetOwner(user);
				folder.SetGroup(group);
			}
			folder.SetPermissions(S_IRWXU);
		} else if (status == B_FILE_EXISTS) {
			// Made by someone else in the meantime.
			status = folder.SetTo(&home, name);
		}
	}
	if (status != B_OK)
		return status;
	if (forAccount && !owned_by(folder, user))
		return B_PERMISSION_DENIED;

	// The folder that was opened, also when it is a link.
	BEntry entry;
	status = folder.GetEntry(&entry);
	if (status != B_OK)
		return status;
	return path->SetTo(&entry);
}


status_t
r5_find_documents_directory(BPath* path, bool create, uid_t user)
{
	return find_home_folder(r5_user_folder_name(R5_USER_DOCUMENTS_FOLDER),
		path, create, user);
}


bool
r5_is_external_disk(const BDiskDevice* device)
{
	if (device == NULL)
		return false;
	BPath devicePath;
	if (device->GetPath(&devicePath) != B_OK || devicePath.Path() == NULL)
		return false;

	// "/dev/disk/usb/0/0/raw" -> "/dev/disk/usb/0/0/"
	BString directory(devicePath.Path());
	int32 slash = directory.FindLast('/');
	if (slash < 0)
		return false;
	directory.Truncate(slash + 1);

	// Never the disk R5 started from; when that is not known, no disk is
	// taken for an external one.
	fs_info bootInfo;
	dev_t bootDevice = dev_for_path("/boot");
	if (bootDevice < 0 || fs_stat_dev(bootDevice, &bootInfo) != 0)
		return false;
	if (strncmp(bootInfo.device_name, directory.String(),
			directory.Length()) == 0) {
		return false;
	}

	return device->IsRemovableMedia()
		|| directory.StartsWith("/dev/disk/usb/")
		|| directory.StartsWith("/dev/disk/mmc/");
}


bool
r5_update_old_home_path(BString& path)
{
	static const char* kOldHome = "/boot/home";
	const int32 oldLength = (int32)strlen(kOldHome);
	if (!path.StartsWith(kOldHome)
		|| (path.Length() > oldLength && path.ByteAt(oldLength) != '/'))
		return false;
	BString rest(path.String() + oldLength);
	// Extended 10 Dec 2026, before the first release (owner): the shared
	// folder moved from /boot/home/Shared to /boot/home/users/Shared, and
	// the old place is no link.
	if (rest == "/Shared" || rest.StartsWith("/Shared/")) {
		BString updated("/boot/home/users");
		updated << rest;
		path = updated;
		return true;
	}
	if (rest == "/users" || rest.StartsWith("/users/"))
		return false;

	BPath home;
	if (find_directory(B_USER_DIRECTORY, &home) != B_OK
		|| strcmp(home.Path(), kOldHome) == 0)
		return false;
	BString updated(home.Path());
	updated << rest;
	path = updated;
	return true;
}


const char*
r5_user_folder_name(r5_user_folder folder)
{
	if ((int32)folder < 1 || (int32)folder >= kUserFolderCount)
		return NULL;
	return kUserFolders[folder];
}


status_t
r5_find_user_folder(r5_user_folder folder, BPath* path, bool create,
	uid_t user)
{
	const char* name = r5_user_folder_name(folder);
	if (name == NULL)
		return B_BAD_VALUE;
	return find_home_folder(name, path, create, user);
}


status_t
r5_install_file(const char* sourcePath, const char* targetDirectory,
	const char* targetName)
{
	if (sourcePath == NULL || sourcePath[0] == '\0'
		|| targetDirectory == NULL || targetDirectory[0] == '\0'
		|| targetName == NULL || targetName[0] == '\0'
		|| strchr(targetName, '/') != NULL) {
		return B_BAD_VALUE;
	}

	BDirectory target(targetDirectory);
	status_t status = target.InitCheck();
	if (status != B_OK)
		return status;

	BEntry sourceEntry(sourcePath, true);
	status = sourceEntry.InitCheck();
	if (status != B_OK)
		return status;

	BPath resolvedSource;
	status = sourceEntry.GetPath(&resolvedSource);
	if (status != B_OK)
		return status;

	BPath destPath(targetDirectory, targetName);
	status = destPath.InitCheck();
	if (status != B_OK)
		return status;

	if (strcmp(resolvedSource.Path(), destPath.Path()) == 0)
		return B_OK;

	// Move atomically when on the same volume and source is writable.
	status = sourceEntry.MoveTo(&target, targetName, true);
	if (status == B_OK)
		return B_OK;

	// Copy into a hidden temporary file inside targetDirectory (leading dot so
	// directory watchers such as BTranslatorRoster ignore it while copying),
	// then atomically rename over the destination.
	BString tempName;
	int32 pid = (int32)getpid();
	tempName.SetToFormat(".%s.tmp.%" B_PRId32, targetName, pid);
	if (target.Contains(tempName.String())) {
		for (int32 attempt = 1; attempt < 1000; attempt++) {
			tempName.SetToFormat(".%s.tmp.%" B_PRId32 ".%" B_PRId32,
				targetName, pid, attempt);
			if (!target.Contains(tempName.String()))
				break;
		}
	}

	BPath tempPath(targetDirectory, tempName.String());
	status = tempPath.InitCheck();
	if (status != B_OK)
		return status;

	status = BPrivate::BCopyEngine(BPrivate::BCopyEngine::UNLINK_DESTINATION)
		.CopyEntry(resolvedSource.Path(), tempPath.Path());
	if (status != B_OK) {
		unlink(tempPath.Path());
		return status;
	}

	if (rename(tempPath.Path(), destPath.Path()) != 0) {
		status = errno != 0 ? errno : B_ERROR;
		unlink(tempPath.Path());
		return status;
	}

	return B_OK;
}


status_t
r5_save_file(const char* path, const void* data, size_t size, mode_t mode)
{
	if (path == NULL || path[0] == '\0' || (data == NULL && size > 0))
		return B_BAD_VALUE;

	BEntry entry(path, true);
	BPath target;
	status_t status = entry.GetPath(&target);
	if (status != B_OK)
		return status;
	BPath folder;
	status = target.GetParent(&folder);
	if (status != B_OK)
		return status;

	struct stat st;
	const bool replaces = stat(target.Path(), &st) == 0;
	if (replaces) {
		if (!S_ISREG(st.st_mode))
			return B_BAD_VALUE;
		mode = st.st_mode & 07777;
	}

	// mkstemp() gives a file that only this program has, mode 0600
	BString temporary;
	temporary.SetToFormat("%s/.%s.XXXXXX", folder.Path(), target.Leaf());
	char* name = temporary.LockBuffer(temporary.Length() + 1);
	if (name == NULL)
		return B_NO_MEMORY;
	const int fd = mkstemp(name);
	const int error = errno;
	temporary.UnlockBuffer();
	if (fd < 0)
		return error;

	const uint8* bytes = static_cast<const uint8*>(data);
	size_t left = size;
	while (status == B_OK && left > 0) {
		const ssize_t written = write(fd, bytes, left);
		if (written > 0) {
			bytes += written;
			left -= written;
		} else if (written == 0)
			status = B_IO_ERROR;
		else if (errno != EINTR)
			status = errno;
	}
	// A service that saves somebody's file leaves it theirs. Another program
	// may not give a file away; then it is the caller's, as a new file is.
	if (status == B_OK && replaces)
		(void)fchown(fd, st.st_uid, st.st_gid);
	if (status == B_OK && fchmod(fd, mode) != 0)
		status = errno;
	if (status == B_OK && fsync(fd) != 0)
		status = errno;
	close(fd);
	if (status == B_OK && rename(temporary.String(), target.Path()) != 0)
		status = errno;
	if (status != B_OK)
		unlink(temporary.String());
	return status;
}
