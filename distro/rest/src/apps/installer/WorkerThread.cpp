/*
 * Copyright 2009, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2005-2008, Jérôme DUVAL.
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */

#include "WorkerThread.h"

#include <errno.h>
#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <string.h>
// SPDX-SnippetEnd

#include <set>
#include <string>
#include <strings.h>

#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <DiskDeviceTypes.h>
#include <FindDirectory.h>
#include <fs_index.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <List.h>
// SPDX-SnippetEnd
#include <Locale.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Volume.h>
// SPDX-SnippetEnd
#include <VolumeRoster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
#include <R5Security.h>
#include <new>
#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <image.h>
#include <sys/stat.h>
#include <R5RecoveryPartition.h>
#include <R5Storage.h>

#include "DiskList.h"
#include "DiskPreparation.h"
#include "InstallAccounts.h"
#include "InstallLog.h"
#include "InstallSettings.h"
#include "LoaderInstall.h"
#include "PartitionTools.h"
// SPDX-SnippetEnd

#include "AutoLocker.h"
#include "CopyEngine.h"
#include "InstallerDefs.h"
#include "ProgressReporter.h"
#include "StringForSize.h"
#include "UnzipEngine.h"


#define B_TRANSLATION_CONTEXT "InstallProgress"


//#define COPY_TRACE
#ifdef COPY_TRACE
#define CALLED() 		printf("CALLED %s\n",__PRETTY_FUNCTION__)
#define ERR2(x, y...)	fprintf(stderr, "WorkerThread: "x" %s\n", y, strerror(err))
#define ERR(x)			fprintf(stderr, "WorkerThread: "x" %s\n", strerror(err))
#else
#define CALLED()
#define ERR(x)
#define ERR2(x, y...)
#endif

const char BOOT_PATH[] = "/boot";

// #pragma mark - WorkerThread


class WorkerThread::EntryFilter : public CopyEngine::EntryFilter {
public:
	EntryFilter(const char* sourceDirectory, const char* targetDirectory)
		:
		fIgnorePaths(),
		fSourceDevice(-1)
	{
		try {
			fIgnorePaths.insert(kPackagesDirectoryPath);
			fIgnorePaths.insert(kSourcesDirectoryPath);
			fIgnorePaths.insert("rr_moved");
			fIgnorePaths.insert("boot.catalog");
			fIgnorePaths.insert("haiku-boot-floppy.image");
			fIgnorePaths.insert("system/var/swap");
			fIgnorePaths.insert("system/var/shared_memory");
			fIgnorePaths.insert("system/var/log/syslog");
			fIgnorePaths.insert("system/var/log/syslog.old");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_ecdsa_key");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_ecdsa_key.pub");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_ed25519_key");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_ed25519_key.pub");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_rsa_key");
			fIgnorePaths.insert("system/settings/ssh/ssh_host_rsa_key.pub");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Accounts step 5: the marker of the live medium (Try R5). An
			// installed R5 is not the live medium.
			fIgnorePaths.insert("system/settings/r5-live-medium");
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Installer audit H2 (docs/reviews/SECURITY-AUDIT-INSTALLER-
			// 2026-12.md): the new disk starts fresh, not with the Try R5
			// session. The grants of the administrator prompt, the
			// session and guest files, and the marker of the old home walk.
			static const char* const kSessionFiles[] = {
				"system/settings/r5-machine-unlock",
				"system/settings/r5-desktop-session",
				"system/settings/r5-desktop-sessions",
				"system/settings/r5-guest-enabled",
				"system/settings/r5-guest-uid",
				"system/settings/r5-home-owner",
				// The installed R5 makes its own network keys at its first
				// start: the IPv6 privacy key (SLAACClient, RFC 7217) is
				// made again when it is missing. The DNS servers net_server
				// wrote from DHCP are left out in ShouldCopyEntry().
				"system/settings/network/ipv6_privacy_key",
				// The replicants on the Try R5 sign-in screen; Login makes
				// an empty shelf at its first start.
				"system/settings/x-vnd.Haiku-Login/Shelf",
				NULL
			};
			for (int i = 0; kSessionFiles[i] != NULL; i++)
				fIgnorePaths.insert(kSessionFiles[i]);

			// Folders that come along empty: logs, run files, temporary
			// files (the installer log is in system/cache/tmp), the
			// mounts of archives, and root's home.
			static const char* const kEmptyFolders[] = {
				"system/var/log",
				"system/var/run",
				"system/var/root",
				"system/var/r5-archives",
				"system/cache/tmp",
				NULL
			};
			for (int i = 0; kEmptyFolders[i] != NULL; i++)
				fEmptyFolders.insert(kEmptyFolders[i]);

			// /boot/home: Shared (home/users/Shared since 10 Dec 2026; Login
			// moves an old home/Shared there), and the home of the
			// image's account (home/users/user, home layout of 9 Dec 2026)
			// with the image's folders, and of the files only the person's
			// language and keyboard (r5_carry_settings() takes them too).
			// sudo_server gives that folder the new name. Everything else
			// the live session wrote (browser, mail, shell history, ~/.ssh,
			// Desktop files) and the homes of the people made on the
			// medium (their account lines are left out by sudo_server,
			// kMsgSudoInstallAccount) stay on the medium. Folders under
			// these come along empty. The kernel driver settings are in
			// system/settings now.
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
			for (int i = 0; kHomeKept[i] != NULL; i++)
				fHomeKept.insert(kHomeKept[i]);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

			// Issue #68: never overwrite existing accounts or password hashes
			// when reinstalling onto a disk that already has them.
			if (targetDirectory != NULL) {
				static const char* const kPreserve[] = {
					"system/settings/etc/passwd",
					"system/settings/etc/group",
					"system/settings/etc/shadow",
					NULL
				};
				for (int i = 0; kPreserve[i] != NULL; i++) {
					BPath existing(targetDirectory, kPreserve[i]);
					struct stat existStat;
					if (existing.InitCheck() == B_OK
						&& lstat(existing.Path(), &existStat) == 0) {
						fIgnorePaths.insert(kPreserve[i]);
					}
				}
			}
// SPDX-SnippetEnd

			fPackageFSRootPaths.insert("system");
		} catch (std::bad_alloc&) {
		}

