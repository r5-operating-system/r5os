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


static const char* kDocuments = "Documents";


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


status_t
r5_find_documents_directory(BPath* path, bool create, uid_t user)
{
	if (path == NULL)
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

	// The home, then Documents in it, each checked to belong to the account
	// once it is open.
	BDirectory home(homePath.Path());
	status = home.InitCheck();
	if (status != B_OK)
		return status;
	if (forAccount && !owned_by(home, user))
		return B_PERMISSION_DENIED;

	BDirectory documents;
	status = documents.SetTo(&home, kDocuments);
	if (status == B_ENTRY_NOT_FOUND && create) {
		status = home.CreateDirectory(kDocuments, &documents);
		if (status == B_OK) {
			if (forAccount) {
				documents.SetOwner(user);
				documents.SetGroup(group);
			}
			documents.SetPermissions(S_IRWXU);
		} else if (status == B_FILE_EXISTS) {
			// Made by someone else in the meantime.
			status = documents.SetTo(&home, kDocuments);
		}
	}
	if (status != B_OK)
		return status;
	if (forAccount && !owned_by(documents, user))
		return B_PERMISSION_DENIED;

	// The folder that was opened, also when Documents is a link.
	BEntry entry;
	status = documents.GetEntry(&entry);
	if (status != B_OK)
		return status;
	return path->SetTo(&entry);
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
