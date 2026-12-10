/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5Storage.h"

#include <pwd.h>
#include <string.h>
#include <sys/stat.h>

#include <Directory.h>
#include <DiskDevice.h>
#include <Entry.h>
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