		struct stat st;
		if (stat(sourceDirectory, &st) == 0)
			fSourceDevice = st.st_dev;
	}

	virtual bool ShouldCopyEntry(const BEntry& entry, const char* path,
		const struct stat& statInfo) const
	{
		if (S_ISBLK(statInfo.st_mode) || S_ISCHR(statInfo.st_mode)
				|| S_ISFIFO(statInfo.st_mode) || S_ISSOCK(statInfo.st_mode)) {
			printf("skipping '%s', it is a special file.\n", path);
			return false;
		}

		if (fIgnorePaths.find(path) != fIgnorePaths.end()) {
			printf("ignoring '%s'.\n", path);
			return false;
		}

		if (statInfo.st_dev != fSourceDevice) {
			// Allow that only for the root of the packagefs mounts, since
			// those contain directories that shine through from the
			// underlying volume.
			if (fPackageFSRootPaths.find(path) == fPackageFSRootPaths.end())
				return false;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		std::string entryPath(path);
		std::string::size_type slash = entryPath.rfind('/');
		if (slash != std::string::npos
			&& fEmptyFolders.find(entryPath.substr(0, slash))
				!= fEmptyFolders.end()) {
			printf("leaving out '%s', its folder comes along empty.\n", path);
			return false;
		}
		if (entryPath.compare(0, 5, "home/") == 0
			&& !_IsKeptInHome(entry, entryPath, statInfo)) {
			printf("leaving out '%s', it belongs to the live session.\n",
				path);
			return false;
		}
		if (entryPath == "system/settings/network/resolv.conf"
			&& !_IsStaticResolvConf(entry)) {
			printf("leaving out '%s', DHCP wrote it in the live session.\n",
				path);
			return false;
		}
// SPDX-SnippetEnd

		return true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// One more path, relative to the source, that is not copied: the
	// recovery copy and Erase leave out a few files of their own
	// (WorkerThread::_CopySystem()).
	void Ignore(const char* path)
	{
		try {
			fIgnorePaths.insert(path);
		} catch (std::bad_alloc&) {
		}
	}
// SPDX-SnippetEnd

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// DNS servers the person typed in Settings (Connections) carry the line
	// "# Static DNS Only", which net_server keeps (NetServer.cpp). Those
	// come along; servers from DHCP or IPv6 RDNSS belong to the network the
	// live session was on, and the installed R5 asks again.
	bool _IsStaticResolvConf(const BEntry& entry) const
	{
		BPath resolvPath;
		if (entry.GetPath(&resolvPath) != B_OK)
			return false;
		FILE* file = fopen(resolvPath.Path(), "r");
		if (file == NULL)
			return false;
		bool isStatic = false;
		char line[256];
		while (fgets(line, sizeof(line), file) != NULL) {
			if (strncmp(line, "# Static DNS Only", 17) == 0) {
				isStatic = true;
				break;
			}
		}
		fclose(file);
		return isStatic;
	}

	bool _IsKeptInHome(const BEntry& entry, const std::string& path,
		const struct stat& statInfo) const
	{
		if (fHomeKept.find(path) != fHomeKept.end())
			return true;
		// The folders of Haiku's non-packaged tree (common-tail), not
		// what was installed in them.
		static const char kNonPackaged[]
			= "home/users/user/config/non-packaged/";
		if (S_ISDIR(statInfo.st_mode)
			&& path.compare(0, sizeof(kNonPackaged) - 1, kNonPackaged) == 0) {
			return true;
		}
		// The links the image puts on the Desktop point into the system.
		static const char kDesktop[] = "home/users/user/Desktop/";
		if (S_ISLNK(statInfo.st_mode)
			&& path.compare(0, sizeof(kDesktop) - 1, kDesktop) == 0) {
			BPath linkPath;
			char target[B_PATH_NAME_LENGTH];
			if (entry.GetPath(&linkPath) != B_OK)
				return false;
			ssize_t length = readlink(linkPath.Path(), target,
				sizeof(target) - 1);
			if (length <= 0)
				return false;
			target[length] = '\0';
			return strncmp(target, "/boot/system/", 13) == 0;
		}
		return false;
	}
// SPDX-SnippetEnd

	typedef std::set<std::string> StringSet;

			StringSet			fIgnorePaths;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			StringSet			fEmptyFolders;
			StringSet			fHomeKept;
// SPDX-SnippetEnd
			StringSet			fPackageFSRootPaths;
			dev_t				fSourceDevice;
};


// #pragma mark - WorkerThread


WorkerThread::WorkerThread(const BMessenger& owner)
	:
	BLooper("copy_engine"),
	fOwner(owner),
	fCancelSemaphore(-1)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fRefusal = R5_REFUSAL_OTHER;
	// SPDX-SnippetEnd
	Run();
}


void
WorkerThread::MessageReceived(BMessage* message)
{
	CALLED();

	switch (message->what) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case MSG_R5_START_INSTALL:
			_PerformR5Install(*message);
			// The password was only needed for the account step.
			BSecurityKit::BSecureBuffer::WipeMessageField(*message,
				"password");
			break;
		case MSG_R5_START_ERASE:
			_PerformR5Erase(*message);
			break;
// SPDX-SnippetEnd

		default:
			BLooper::MessageReceived(message);
	}
}


// #pragma mark -


