/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "R5CopyRules.h"

#include <string.h>


/*!	The list of WorkerThread::EntryFilter's constructor, in its order;
	kPackagesDirectoryPath and kSourcesDirectoryPath are "_packages_" and
	"_sources_" (InstallerDefs.cpp).
*/
static const char* const kIgnorePaths[] = {
	"_packages_",
	"_sources_",
	"rr_moved",
	"boot.catalog",
	"haiku-boot-floppy.image",
	"system/var/swap",
	"system/var/shared_memory",
	"system/var/log/syslog",
	"system/var/log/syslog.old",
	"system/settings/ssh/ssh_host_ecdsa_key",
	"system/settings/ssh/ssh_host_ecdsa_key.pub",
	"system/settings/ssh/ssh_host_ed25519_key",
	"system/settings/ssh/ssh_host_ed25519_key.pub",
	"system/settings/ssh/ssh_host_rsa_key",
	"system/settings/ssh/ssh_host_rsa_key.pub",
	// The marker of the live medium (Try R5).
	"system/settings/r5-live-medium",
	// Installer audit H2: the Try R5 session does not come along.
	"system/settings/r5-machine-unlock",
	"system/settings/r5-desktop-session",
	"system/settings/r5-desktop-sessions",
	"system/settings/r5-guest-enabled",
	"system/settings/r5-guest-uid",
	"system/settings/r5-home-owner",
	"system/settings/network/ipv6_privacy_key",
	"system/settings/x-vnd.Haiku-Login/Shelf",
	NULL
};

// Folders that come along empty.
static const char* const kEmptyFolders[] = {
	"system/var/log",
	"system/var/run",
	"system/var/root",
	"system/var/r5-archives",
	"system/cache/tmp",
	NULL
};

// What of /boot/home comes along: Shared, and the image account's home
// with its folders and the person's language and keyboard.
static const char* const kHomeKept[] = {
	"home/users",
	"home/users/Shared",
	"home/users/user",
	"home/users/user/Desktop",
	"home/users/user/mail",
	"home/users/user/config",
	"home/users/user/config/cache",
	"home/users/user/config/settings",
	"home/users/user/config/settings/Locale settings",
	"home/users/user/config/settings/Key_map",
	"home/users/user/config/var",
	"home/users/user/config/non-packaged",
	NULL
};


R5CopyRules::R5CopyRules()
{
	for (int i = 0; kIgnorePaths[i] != NULL; i++)
		fIgnorePaths.insert(kIgnorePaths[i]);
	for (int i = 0; kEmptyFolders[i] != NULL; i++)
		fEmptyFolders.insert(kEmptyFolders[i]);
	for (int i = 0; kHomeKept[i] != NULL; i++)
		fHomeKept.insert(kHomeKept[i]);
}


void
R5CopyRules::Ignore(const char* path)
{
	fIgnorePaths.insert(path);
}


bool
R5CopyRules::ShouldCopy(const char* path, r5_copy_entry_type type,
	const char* linkTarget, StaticDNSHook isStaticDNS, void* cookie,
	const char** _reason) const
{
	const char* reason = NULL;
	std::string entryPath(path);

	if (type == R5_COPY_SPECIAL)
		reason = "it is a special file";
	else if (fIgnorePaths.find(entryPath) != fIgnorePaths.end())
		reason = "it is on the list of paths left out";
	else {
		std::string::size_type slash = entryPath.rfind('/');
		if (slash != std::string::npos
			&& fEmptyFolders.find(entryPath.substr(0, slash))
				!= fEmptyFolders.end()) {
			reason = "its folder comes along empty";
		} else if (entryPath.compare(0, 5, "home/") == 0
			&& !_IsKeptInHome(entryPath, type, linkTarget)) {
			reason = "it belongs to the live session";
		} else if (entryPath == "system/settings/network/resolv.conf"
			&& (isStaticDNS == NULL || !isStaticDNS(cookie))) {
			reason = "DHCP wrote it in the live session";
		}
	}

	if (_reason != NULL)
		*_reason = reason;
	return reason == NULL;
}


bool
R5CopyRules::_IsKeptInHome(const std::string& path, r5_copy_entry_type type,
	const char* linkTarget) const
{
	if (fHomeKept.find(path) != fHomeKept.end())
		return true;

	// The folders of Haiku's non-packaged tree, not what was installed in
	// them.
	static const char kNonPackaged[] = "home/users/user/config/non-packaged/";
	if (type == R5_COPY_DIRECTORY
		&& path.compare(0, sizeof(kNonPackaged) - 1, kNonPackaged) == 0) {
		return true;
	}

	// The links the image puts on the Desktop point into the system.
	static const char kDesktop[] = "home/users/user/Desktop/";
	if (type == R5_COPY_LINK
		&& path.compare(0, sizeof(kDesktop) - 1, kDesktop) == 0) {
		return linkTarget != NULL
			&& strncmp(linkTarget, "/boot/system/", 13) == 0;
	}
	return false;
}