status_t
WorkerThread::_WriteBootSector(BPath &path)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Each step names itself the same way (owner, 8 Dec 2026).
	_SetStatusMessage(B_TRANSLATE("Installing bootloader"));
	// makebootable by its full path, without a shell or a PATH lookup: the
	// installer runs as root (installer security audit L7).
	BPath makebootable;
	status_t status = find_directory(B_SYSTEM_BIN_DIRECTORY, &makebootable);
	if (status == B_OK)
		status = makebootable.Append("makebootable");
	if (status != B_OK)
		return status;
	const char* args[] = { makebootable.Path(), path.Path(), NULL };
	thread_id thread = load_image(2, args, (const char**)environ);
	if (thread < 0)
		return thread;
	status = resume_thread(thread);
	if (status != B_OK) {
		kill_thread(thread);
		return status;
	}
	status_t exitStatus = B_ERROR;
	status = wait_for_thread(thread, &exitStatus);
	if (status != B_OK)
		return status;
	return exitStatus == 0 ? B_OK : B_ERROR;
	// SPDX-SnippetEnd
}


status_t
WorkerThread::_LaunchFinishScript(BPath &path)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	_SetStatusMessage(B_TRANSLATE("Finishing installation"));
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The same steps as Haiku's shell commands, done directly: no shell
	// and no PATH lookup as root (installer security audit L7).
	BPath cache(path.Path(), "system/cache/tmp");
	status_t status = create_directory(cache.Path(), 0755);
	if (status != B_OK)
		return status;
	BPath administrative(path.Path(), "system/packages/administrative");
	status = create_directory(administrative.Path(), 0755);
	if (status != B_OK)
		return status;

	// Ask for first boot processing of all the packages copied into the new
	// installation, since by just copying them the normal package processing
	// isn't done.  package_daemon will detect the magic file and do it.
	BPath firstBoot(administrative.Path(), "FirstBootProcessingNeeded");
	static const char* kFirstBoot = "First Boot written by Installer.\n";
	status = r5_admin_replace_file(firstBoot.Path(), kFirstBoot,
		strlen(kFirstBoot), 0644);
	if (status != B_OK)
		return status;

	// "rm -f": the entry itself, also a link; no error when it is not there.
	// Every person is in home/users (home layout, 9 Dec 2026); the image's
	// account already has the name chosen in the installer here.
	BDirectory users(BPath(path.Path(), "home/users").Path());
	BEntry home;
	while (users.InitCheck() == B_OK && users.GetNextEntry(&home) == B_OK) {
		// Only the homes, not the shared folder next to them (10 Dec 2026).
		BString name(R5_ACCOUNT_HOMES_PATH "/");
		name << home.Name();
		if (!r5_admin_is_account_home(name.String()))
			continue;
		BPath homePath;
		if (home.GetPath(&homePath) != B_OK)
			continue;
		BPath installerLink(homePath.Path(), "Desktop/Installer");
		BEntry entry(installerLink.Path());
		if (entry.Exists()) {
			status = entry.Remove();
			if (status != B_OK)
				return status;
		}
	}
	return B_OK;
	// SPDX-SnippetEnd
}


status_t
WorkerThread::_MirrorIndices(const BPath& sourceDirectory,
	const BPath& targetDirectory) const
{
	dev_t sourceDevice = dev_for_path(sourceDirectory.Path());
	if (sourceDevice < 0)
		return (status_t)sourceDevice;
	dev_t targetDevice = dev_for_path(targetDirectory.Path());
	if (targetDevice < 0)
		return (status_t)targetDevice;
	DIR* indices = fs_open_index_dir(sourceDevice);
	if (indices == NULL) {
		printf("%s: fs_open_index_dir(): (%d) %s\n", sourceDirectory.Path(),
			errno, strerror(errno));
		// Opening the index directory will fail for example on ISO-Live
		// CDs. The default indices have already been created earlier, so
		// we simply bail.
		return B_OK;
	}
	while (dirent* index = fs_read_index_dir(indices)) {
		if (strcmp(index->d_name, "name") == 0
			|| strcmp(index->d_name, "size") == 0
			|| strcmp(index->d_name, "last_modified") == 0) {
			continue;
		}

		index_info info;
		if (fs_stat_index(sourceDevice, index->d_name, &info) != B_OK) {
			printf("Failed to mirror index %s: fs_stat_index(): (%d) %s\n",
				index->d_name, errno, strerror(errno));
			continue;
		}

		uint32 flags = 0;
			// Flags are always 0 for the moment.
		if (fs_create_index(targetDevice, index->d_name, info.type, flags)
			!= B_OK) {
			if (errno == B_FILE_EXISTS)
				continue;
			printf("Failed to mirror index %s: fs_create_index(): (%d) %s\n",
				index->d_name, errno, strerror(errno));
			continue;
		}
	}
	fs_close_index_dir(indices);
	return B_OK;
}


status_t
WorkerThread::_CreateDefaultIndices(const BPath& targetDirectory) const
{
	dev_t targetDevice = dev_for_path(targetDirectory.Path());
	if (targetDevice < 0)
		return (status_t)targetDevice;

	struct IndexInfo {
		const char* name;
		uint32_t	type;
	};

	const IndexInfo defaultIndices[] = {
		{ "BEOS:APP_SIG", B_STRING_TYPE },
		{ "BEOS:LOCALE_LANGUAGE", B_STRING_TYPE },
		{ "BEOS:LOCALE_SIGNATURE", B_STRING_TYPE },
		{ "_trk/qrylastchange", B_INT32_TYPE },
		{ "_trk/recentQuery", B_INT32_TYPE },
		{ "be:deskbar_item_status", B_STRING_TYPE }
	};

	uint32 flags = 0;
		// Flags are always 0 for the moment.

	for (uint32 i = 0; i < sizeof(defaultIndices) / sizeof(IndexInfo); i++) {
		const IndexInfo& info = defaultIndices[i];
		if (fs_create_index(targetDevice, info.name, info.type, flags)
			!= B_OK) {
			if (errno == B_FILE_EXISTS)
				continue;
			printf("Failed to create index %s: fs_create_index(): (%d) %s\n",
				info.name, errno, strerror(errno));
			return errno;
		}
	}

	return B_OK;
}


status_t
WorkerThread::_ProcessZipPackages(const char* sourcePath,
	const char* targetPath, ProgressReporter* reporter, BList& unzipEngines)
{
	// TODO: Put those in the optional packages list view
	// TODO: Implement mechanism to handle dependencies between these
	// packages. (Selecting one will auto-select others.)
	BPath pkgRootDir(sourcePath, kPackagesDirectoryPath);
	BDirectory directory(pkgRootDir.Path());
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK) {
		char name[B_FILE_NAME_LENGTH];
		if (entry.GetName(name) != B_OK)
			continue;
		int nameLength = strlen(name);
		if (nameLength <= 0)
			continue;
		char* nameExtension = name + nameLength - 4;
		if (strcasecmp(nameExtension, ".zip") != 0)
			continue;
		printf("found .zip package: %s\n", name);

		UnzipEngine* unzipEngine = new(std::nothrow) UnzipEngine(reporter,
			fCancelSemaphore);
		if (unzipEngine == NULL || !unzipEngines.AddItem(unzipEngine)) {
			delete unzipEngine;
			return B_NO_MEMORY;
		}
		BPath path;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// R5: no NULL path to the unzip engine (audit A12).
		status_t ret = entry.GetPath(&path);
		if (ret != B_OK)
			return ret;
		ret = unzipEngine->SetTo(path.Path(), targetPath);
		// SPDX-SnippetEnd
		if (ret != B_OK)
			return ret;

		reporter->AddItems(unzipEngine->ItemsToUncompress(),
			unzipEngine->BytesToUncompress());
	}

	return B_OK;
}


void
WorkerThread::_SetStatusMessage(const char *status)
{
	BMessage msg(MSG_STATUS_MESSAGE);
	msg.AddString("status", status);
	fOwner.SendMessage(&msg);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - R5 installer (docs/design/INSTALLER.md, step 1)


// net_server's services (sshd) on the recovery partition: none run there.
// The installed file is kept next to it, so that Erase puts it back.
static const char* kR5ServicesPath = "system/settings/network/services";
static const char* kR5KeptServicesPath
	= "system/settings/network/services.r5-installed";
// The image's account, which gets its password at the first Sign in.
static const char* kImageLogin = "user";


void
WorkerThread::StartR5Install(const BMessage& choices)
{
	// Executed in window thread.
	BMessage message(choices);
	message.what = MSG_R5_START_INSTALL;
	PostMessage(&message, this);
	BSecurityKit::BSecureBuffer::WipeMessageField(message, "password");
}


void
WorkerThread::StartR5Erase(partition_id partition)
{
	BMessage message(MSG_R5_START_ERASE);
	message.AddInt32("partition", partition);
	PostMessage(&message, this);
}


/*!	True when the person stopped the installation: the window deletes the
	semaphore. While the stop question shows, the window holds it and this
	waits, as the copy engine does.
*/
bool
WorkerThread::_R5Canceled()
{
	if (acquire_sem(fCancelSemaphore) != B_OK)
		return true;
	release_sem(fCancelSemaphore);
	return false;
}


status_t
WorkerThread::_R5Error(status_t error, int32 stage, bool diskChanged)
{
	install_log("Stopped in stage %" B_PRId32 ": %s (disk %s)", stage,
		strerror(error), diskChanged ? "already written" : "unchanged");
	BMessage message(MSG_RESET);
	message.AddInt32("stage", stage);
	message.AddInt32("refusal", fRefusal);
	message.AddBool("disk changed", diskChanged);
	if (error == B_CANCELED)
		message.AddBool("canceled", true);
	else
		message.AddInt32("error", error);
	fOwner.SendMessage(&message);
	return error;
}


// B_OK when the open files hold the same bytes. "buffer" has room for two
// blocks of "blockSize".
static status_t
r5_compare_files(BFile& source, BFile& target, uint8* buffer,
	size_t blockSize, sem_id cancelSemaphore)
{
	while (true) {
		// The window deletes the semaphore when the person stops.
		status_t status = acquire_sem(cancelSemaphore);
		if (status != B_OK)
			return B_CANCELED;
		release_sem(cancelSemaphore);

		ssize_t length = source.Read(buffer, blockSize);
		if (length < 0)
			return (status_t)length;
		ssize_t targetLength = target.Read(buffer + blockSize, blockSize);
		if (targetLength < 0)
			return (status_t)targetLength;
		if (length != targetLength
			|| memcmp(buffer, buffer + blockSize, length) != 0) {
			return B_IO_ERROR;
		}
		if (length == 0)
			return B_OK;
	}
}


/*!	Compares the packages on the new disk with those of the medium: a disk
	that takes a write and gives something else back is found here, not
	when R5 does not start. O_NOCACHE makes BFS drop the file's pages first,
	so this reads the disk and not the memory.
*/
static status_t
r5_compare_packages(const BPath& source, const BPath& target,
	sem_id cancelSemaphore)
{
	static const size_t kBlockSize = 1024 * 1024;
	uint8* buffer = (uint8*)malloc(2 * kBlockSize);
	if (buffer == NULL)
		return B_NO_MEMORY;

	BPath sourceFolder(source.Path(), "system/packages");
	BPath targetFolder(target.Path(), "system/packages");
	BDirectory directory(sourceFolder.Path());
	status_t status = directory.InitCheck();
	int32 count = 0;
	entry_ref ref;
	while (status == B_OK && directory.GetNextRef(&ref) == B_OK) {
		if (!BString(ref.name).EndsWith(".hpkg"))
			continue;
		BPath targetPath(targetFolder.Path(), ref.name);
		BFile sourceFile(&ref, B_READ_ONLY);
		BFile targetFile(targetPath.Path(), B_READ_ONLY | O_NOCACHE);
		status = sourceFile.InitCheck();
		if (status == B_OK)
			status = targetFile.InitCheck();
		if (status == B_OK) {
			status = r5_compare_files(sourceFile, targetFile, buffer,
				kBlockSize, cancelSemaphore);
		}
		if (status != B_OK) {
			install_log("Copy: comparing %s with the medium: %s", ref.name,
				strerror(status));
		}
		count++;
	}
	free(buffer);
	if (status == B_OK) {
		install_log("Copy: %" B_PRId32 " packages on the disk are the same "
			"as on the medium", count);
	}
	return status;
}


/*!	The one copy of the medium: the indices, the files and the zip
	packages. Haiku's _PerformInstall() with its questions and its optional
	packages is gone (lead review, 7 Dec 2026); the R5 window asks first.
*/
status_t
WorkerThread::_CopySystem(const BPath& srcDirectory,
	const BPath& targetDirectory, copy_kind kind)
{
	// An install copies twice, R5 and then the recovery partition, and one
	// bar covers both (InstallerDefs.h); Erase copies once.
	BMessage* progress = new BMessage(MSG_STATUS_MESSAGE);
	progress->AddInt32("part", kind == kCopyRecovery ? 1 : 0);
	progress->AddInt32("parts", kind == kCopyErase ? 1 : 2);
	ProgressReporter reporter(fOwner, progress);
	EntryFilter entryFilter(srcDirectory.Path(), targetDirectory.Path());
	if (kind == kCopyErase) {
		// What only the recovery system has; _PerformR5Erase() puts the
		// installed services file back.
		entryFilter.Ignore(R5_RECOVERY_MARKER);
		entryFilter.Ignore(kR5ServicesPath);
		entryFilter.Ignore(kR5KeptServicesPath);
	}
	CopyEngine engine(&reporter, &entryFilter);
	BList unzipEngines;

	status_t err = _CreateDefaultIndices(targetDirectory);
	if (err == B_OK)
		err = _MirrorIndices(srcDirectory, targetDirectory);
	if (err != B_OK) {
		install_log("Copy: indices: %s", strerror(err));
		return err;
	}

	engine.ResetTargets(srcDirectory.Path());
	err = engine.CollectTargets(srcDirectory.Path(), fCancelSemaphore);
	if (err == B_OK) {
		err = _ProcessZipPackages(srcDirectory.Path(), targetDirectory.Path(),
			&reporter, unzipEngines);
	}
	if (err != B_OK) {
		install_log("Copy: collecting: %s", strerror(err));
		for (int32 i = 0; i < unzipEngines.CountItems(); i++)
			delete reinterpret_cast<UnzipEngine*>(unzipEngines.ItemAtFast(i));
		return err;
	}

	// The target is the root of the new volume; a path on another volume
	// (the boot file system has 0 bytes free) stops here.
	BVolume targetVolume;
	BDirectory targetRoot;
	node_ref targetNode;
	status_t volumeStatus = targetRoot.SetTo(targetDirectory.Path());
	if (volumeStatus == B_OK)
		volumeStatus = targetRoot.GetNodeRef(&targetNode);
	if (volumeStatus == B_OK)
		volumeStatus = targetVolume.SetTo(targetNode.device);
	if (volumeStatus == B_OK) {
		BDirectory volumeRoot;
		node_ref volumeRootNode;
		volumeStatus = targetVolume.GetRootDirectory(&volumeRoot);
		if (volumeStatus == B_OK)
			volumeStatus = volumeRoot.GetNodeRef(&volumeRootNode);
		if (volumeStatus == B_OK && volumeRootNode != targetNode)
			volumeStatus = B_BAD_VALUE;
	}
	if (volumeStatus != B_OK) {
		install_log("Copy: %s is not the root of a volume: %s",
			targetDirectory.Path(), strerror(volumeStatus));
		for (int32 i = 0; i < unzipEngines.CountItems(); i++)
			delete reinterpret_cast<UnzipEngine*>(unzipEngines.ItemAtFast(i));
		return volumeStatus;
	}
	install_log("Copy: %s, volume %" B_PRIdDEV ", %" B_PRIdOFF
		" bytes free", targetDirectory.Path(), targetNode.device,
		targetVolume.FreeBytes());

	// An install writes the new disk's shadow file first, with every
	// account that has no password locked, and the copy leaves it alone.
	// So at no moment of the copy, nor after a crash or a power cut in it
	// or before the account step, does the disk hold an administrator
	// without a password, whom the first person at Sign in could give one
	// (installer security audit L6). The account step sets the password.
	if (kind == kCopyInstall) {
		err = r5_write_locked_shadow(srcDirectory, targetDirectory);
		install_log("Copy: shadow with empty passwords locked: %s",
			strerror(err));
		if (err != B_OK) {
			for (int32 i = 0; i < unzipEngines.CountItems(); i++) {
				delete reinterpret_cast<UnzipEngine*>(
					unzipEngines.ItemAtFast(i));
			}
			return err;
		}
		entryFilter.Ignore(kR5ShadowPath);
	}

	reporter.StartTimer();
	err = engine.Copy(srcDirectory.Path(), targetDirectory.Path(),
		fCancelSemaphore);
	if (err != B_OK)
		install_log("Copy: %s", strerror(err));
	else
		err = r5_compare_packages(srcDirectory, targetDirectory,
			fCancelSemaphore);

	for (int32 i = 0; i < unzipEngines.CountItems(); i++) {
		UnzipEngine* unzip = reinterpret_cast<UnzipEngine*>(
			unzipEngines.ItemAtFast(i));
		if (err == B_OK)
			err = unzip->UnzipPackage();
		delete unzip;
	}
	// The installer runs as root (owner, 7 Dec 2026), so the copy already
	// has the owners of the medium.
	return err;
}


status_t
WorkerThread::_PerformR5Install(const BMessage& choices)
{
	fRefusal = R5_REFUSAL_OTHER;
	int32 mode = choices.GetInt32("mode", -1);
	partition_id deviceID = choices.GetInt32("disk", -1);
	partition_id sourceID = choices.GetInt32("source", -1);
	install_log("Install: mode %" B_PRId32 ", disk %" B_PRId32 ", source %"
		B_PRId32, mode, deviceID, sourceID);

	// Owner, 7 Dec 2026: R5 is installed only from the welcome screen,
	// where the installer runs as root. Mounting the new disk needs root
	// (_user_mount()), so a start from the Try R5 desktop is refused here,
	// before anything is written; the window already says so.
	if (geteuid() != 0) {
		install_log("Install: refused, the installer does not run as root");
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, false);
	}

	// The account is checked with the same rules as sudo_server checks it,
	// so it is never refused after the disk is erased.
	const char* login = choices.GetString("login", "");
	const char* realName = choices.GetString("name", "");
	const char* password = choices.GetString("password", "");
	if (!r5_admin_valid_login_name(login) || realName[0] == '\0'
		|| !r5_admin_valid_real_name(realName) || password[0] == '\0') {
		install_log("Install: refused, the account is not valid");
		return _R5Error(B_BAD_VALUE, R5_STAGE_PREPARE, false);
	}

	BPath srcDirectory;
	BDiskDevice sourceDevice;
	BPartition* sourcePartition;
	status_t err = fDDRoster.GetPartitionWithID(sourceID, &sourceDevice,
		&sourcePartition);
	// GetMountPoint() of a partition that is not mounted makes up a free
	// name instead of failing.
	if (err == B_OK && !sourcePartition->IsMounted())
		err = B_DEV_NOT_READY;
	if (err == B_OK)
		err = sourcePartition->GetMountPoint(&srcDirectory);
	if (err != B_OK) {
		install_log("Install: the source is not mounted: %s", strerror(err));
		return _R5Error(err, R5_STAGE_PREPARE, false);
	}
	if (sourceDevice.ID() == deviceID) {
		install_log("Install: refused, the target is the installation medium");
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, false);
	}
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_PREPARE, false);

	// The disk the person said yes to, and not another card in the same
	// reader, which keeps the disk's number (installer audit of 23 Dec 2026,
	// finding 4).
	BDiskDevice target;
	err = fDDRoster.GetDeviceWithID(deviceID, &target);
	if (err == B_OK
		&& install_disk_layout(&target) != choices.GetString("layout", "")) {
		install_log("Install: refused, the disk is not the one that was "
			"chosen, or its partitions changed");
		err = B_NOT_ALLOWED;
	}
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, false);

	// 1. Prepare the disk. Nothing has been written before this point.
	_SetStatusMessage(B_TRANSLATE("Preparing disk"));
	partition_id bfsID = -1;
	partition_id efiID = -1;
	partition_id recoveryID = -1;
	bool changed = false;
	if (mode == R5_INSTALL_ERASE_DISK)
		err = r5_prepare_whole_disk(deviceID, choices.GetInt64("minimum", 0),
			bfsID, efiID, recoveryID, changed, fRefusal);
	else
		err = r5_prepare_partition(choices, bfsID, efiID, recoveryID, changed,
			fRefusal);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, changed);
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_PREPARE, true);

	BPath targetDirectory;
	err = r5_mount_partition(bfsID, targetDirectory);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, true);
	// From here on the new volume is unmounted again at every return.
	status_t bootEntry = B_NOT_SUPPORTED;
	int32 bootEntryNumber = -1;
	BString loaderEntryPath;
	bool loaderOwnFolder = false;
	err = _InstallOnto(choices, srcDirectory, targetDirectory, efiID,
		recoveryID, bootEntry, bootEntryNumber, loaderEntryPath,
		loaderOwnFolder);
	if (err == B_OK)
		sync();
	r5_unmount_partition(bfsID);
	if (err != B_OK)
		return err;

	install_log("Install: done");
	// "boot entry" B_OK: R5 is first in the firmware's start menu and the
	// next start goes to the new disk (BootNext), also with the stick still
	// in. "boot entry number" is the entry's number when it was added, also
	// when BootNext failed after it, and -1 when there is none. "loader" is
	// the loader's path as the firmware names it, and "own folder" true
	// when it is in EFI/R5 next to Windows: then no fallback file starts
	// R5, and without the entry the window shows the command for Windows.
	BMessage finished(MSG_INSTALL_FINISHED);
	finished.AddInt32("boot entry", bootEntry);
	finished.AddInt32("boot entry number", bootEntryNumber);
	finished.AddString("loader", loaderEntryPath);
	finished.AddBool("own folder", loaderOwnFolder);
	fOwner.SendMessage(&finished);
	return B_OK;
}


/*!	Stages 2 to 5 on the mounted target. Returns the error _R5Error()
	reported, or B_OK.
*/
status_t
WorkerThread::_InstallOnto(const BMessage& choices, const BPath& srcDirectory,
	const BPath& targetDirectory, partition_id efiID, partition_id recoveryID,
	status_t& bootEntry, int32& bootEntryNumber, BString& loaderEntryPath,
	bool& loaderOwnFolder)
{
	if (strcmp(targetDirectory.Path(), srcDirectory.Path()) == 0
		|| strcmp(targetDirectory.Path(), BOOT_PATH) == 0) {
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, true);
	}
	install_log("Install: target mounted at %s", targetDirectory.Path());

	// 2. Copy. The copy engine stops itself when the person stops.
	// Until the account step has worked, the copied image's administrator
	// has no password, which an installed R5 lets the first person at the
	// screen set at Sign in. A disk that stops before then must not start
	// that way: every account without a password is locked (installer
	// security audit L6).
	status_t err = _CopySystem(srcDirectory, targetDirectory);
	if (err != B_OK) {
		r5_lock_empty_passwords(targetDirectory);
		return _R5Error(err, R5_STAGE_COPY, true);
	}

	// "Setting up recovery": the same system on the recovery partition
	// (docs/design/INSTALLER.md, section 16, screen n5r). Part of the copy
	// stage: a failure there is a failed copy.
	if (_R5Canceled()) {
		r5_lock_empty_passwords(targetDirectory);
		return _R5Error(B_CANCELED, R5_STAGE_COPY, true);
	}
	err = _SetUpRecovery(srcDirectory, targetDirectory, recoveryID);
	if (err != B_OK) {
		r5_lock_empty_passwords(targetDirectory);
		return _R5Error(err, R5_STAGE_COPY, true);
	}

	// 3. The account.
	if (_R5Canceled()) {
		r5_lock_empty_passwords(targetDirectory);
		return _R5Error(B_CANCELED, R5_STAGE_ACCOUNT, true);
	}
	err = r5_create_account(targetDirectory, choices);
	if (err != B_OK) {
		// See the copy above (L6).
		status_t lock = r5_lock_empty_passwords(targetDirectory);
		install_log("Account: empty passwords locked: %s", strerror(lock));
		return _R5Error(err, R5_STAGE_ACCOUNT, true);
	}

	// 4. Language, keyboard, Wi-Fi, and the clock of the location step.
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_SETTINGS, true);
	err = r5_carry_settings(targetDirectory, choices.GetString("login", ""));
	if (err == B_OK)
		err = r5_set_clock(targetDirectory, choices);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_SETTINGS, true);

	// 5. Start: last, after the copy succeeded (section 7). BIOS through
	// makebootable, UEFI through the fallback loader. Once this stage
	// starts it is finished: stopping halfway would leave a disk that
	// starts nothing.
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_START, true);
	BPath target(targetDirectory);
	err = _WriteBootSector(target);
	install_log("Start: makebootable: %s", err == 0 ? "done" : "failed");
	if (err != B_OK)
		return _R5Error(B_ERROR, R5_STAGE_START, true);
	if (efiID >= 0) {
		err = r5_write_fallback_loader(efiID, loaderEntryPath, loaderOwnFolder);
		if (err != B_OK)
			return _R5Error(err, R5_STAGE_START, true);
	} else
		install_log("Start: no EFI partition on this disk, BIOS only");

	err = _LaunchFinishScript(target);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_START, true);

	// The firmware's variables last, once nothing can fail any more: a
	// failed install never puts R5 first in the start menu (independent
	// review of #5026).
	if (efiID >= 0) {
		bootEntry = r5_add_boot_entry(efiID, loaderEntryPath,
			bootEntryNumber);
	}
	return B_OK;
}


/*!	"Setting up recovery" (docs/design/INSTALLER.md, section 16, screen
	n5r): a new file system on the recovery partition, the same system as R5
	got (packages, loader, settings of the machine), the image's accounts
	instead of the medium's, no network services, and the marker
	R5_RECOVERY_MARKER that makes it start Recovery instead of Sign in, and
	that names the partition of the R5 mounted at \a r5Directory. The person's
	home and account are not copied: they are only on R5.
*/
status_t
WorkerThread::_SetUpRecovery(const BPath& srcDirectory,
	const BPath& r5Directory, partition_id recoveryID)
{
	_SetStatusMessage(B_TRANSLATE("Setting up recovery"));
	if (recoveryID < 0) {
		install_log("Recovery: no recovery partition");
		return B_ENTRY_NOT_FOUND;
	}
	// Which R5 this recovery belongs to, for the marker.
	BDiskDevice r5Device;
	BPartition* r5Partition;
	BVolume r5Volume(dev_for_path(r5Directory.Path()));
	status_t status = r5Volume.InitCheck();
	if (status == B_OK) {
		status = fDDRoster.FindPartitionByVolume(r5Volume, &r5Device,
			&r5Partition);
	}
	if (status != B_OK) {
		install_log("Recovery: R5's partition is not known: %s",
			strerror(status));
		return status;
	}
	BString markerText = install_recovery_marker_text(r5Partition);

	BDiskDevice device;
	BPartition* partition;
	status = fDDRoster.GetPartitionWithID(recoveryID, &device, &partition);
	if (status != B_OK)
		return status;
	if (!r5_is_recovery_partition_type(partition->Type())) {
		install_log("Recovery: partition %" B_PRId32 " is not of the "
			"recovery type", recoveryID);
		return B_BAD_VALUE;
	}
	if (partition->IsMounted()) {
		// The normal R5 never mounts it, but someone may have by hand.
		r5_unmount_partition(recoveryID);
		status = fDDRoster.GetPartitionWithID(recoveryID, &device,
			&partition);
		if (status != B_OK)
			return status;
		if (partition->IsMounted())
			return B_BUSY;
	}
	status = r5_initialize_partition(device, "Recovery", recoveryID,
		kPartitionTypeBFS, R5_RECOVERY_VOLUME_NAME, r5_bfs_parameters(device));
	if (status != B_OK)
		return status;

	BPath mountPoint;
	status = r5_mount_partition(recoveryID, mountPoint);
	if (status != B_OK)
		return status;
	status = _CopySystem(srcDirectory, mountPoint, kCopyRecovery);
	if (status == B_OK) {
		status = r5_reset_recovery_accounts(mountPoint);
		install_log("Recovery: the image's accounts: %s", strerror(status));
	}
	if (status == B_OK) {
		// sshd and the other services of net_server do not run in recovery
		// (section 16, "Locked down").
		BPath services(mountPoint.Path(), kR5ServicesPath);
		BPath kept(mountPoint.Path(), kR5KeptServicesPath);
		BEntry entry(services.Path());
		if (entry.Exists())
			status = entry.Rename(kept.Path(), true);
		if (status == B_OK) {
			status = r5_write_text_file(mountPoint, kR5ServicesPath,
				"# Recovery mode: no network services "
				"(docs/design/INSTALLER.md, section 16).\n", 0644);
		}
		install_log("Recovery: no network services: %s", strerror(status));
	}
	if (status == B_OK) {
		status = r5_write_text_file(mountPoint, R5_RECOVERY_MARKER,
			markerText.String(), 0644);
		install_log("Recovery: marker: %s", strerror(status));
	}
	if (status == B_OK)
		sync();
	r5_unmount_partition(recoveryID);
	return status;
}


/*!	Recovery's "Erase everything and install R5 again" (docs/design/
	INSTALLER.md, section 16, screen r6): a new file system on R5's
	partition, and the recovery system copied onto it as a new install,
	with the installed services file back and without the recovery marker.
	The EFI partition, its loader and the recovery partition stay. R5 then
	starts as on the first day: the image's accounts, the first password
	asked at Sign in. The language and keyboard that recovery uses, and the
	time zone and clock of the old R5, come along: the first password is
	typed on the right keyboard. Only on the recovery system, as root.
*/
status_t
WorkerThread::_PerformR5Erase(const BMessage& message)
{
	partition_id id = message.GetInt32("partition", -1);
	install_log("Erase from recovery: partition %" B_PRId32, id);
	if (geteuid() != 0 || !r5_is_recovery_system()) {
		install_log("Erase from recovery: refused, not the recovery system "
			"or not root");
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, false);
	}

	_SetStatusMessage(B_TRANSLATE("Preparing disk"));
	BDiskDevice device;
	BPartition* partition;
	status_t status = fDDRoster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return _R5Error(status, R5_STAGE_PREPARE, false);
	// Never the volume recovery runs from, never the recovery partition,
	// and only R5's own kind of volume. Only on the disk recovery started
	// from: never a partition of another disk, whatever the window sent
	// (installer and recovery audit A1). Without knowing that disk, nothing
	// is erased. And only the partition of the R5 that this recovery belongs
	// to, also when its file system is damaged or gone (audit A10): another
	// BFS volume on this disk is another system.
	BDiskDevice bootDevice;
	BPartition* bootPartition;
	bool refused = fDDRoster.FindPartitionByMountPoint(BOOT_PATH, &bootDevice,
			&bootPartition) != B_OK
		|| device.ID() != bootDevice.ID()
		|| bootPartition->ID() == id
		|| r5_is_recovery_partition_type(partition->Type())
		|| partition->IsDevice() || partition->IsReadOnly()
		|| partition->CountChildren() > 0;
	if (!refused) {
		BPartition* r5 = install_recovery_r5_partition(
			bootDevice.FindDescendant(bootPartition->ID()));
		refused = r5 == NULL || r5->ID() != id;
	}
	if (refused) {
		install_log("Erase from recovery: refused, partition %" B_PRId32
			" is not the one of the R5 this recovery belongs to", id);
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, false);
	}
	BMessage clock;
	if (partition->IsMounted()) {
		BPath oldRoot;
		if (partition->GetMountPoint(&oldRoot) == B_OK)
			r5_read_clock(oldRoot, clock);
		// Recovery mounted it read-only to read the accounts.
		r5_unmount_partition(id);
		status = fDDRoster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK)
			return _R5Error(status, R5_STAGE_PREPARE, false);
		if (partition->IsMounted())
			return _R5Error(B_BUSY, R5_STAGE_PREPARE, false);
	}
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_PREPARE, false);

	// Initializing can write part of the file system before it fails.
	status = r5_initialize_partition(device, "Erase from recovery", id,
		kPartitionTypeBFS, kR5VolumeName, r5_bfs_parameters(device));
	if (status != B_OK)
		return _R5Error(status, R5_STAGE_PREPARE, true);

	BPath target;
	status = r5_mount_partition(id, target);
	if (status != B_OK)
		return _R5Error(status, R5_STAGE_PREPARE, true);
	int32 stage = R5_STAGE_COPY;
	BPath source(BOOT_PATH);
	status = _CopySystem(source, target, kCopyErase);
	if (status == B_OK) {
		BPath kept(BOOT_PATH, kR5KeptServicesPath);
		BPath services(target.Path(), kR5ServicesPath);
		struct stat st;
		if (stat(kept.Path(), &st) == 0) {
			status = r5_copy_file(kept.Path(), services.Path());
			install_log("Erase from recovery: services: %s",
				strerror(status));
		}
	}
	if (status == B_OK) {
		// Without them R5 starts as well, in English with a US keyboard:
		// not a reason to stop on a disk that is already erased.
		clock.AddString("login", kImageLogin);
		status_t carried = r5_carry_settings(target, kImageLogin);
		if (carried == B_OK)
			carried = r5_set_clock(target, clock);
		install_log("Erase from recovery: language, keyboard and clock: %s",
			strerror(carried));
	}
	if (status == B_OK && _R5Canceled())
		status = B_CANCELED;
	if (status == B_OK) {
		// Once this stage starts it is finished, as in an install.
		stage = R5_STAGE_START;
		if (_WriteBootSector(target) != 0)
			status = B_ERROR;
		install_log("Erase from recovery: makebootable: %s",
			strerror(status));
	}
	if (status == B_OK && _LaunchFinishScript(target) != B_OK)
		status = B_ERROR;
	if (status == B_OK)
		sync();
	r5_unmount_partition(id);
	if (status != B_OK)
		return _R5Error(status, stage, true);

	install_log("Erase from recovery: done");
	BMessage finished(MSG_INSTALL_FINISHED);
	fOwner.SendMessage(&finished);
	return B_OK;
}
// SPDX-SnippetEnd
