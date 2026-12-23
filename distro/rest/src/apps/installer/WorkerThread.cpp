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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DiskDeviceVisitor.h>
// SPDX-SnippetEnd
#include <FindDirectory.h>
#include <fs_index.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <List.h>
// SPDX-SnippetEnd
#include <Locale.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
// SPDX-SnippetEnd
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
#include <SudoProtocol.h>
#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <fcntl.h>
#include <image.h>
#include <sys/stat.h>
// Haiku's private BCopyEngine (headers/private/storage), not the
// installer's own "CopyEngine.h".
#include <CopyEngine.h>
#include <File.h>
#include <fs_volume.h>
#include <PartitioningInfo.h>
#include <R5RecoveryPartition.h>
#include <R5Storage.h>
#include <StringList.h>

#include "DiskList.h"
#include "InstallLog.h"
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
			// language and keyboard (_CarrySettings() takes them too).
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


static BString
arch_efi_default_prefix()
{
#if defined(__i386__)
	return BString("BOOTIA32");
#elif defined(__x86_64__)
	return BString("BOOTX64");
#elif defined(__arm__) || defined(__ARM__)
	return BString("BOOTARM");
#elif defined(__aarch64__) || defined(__arm64__)
	return BString("BOOTAA64");
#elif defined(__riscv) && __riscv_xlen == 32
	return BString("BOOTRISCV32");
#elif defined(__riscv) && __riscv_xlen == 64
	return BString("BOOTRISCV64");
#elif defined(__powerpc__)
	return BString("BOOTPPC");
#else
	#error "Error: Unknown EFI Architecture!"
#endif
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


static const off_t kR5EFISize = 256LL * 1024 * 1024;
static const off_t kR5Alignment = 1024 * 1024;
static const char* kR5VolumeName = "R5";
static const char* kR5BFSParameters = "block_size 2048;\n";
static const char* kR5FATParameters = "fat 32";

// net_server's services (sshd) on the recovery partition: none run there.
// The installed file is kept next to it, so that Erase puts it back.
static const char* kR5ServicesPath = "system/settings/network/services";
static const char* kR5KeptServicesPath
	= "system/settings/network/services.r5-installed";
// The home of the image's account and of the people made on the medium, as
// sudo_server's kMsgSudoInstallAccount tells them apart (home layout,
// 9 Dec 2026: every person under /boot/home/users).
static const char* kR5AdminHome = "/boot/home/users/user";
static const char* kR5PeopleHomes = "/boot/home/users";
// The image's account, which gets its password at the first Sign in.
static const char* kImageLogin = "user";
// The what of Time's network time settings (NetworkTimeView.h,
// kMsgNetworkTimeSettings).
static const uint32 kNetworkTimeSettings = 'ntst';


/*!	Cancels the modifications of a disk unless they were committed, as
	DriveSetup's ModificationPreparer.
*/
class R5ModificationScope {
public:
	R5ModificationScope(BDiskDevice& disk)
		:
		fDisk(disk),
		fStatus(disk.PrepareModifications())
	{
	}

	~R5ModificationScope()
	{
		if (fStatus == B_OK)
			fDisk.CancelModifications();
	}

	status_t InitCheck() const
	{
		return fStatus;
	}

	status_t Commit()
	{
		status_t status = fDisk.CommitModifications();
		if (status == B_OK)
			fStatus = B_ERROR;
		return status;
	}

private:
	BDiskDevice&	fDisk;
	status_t		fStatus;
};


/*!	Parameters on one log line: a disk system's parameters end in "\n".
*/
static BString
r5_log_parameters(const char* parameters)
{
	BString line(parameters != NULL ? parameters : "");
	line.ReplaceAll("\n", " ");
	line.Trim();
	return line;
}


/*!	Deletes the children of \a partition, their own children first, in the
	modification session that is open on its disk.
*/
static status_t
r5_delete_children(BPartition* partition)
{
	for (int32 i = partition->CountChildren() - 1; i >= 0; i--) {
		BPartition* child = partition->ChildAt(i);
		if (child == NULL)
			continue;
		status_t status = r5_delete_children(child);
		if (status != B_OK)
			return status;
		// The child is gone after DeleteChild(): what the log names is
		// read first.
		partition_id id = child->ID();
		BString name(child->ContentName() != NULL ? child->ContentName()
			: "");
		status = partition->DeleteChild(child->Index());
		install_log("Erase: delete partition %" B_PRId32 " (%s): %s", id,
			name.String(), strerror(status));
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*!	A new partition as DriveSetup creates one (MainWindow::_Create()): in
	a modification session of its own, after ValidateCreateChild(), with
	empty parameters, committed before its file system is made. \a offset
	and \a size come back as the partition map placed them; a partition
	smaller than \a minimum is refused before anything is written.
	\a changed becomes true once the partition map is written.
*/
static status_t
r5_create_partition(BDiskDevice& device, const char* step, off_t& offset,
	off_t& size, off_t minimum, const char* type, const char* name,
	partition_id& id, bool& changed)
{
	id = -1;
	R5ModificationScope scope(device);
	status_t status = scope.InitCheck();
	if (status != B_OK) {
		install_log("%s: PrepareModifications: %s", step, strerror(status));
		return status;
	}

	off_t validatedOffset = offset;
	off_t validatedSize = size;
	BString validatedName(name);
	status = device.ValidateCreateChild(&validatedOffset, &validatedSize,
		type, &validatedName, "");
	install_log("%s: ValidateCreateChild(\"%s\", \"%s\", %" B_PRIdOFF
		", %" B_PRIdOFF ") gives %" B_PRIdOFF ", %" B_PRIdOFF ": %s", step,
		type, name, offset, size, validatedOffset, validatedSize,
		strerror(status));
	if (status != B_OK)
		return status;
	if (validatedSize < minimum) {
		install_log("%s: refused, %" B_PRIdOFF " bytes is too small", step,
			validatedSize);
		return B_DEVICE_FULL;
	}

	status = device.CreateChild(validatedOffset, validatedSize, type,
		validatedName.String(), "");
	if (status != B_OK) {
		install_log("%s: CreateChild: %s", step, strerror(status));
		return status;
	}
	status = scope.Commit();
	install_log("%s: commit create: %s", step, strerror(status));
	if (status != B_OK)
		return status;
	changed = true;

	device.Update();
	for (int32 i = 0; i < device.CountChildren(); i++) {
		if (device.ChildAt(i)->Offset() == validatedOffset)
			id = device.ChildAt(i)->ID();
	}
	offset = validatedOffset;
	size = validatedSize;
	install_log("%s: partition %" B_PRId32, step, id);
	return id >= 0 ? B_OK : B_ENTRY_NOT_FOUND;
}


/*!	A file system as DriveSetup makes one (MainWindow::_Initialize()): in
	a modification session of its own, after ValidateInitialize(), with the
	name that check gives back.
*/
static status_t
r5_initialize_partition(BDiskDevice& device, const char* step,
	partition_id id, const char* diskSystem, const char* name,
	const char* parameters)
{
	R5ModificationScope scope(device);
	status_t status = scope.InitCheck();
	if (status != B_OK) {
		install_log("%s: PrepareModifications: %s", step, strerror(status));
		return status;
	}
	BPartition* partition = device.FindDescendant(id);
	if (partition == NULL) {
		install_log("%s: partition %" B_PRId32 " not found", step, id);
		return B_ENTRY_NOT_FOUND;
	}

	BString validatedName(name);
	status = partition->ValidateInitialize(diskSystem, &validatedName,
		parameters);
	install_log("%s: ValidateInitialize(\"%s\", \"%s\", \"%s\") gives "
		"\"%s\": %s", step, diskSystem, name,
		r5_log_parameters(parameters).String(), validatedName.String(),
		strerror(status));
	if (status != B_OK)
		return status;

	status = partition->Initialize(diskSystem, validatedName.String(),
		parameters);
	if (status != B_OK) {
		install_log("%s: Initialize: %s", step, strerror(status));
		return status;
	}
	status = scope.Commit();
	install_log("%s: commit initialize: %s", step, strerror(status));
	if (status != B_OK)
		return status;
	device.Update();
	return B_OK;
}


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
	message.AddBool("disk changed", diskChanged);
	if (error == B_CANCELED)
		message.AddBool("canceled", true);
	else
		message.AddInt32("error", error);
	fOwner.SendMessage(&message);
	return error;
}


/*!	True for the disk R5 runs from: the installation medium is never
	written (docs/design/INSTALLER.md, answer 5).
*/
bool
WorkerThread::_IsInstallationMedium(partition_id deviceID)
{
	BDiskDevice bootDevice;
	BPartition* bootPartition;
	if (fDDRoster.FindPartitionByMountPoint(BOOT_PATH, &bootDevice,
			&bootPartition) != B_OK) {
		// Without knowing the medium, refuse every disk.
		return true;
	}
	return bootDevice.ID() == deviceID;
}


class R5MountedVisitor : public BDiskDeviceVisitor {
public:
	R5MountedVisitor()
		:
		fStatus(B_OK)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		if (!partition->IsMounted())
			return false;
		BPath mountPoint;
		partition->GetMountPoint(&mountPoint);
		status_t status = partition->Unmount();
		if (status != B_OK) {
			// The person chose to erase this disk; nothing on it is kept.
			status = partition->Unmount(B_FORCE_UNMOUNT);
		}
		install_log("Unmount %s: %s", mountPoint.Path(), strerror(status));
		if (status != B_OK)
			fStatus = status;
		return false;
	}

	status_t		fStatus;
};


status_t
WorkerThread::_UnmountAll(BDiskDevice& device)
{
	R5MountedVisitor visitor;
	device.VisitEachDescendant(&visitor);
	return visitor.fStatus;
}


/*!	Erase a disk: a GUID partition map, an EFI partition (FAT32, 256 MiB),
	BFS for R5, and the recovery partition of 6 GB at the end of the disk
	(docs/design/INSTALLER.md, sections 5 and 16). The recovery partition
	gets its file system in _SetUpRecovery().
*/
status_t
WorkerThread::_PrepareWholeDisk(partition_id deviceID, off_t minimum,
	partition_id& bfsID, partition_id& efiID, partition_id& recoveryID,
	bool& changed)
{
	bfsID = -1;
	efiID = -1;
	recoveryID = -1;
	changed = false;

	BDiskDevice device;
	status_t status = fDDRoster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK) {
		install_log("Erase: disk %" B_PRId32 " not found", deviceID);
		return status;
	}
	BPath path;
	if (device.GetPath(&path) != B_OK || path.Path() == NULL) {
		install_log("Erase: the path of disk %" B_PRId32 " is not known",
			deviceID);
		return B_ENTRY_NOT_FOUND;
	}
	install_log("Erase: %s, %" B_PRIdOFF " bytes", path.Path(), device.Size());
	if (_IsInstallationMedium(deviceID)) {
		install_log("Erase: refused, it is the installation medium");
		return B_NOT_ALLOWED;
	}
	if (device.IsReadOnly() || device.IsReadOnlyMedia() || device.IsFile()) {
		install_log("Erase: refused, the disk is read-only or a file");
		return B_READ_ONLY_DEVICE;
	}
	if (minimum < install_minimum_floor())
		minimum = install_minimum_floor();
	// The partition map, the EFI partition and the 1 MiB boundaries are
	// counted too, before anything is deleted: a disk at the edge failed
	// only after its partitions were gone (installer and recovery audit
	// A2). The window greys such a disk by the same rule.
	if (!install_erased_disk_fits(device.Size(), minimum)) {
		install_log("Erase: refused, the disk is too small (%" B_PRIdOFF
			" bytes for R5 and its EFI partition, next to recovery)",
			minimum);
		return B_DEVICE_FULL;
	}

	status = _UnmountAll(device);
	if (status != B_OK)
		return status;
	// Read the disk again after the unmounts: a retry after a failed
	// install must not work on what this object held before.
	status = fDDRoster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK) {
		install_log("Erase: disk %" B_PRId32 " not found again: %s", deviceID,
			strerror(status));
		return status;
	}

	// 1. The old partitions go first, as DriveSetup deletes a partition
	// (MainWindow::_Delete()): their own commit. BPartition::Uninitialize()
	// of a whole disk is not used: BMutablePartition::UninitializeContents()
	// reads Parent()->BlockSize(), and a disk has no parent, so a second
	// erase crashed there (QEMU, 7 Dec 2026).
	if (device.CountChildren() > 0) {
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		status = r5_delete_children(&device);
		if (status != B_OK) {
			install_log("Erase: delete partitions: %s", strerror(status));
			return status;
		}
		// Deleting can remove part of the map before it fails.
		changed = true;
		status = scope.Commit();
		install_log("Erase: commit delete partitions: %s", strerror(status));
		if (status != B_OK)
			return status;
		device.Update();
	}

	// 2. The partition map, as DriveSetup initializes a disk
	// (MainWindow::_Initialize()): ValidateInitialize(), then Initialize()
	// on the disk as it is. The job queue removes an old map or file
	// system first (DiskDeviceJobGenerator::_GenerateCleanupJobs()).
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		bool hadContents = device.ContentType() != NULL;
		BString before(hadContents ? device.ContentType() : "");
		status = device.ValidateInitialize(kPartitionTypeEFI, NULL, NULL);
		if (status == B_OK)
			status = device.Initialize(kPartitionTypeEFI, NULL, NULL);
		install_log("Erase: initialize GPT (before: \"%s\"): %s",
			before.String(), strerror(status));
		if (status != B_OK)
			return status;
		// Contents that are removed first are changed when the commit fails
		// halfway; an empty disk only once the new map is written.
		if (hadContents)
			changed = true;
		status = scope.Commit();
		install_log("Erase: commit GPT: %s", strerror(status));
		if (status != B_OK)
			return status;
		changed = true;
	}
	device.Update();

	// 2. The EFI partition and BFS on the rest. Each partition and each
	// file system is made and committed on its own, as DriveSetup does;
	// the four together in one commit failed with "Invalid Argument" on
	// an empty disk (QEMU, 7 Dec 2026).
	off_t spaceOffset = 0;
	off_t spaceSize = 0;
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		BPartitioningInfo info;
		status = device.GetPartitioningInfo(&info);
		if (status == B_OK)
			status = info.GetPartitionableSpaceAt(0, &spaceOffset, &spaceSize);
		install_log("Erase: free space %" B_PRIdOFF ", %" B_PRIdOFF
			" bytes: %s", spaceOffset, spaceSize, strerror(status));
		if (status != B_OK)
			return status;
	}

	// Both partitions start on a 1 MiB boundary, as Windows and Linux
	// align them; Haiku's GPT module only aligns to 4 KiB.
	off_t efiOffset = install_align_up(spaceOffset);
	off_t efiSize = kR5EFISize;
	// An EFI partition the map makes much smaller is refused, as R5's and
	// recovery's partitions are (audit A2).
	status = r5_create_partition(device, "Erase: EFI partition", efiOffset,
		efiSize, kR5EFISize - kR5Alignment, kInstallEFIType, "EFI", efiID,
		changed);
	if (status != B_OK)
		return status;
	status = r5_initialize_partition(device, "Erase: EFI partition", efiID,
		kPartitionTypeFAT32, "EFI", kR5FATParameters);
	if (status != B_OK)
		return status;

	off_t bfsOffset = install_align_up(efiOffset + efiSize);
	status = _CreateR5AndRecovery(device, "Erase", bfsOffset,
		spaceOffset + spaceSize - bfsOffset, minimum - efiSize, bfsID,
		recoveryID, changed);
	if (status != B_OK)
		return status;

	install_log("Erase: done, EFI %" B_PRId32 ", BFS %" B_PRId32
		", recovery %" B_PRId32, efiID, bfsID, recoveryID);
	return B_OK;
}


/*!	R5's BFS partition from \a offset, and the recovery partition of 6 GB
	after it, at the end of the space of \a size bytes (docs/design/
	INSTALLER.md, section 16). R5 gets at least \a minimum bytes, or nothing
	is made. Both start and end on a 1 MiB boundary. R5's file system is
	made here; the recovery partition's in _SetUpRecovery().
*/
status_t
WorkerThread::_CreateR5AndRecovery(BDiskDevice& device, const char* step,
	off_t offset, off_t size, off_t minimum, partition_id& bfsID,
	partition_id& recoveryID, bool& changed)
{
	bfsID = -1;
	recoveryID = -1;
	// The same layout the window and the checks before an erase count
	// with (install_room_next_to_recovery()).
	off_t end = install_align_down(offset + size);
	off_t bfsSize = install_room_next_to_recovery(offset, size);
	offset = install_align_up(offset);
	BString r5Step;
	r5Step.SetToFormat("%s: R5 partition", step);
	BString recoveryStep;
	recoveryStep.SetToFormat("%s: recovery partition", step);
	if (bfsSize < minimum || bfsSize <= 0) {
		install_log("%s: refused, %" B_PRIdOFF " bytes left for R5 next to "
			"recovery", step, bfsSize);
		return B_DEVICE_FULL;
	}

	status_t status = r5_create_partition(device, r5Step.String(), offset,
		bfsSize, minimum, kPartitionTypeBFS, kR5VolumeName, bfsID, changed);
	if (status != B_OK)
		return status;
	status = r5_initialize_partition(device, r5Step.String(), bfsID,
		kPartitionTypeBFS, kR5VolumeName, kR5BFSParameters);
	if (status != B_OK)
		return status;

	off_t recoveryOffset = install_align_up(offset + bfsSize);
	off_t recoverySize = end - recoveryOffset;
	return r5_create_partition(device, recoveryStep.String(), recoveryOffset,
		recoverySize, R5_RECOVERY_PARTITION_SIZE - R5_RECOVERY_PARTITION_SLACK,
		R5_RECOVERY_PARTITION_TYPE, R5_RECOVERY_VOLUME_NAME, recoveryID,
		changed);
}


/*!	"Choose a partition myself": BFS on an existing BFS or empty partition,
	or a new BFS partition in free space. The recovery partition of an
	earlier R5 on this disk is used again; without one, the chosen
	partition or free space must be 6 GB larger, and the recovery
	partition takes its end (owner, 8 Dec 2026, docs/design/INSTALLER.md,
	section 16).
*/
status_t
WorkerThread::_PreparePartition(const BMessage& choices, partition_id& bfsID,
	partition_id& efiID, partition_id& recoveryID, bool& changed)
{
	bfsID = -1;
	efiID = -1;
	recoveryID = -1;
	changed = false;
	int32 mode = choices.GetInt32("mode", -1);
	partition_id deviceID = choices.GetInt32("disk", -1);

	BDiskDevice device;
	status_t status = fDDRoster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK)
		return status;
	if (_IsInstallationMedium(deviceID)) {
		install_log("Partition: refused, it is the installation medium");
		return B_NOT_ALLOWED;
	}
	if (device.IsReadOnly() || device.IsReadOnlyMedia() || device.IsFile())
		return B_READ_ONLY_DEVICE;
	// The same rules as the gray cards in the window: only a GPT disk with
	// an EFI partition, and no other system on it except Windows, next to
	// which only free space is used (owner, 14 Dec 2026). The start files
	// of another system are never touched: next to Windows R5's loader goes
	// to EFI/R5 (_WriteFallbackLoader()).
	if (install_find_esp(device) < 0) {
		install_log("Partition: refused, the disk has no EFI partition");
		return B_NOT_SUPPORTED;
	}
	if (install_has_other_system(device)) {
		if (install_has_non_windows_system(device)) {
			install_log("Partition: refused, a system other than Windows is "
				"on the disk");
			return B_NOT_ALLOWED;
		}
		if (mode != R5_INSTALL_FREE_SPACE) {
			install_log("Partition: refused, next to Windows only free space "
				"is used");
			return B_NOT_ALLOWED;
		}
		install_log("Partition: next to Windows, in free space");
	}
	// The window sees the EFI partition's start files only when it is
	// mounted already; here it is mounted read-only to look, before
	// anything is written, so a refused disk is not touched at all. A
	// Windows that is not mounted and has no reserved or recovery
	// partition, or a Linux, leaves its folder there. The read-write
	// mount comes only in _WriteFallbackLoader(), after this one is gone.
	{
		partition_id espID = install_find_esp(device);
		BPath espMount;
		bool mountedHere = false;
		status = _MountPartition(espID, espMount, &mountedHere, true);
		bool windows = false;
		bool other = status == B_OK
			&& install_esp_has_other_system(espMount.Path(), &windows);
		bool notWindows = other
			&& install_esp_has_non_windows_system(espMount.Path());
		if (mountedHere)
			_UnmountPartition(espID);
		if (status != B_OK) {
			install_log("Partition: refused, the EFI partition cannot be "
				"read: %s", strerror(status));
			return status;
		}
		if (notWindows) {
			install_log("Partition: refused, the EFI partition holds the "
				"start files of a system other than Windows");
			return B_NOT_ALLOWED;
		}
		if (other && mode != R5_INSTALL_FREE_SPACE) {
			install_log("Partition: refused, the EFI partition holds "
				"Windows' start files; next to Windows only free space is "
				"used");
			return B_NOT_ALLOWED;
		}
		if (other) {
			install_log("Partition: Windows' start files on the EFI "
				"partition stay as they are; R5 uses EFI/R5");
		}
		device.Update();
	}
	off_t minimum = choices.GetInt64("minimum", 0);
	if (minimum < install_minimum_floor())
		minimum = install_minimum_floor();

	// The recovery partition already on this disk, from an earlier R5.
	partition_id existingRecovery = install_find_recovery(device);
	off_t needed = existingRecovery >= 0
		? minimum : minimum + R5_RECOVERY_PARTITION_SIZE;
	if (existingRecovery >= 0)
		install_log("Partition: the disk's recovery partition is used again");
	else {
		install_log("Partition: the recovery partition takes %" B_PRIdOFF
			" bytes of the choice", (off_t)R5_RECOVERY_PARTITION_SIZE);
	}

	if (mode == R5_INSTALL_PARTITION) {
		partition_id id = choices.GetInt32("partition", -1);
		BPartition* partition = device.FindDescendant(id);
		if (partition == NULL || partition->IsDevice()
			|| partition->CountChildren() > 0) {
			install_log("Partition: %" B_PRId32 " is not on disk %" B_PRId32,
				id, deviceID);
			return B_BAD_VALUE;
		}
		// The rule of the gray cards: BFS, or no file system with no type
		// or the BFS type; writable; no start, reserved or recovery
		// partition.
		if (!install_partition_usable(partition)) {
			const char* content = partition->ContentType();
			install_log("Partition: refused, type \"%s\", contents \"%s\"%s",
				partition->Type() != NULL ? partition->Type() : "",
				content != NULL ? content : "", partition->IsReadOnly()
					? ", read-only" : "");
			return B_NOT_ALLOWED;
		}
		// Without a recovery partition on the disk, R5 and a new one must
		// fit in this partition as they are placed (1 MiB boundaries),
		// before the partition is deleted to make room for them (audit A2).
		if (partition->Size() < needed || (existingRecovery < 0
				&& install_room_next_to_recovery(partition->Offset(),
					partition->Size()) < minimum)) {
			install_log("Partition: refused, %" B_PRIdOFF " bytes is too small",
				partition->Size());
			return B_DEVICE_FULL;
		}
		if (partition->IsMounted()) {
			status = partition->Unmount();
			if (status == B_BUSY) {
				// Still open from a run that stopped (Try again): the
				// partition is formatted next anyway.
				status = partition->Unmount(B_FORCE_UNMOUNT);
			}
			if (status != B_OK) {
				install_log("Partition: unmount: %s", strerror(status));
				return status;
			}
			device.Update();
			partition = device.FindDescendant(id);
			if (partition == NULL || !install_partition_usable(partition))
				return B_ENTRY_NOT_FOUND;
		}
		if (existingRecovery < 0) {
			// The partition makes room for two: it is deleted, as DriveSetup
			// deletes one (MainWindow::_Delete()), and R5 and the recovery
			// partition are made in its place. Everything on it was going
			// to be erased anyway; the erase alert said so.
			off_t offset = partition->Offset();
			off_t size = partition->Size();
			{
				R5ModificationScope scope(device);
				if ((status = scope.InitCheck()) != B_OK)
					return status;
				partition = device.FindDescendant(id);
				BPartition* parent = partition != NULL
					? partition->Parent() : NULL;
				if (parent == NULL)
					return B_ENTRY_NOT_FOUND;
				changed = true;
				status = parent->DeleteChild(partition->Index());
				if (status == B_OK)
					status = scope.Commit();
				install_log("Partition: delete %" B_PRId32 " to make room for "
					"recovery: %s", id, strerror(status));
				if (status != B_OK)
					return status;
			}
			device.Update();
			status = _CreateR5AndRecovery(device, "Partition", offset, size,
				minimum, bfsID, recoveryID, changed);
			if (status != B_OK)
				return status;
			efiID = _FindEFIPartition(deviceID);
			install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
				", recovery %" B_PRId32, bfsID, efiID, recoveryID);
			return B_OK;
		}
		// An empty partition of another type gets the BFS type first, so
		// that the boot loader finds it; a commit of its own, as
		// DriveSetup changes a type.
		if (partition->Type() == NULL
			|| strcmp(partition->Type(), kPartitionTypeBFS) != 0) {
			R5ModificationScope scope(device);
			if ((status = scope.InitCheck()) != B_OK)
				return status;
			partition = device.FindDescendant(id);
			if (partition == NULL)
				return B_ENTRY_NOT_FOUND;
			status = partition->SetType(kPartitionTypeBFS);
			if (status == B_OK)
				status = scope.Commit();
			if (status == B_OK)
				changed = true;
			install_log("Partition: set type: %s", strerror(status));
			if (status != B_OK)
				return status;
			device.Update();
		}
		// Initializing can write part of the file system before it fails.
		changed = true;
		status = r5_initialize_partition(device, "Partition", id,
			kPartitionTypeBFS, kR5VolumeName, kR5BFSParameters);
		if (status != B_OK)
			return status;
		bfsID = id;
	} else if (mode == R5_INSTALL_FREE_SPACE) {
		off_t offset = choices.GetInt64("offset", -1);
		off_t size = choices.GetInt64("size", -1);
		if (offset < 0 || size <= 0 || !device.ContainsPartitioningSystem())
			return B_BAD_VALUE;
		// Start and end on a 1 MiB boundary.
		off_t end = (offset + size) / kR5Alignment * kR5Alignment;
		offset = install_align_up(offset);
		size = end - offset;
		if (size < needed || size <= 0) {
			install_log("Free space: refused, %" B_PRIdOFF " bytes is too small",
				size);
			return B_DEVICE_FULL;
		}
		if (existingRecovery < 0) {
			status = _CreateR5AndRecovery(device, "Free space", offset, size,
				minimum, bfsID, recoveryID, changed);
			if (status != B_OK)
				return status;
			efiID = _FindEFIPartition(deviceID);
			install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
				", recovery %" B_PRId32, bfsID, efiID, recoveryID);
			return B_OK;
		}
		status = r5_create_partition(device, "Free space", offset, size,
			minimum, kPartitionTypeBFS, kR5VolumeName, bfsID, changed);
		if (status != B_OK)
			return status;
		// Initializing can write part of the file system before it fails.
		changed = true;
		status = r5_initialize_partition(device, "Free space", bfsID,
			kPartitionTypeBFS, kR5VolumeName, kR5BFSParameters);
		if (status != B_OK)
			return status;
	} else
		return B_BAD_VALUE;

	efiID = _FindEFIPartition(deviceID);
	recoveryID = existingRecovery;
	install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32
		", recovery %" B_PRId32, bfsID, efiID, recoveryID);
	return B_OK;
}


partition_id
WorkerThread::_FindEFIPartition(partition_id deviceID)
{
	BDiskDevice device;
	if (fDDRoster.GetDeviceWithID(deviceID, &device) != B_OK
		|| device.ContentType() == NULL
		|| strcmp(device.ContentType(), kPartitionTypeEFI) != 0)
		return -1;
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (child->Type() != NULL && strcmp(child->Type(), kInstallEFIType) == 0
			&& child->ContentType() != NULL
			&& strcmp(child->ContentType(), kPartitionTypeFAT32) == 0
			&& !child->IsReadOnly())
			return child->ID();
	}
	return -1;
}


status_t
WorkerThread::_MountPartition(partition_id id, BPath& mountPoint,
	bool* mountedHere, bool readOnly)
{
	if (mountedHere != NULL)
		*mountedHere = false;
	BDiskDevice device;
	BPartition* partition;
	status_t status = fDDRoster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return status;
	// BPartition::Mount() returns a status, not the volume: on success it
	// returns what BDiskDevice::Update() gives (B_OK), and the partition
	// objects of the device may be made again by that update. So the
	// partition is read again by its ID, and the mount point is asked of
	// the mounted volume itself. Asking the old object made up a free name
	// ("/R51") on the boot file system, and taking B_OK as the volume
	// gave volume 0 (QEMU, 7 Dec 2026).
	bool here = false;
	// On the medium the mount_server mounts Windows' start partition only
	// read-only (installer audit M4). To write R5's loader there the
	// installer mounts it read-write itself, and unmounts it afterwards.
	BVolume current;
	if (!readOnly && partition->IsMounted()
		&& partition->GetVolume(&current) == B_OK && current.IsReadOnly()) {
		status = partition->Unmount();
		install_log("Mount %" B_PRId32 ": read-only, unmounted to write: %s",
			id, strerror(status));
		if (status != B_OK)
			return status;
		status = fDDRoster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK)
			return status;
	}
	if (!partition->IsMounted()) {
		// Read-only to only look (SystemCheck does the same): a read-write
		// FAT mount may already write the dirty flag or the FSInfo sector.
		status = partition->Mount(NULL, readOnly ? B_MOUNT_READ_ONLY : 0);
		if (status != B_OK) {
			install_log("Mount %" B_PRId32 ": %s", id, strerror(status));
			return status;
		}
		here = true;
		if (mountedHere != NULL)
			*mountedHere = true;
		status = fDDRoster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK) {
			install_log("Mount %" B_PRId32 ": read again: %s", id,
				strerror(status));
			_UnmountPartition(id);
			if (mountedHere != NULL)
				*mountedHere = false;
			return status;
		}
	}
	BVolume mounted;
	status = partition->GetVolume(&mounted);
	if (status != B_OK) {
		install_log("Mount %" B_PRId32 ": no volume: %s", id,
			strerror(status));
		// What this call mounted does not stay mounted when it fails.
		if (here) {
			_UnmountPartition(id);
			if (mountedHere != NULL)
				*mountedHere = false;
		}
		return status;
	}
	dev_t volume = mounted.Device();

	BVolume target(volume);
	BDirectory root;
	status = target.InitCheck();
	if (status == B_OK)
		status = target.GetRootDirectory(&root);
	if (status == B_OK)
		status = mountPoint.SetTo(&root, NULL);
	install_log("Mount %" B_PRId32 ": %s, volume %" B_PRIdDEV "%s%s: %s", id,
		status == B_OK ? mountPoint.Path() : "?", volume,
		here ? "" : " (already mounted)",
		here && readOnly ? " (read-only)" : "", strerror(status));
	if (status != B_OK && here) {
		_UnmountPartition(id);
		if (mountedHere != NULL)
			*mountedHere = false;
	}
	return status;
}


/*!	Unmounts a volume the installer mounted, on success and on failure, so
	the new EFI and R5 volumes do not stay mounted on the live desktop.
*/
void
WorkerThread::_UnmountPartition(partition_id id)
{
	BDiskDevice device;
	BPartition* partition;
	if (id < 0 || fDDRoster.GetPartitionWithID(id, &device, &partition) != B_OK
		|| !partition->IsMounted()) {
		return;
	}
	status_t status = partition->Unmount();
	if (status == B_BUSY) {
		// A file left open by a run that stopped must not keep the volume
		// mounted: Try again formats or mounts it again.
		status = partition->Unmount(B_FORCE_UNMOUNT);
		install_log("Unmount %" B_PRId32 ": busy, forced: %s", id,
			strerror(status));
		return;
	}
	install_log("Unmount %" B_PRId32 ": %s", id, strerror(status));
}


static const char* const kR5ShadowPath = "system/settings/etc/shadow";
static status_t r5_write_locked_shadow(const BPath& source,
	const BPath& target);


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


/*!	The administrator on the new disk (docs/design/INSTALLER.md, answers
	7, 11, 12): sudo_server writes passwd, group and shadow on the target.
	The password goes only into the message, never into a log.
*/
status_t
WorkerThread::_CreateAccount(const BPath& targetDirectory,
	const BMessage& choices)
{
	BMessage request(kMsgSudoInstallAccount);
	request.AddString("target", targetDirectory.Path());
	request.AddString("login", choices.GetString("login", ""));
	request.AddString("name", choices.GetString("name", ""));
	request.AddString("password", choices.GetString("password", ""));
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(kSudoServerSignature),
		&request, &reply, 120 * 1000000LL);
	BSecurityKit::BSecureBuffer::WipeMessageField(request, "password");
	if (status == B_OK)
		status = reply.GetInt32("status", B_ERROR);
	install_log("Account \"%s\": %s", choices.GetString("login", ""),
		strerror(status));
	if (status != B_OK && reply.HasString("error"))
		install_log("Account: %s", reply.GetString("error", ""));
	return status;
}


/*!	One file with its attributes (the keymap's name is an attribute of
	Key_map), through Haiku's BCopyEngine. A file already at \a targetPath
	is replaced; a missing folder on the way is made.
*/
static status_t
r5_copy_file(const char* sourcePath, const char* targetPath)
{
	BPath targetFile(targetPath);
	BPath parent;
	if (targetFile.GetParent(&parent) == B_OK)
		create_directory(parent.Path(), 0755);
	return BPrivate::BCopyEngine(BPrivate::BCopyEngine::UNLINK_DESTINATION)
		.CopyEntry(sourcePath, targetPath);
}


/*!	The data of one file and nothing else, for a FAT volume: FAT has no
	attributes (the fat module has no create_attr hook, and the VFS then
	returns B_READ_ONLY_DEVICE), and BCopyEngine without a controller stops
	the whole copy on the first attribute it cannot write. The size of the
	copy is checked against the source.
*/
static status_t
r5_copy_file_data(const char* sourcePath, const char* targetPath)
{
	BFile source(sourcePath, B_READ_ONLY);
	status_t status = source.InitCheck();
	off_t sourceSize = 0;
	if (status == B_OK)
		status = source.GetSize(&sourceSize);
	if (status != B_OK)
		return status;

	BFile target(targetPath, B_WRITE_ONLY | B_CREATE_FILE | B_ERASE_FILE);
	status = target.InitCheck();
	if (status != B_OK)
		return status;

	// The block is on the heap, not on the thread's stack.
	const size_t bufferSize = 64 * 1024;
	char* buffer = new(std::nothrow) char[bufferSize];
	if (buffer == NULL)
		return B_NO_MEMORY;
	off_t copied = 0;
	while (status == B_OK) {
		ssize_t bytesRead = source.Read(buffer, bufferSize);
		if (bytesRead < 0) {
			status = (status_t)bytesRead;
			break;
		}
		if (bytesRead == 0)
			break;
		// A short Write() is not an error: write the rest.
		ssize_t done = 0;
		while (done < bytesRead) {
			ssize_t bytesWritten = target.Write(buffer + done,
				bytesRead - done);
			if (bytesWritten <= 0) {
				status = bytesWritten < 0 ? (status_t)bytesWritten
					: B_IO_ERROR;
				break;
			}
			done += bytesWritten;
		}
		copied += done;
	}
	delete[] buffer;
	if (status != B_OK)
		return status;
	status = target.Sync();
	off_t targetSize = -1;
	if (status == B_OK)
		status = target.GetSize(&targetSize);
	if (status == B_OK && (copied != sourceSize || targetSize != sourceSize))
		status = B_IO_ERROR;
	install_log("Loader: %" B_PRIdOFF " of %" B_PRIdOFF " bytes written",
		targetSize, sourceSize);
	return status;
}


/*!	Language, keyboard and Wi-Fi come along (answer R2.4). The installer
	runs as root, so these are root's own: what the welcome screen wrote.
*/
status_t
WorkerThread::_CarrySettings(const BPath& targetDirectory, const char* login)
{
	BPath settings;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &settings);
	if (status != B_OK)
		return status;

	static const char* const kUserFiles[] = { "Locale settings", "Key_map" };
	for (size_t i = 0; i < sizeof(kUserFiles) / sizeof(kUserFiles[0]); i++) {
		BPath source(settings.Path(), kUserFiles[i]);
		struct stat st;
		if (stat(source.Path(), &st) != 0) {
			install_log("Settings: no %s to carry", kUserFiles[i]);
			continue;
		}
		// Home layout (9 Dec 2026): the new person's home (sudo_server
		// gave home/users/user their name) and root's home, which the Sign
		// in screen reads before anyone signs in.
		BString personSettings("home/users/");
		personSettings << login << "/config/settings";
		const char* const kTargets[] = {
			personSettings.String(),
			"system/var/root/config/settings",
		};
		for (size_t j = 0; j < sizeof(kTargets) / sizeof(kTargets[0]); j++) {
			BPath target(targetDirectory.Path(), kTargets[j]);
			create_directory(target.Path(), 0755);
			struct stat folder;
			bool haveFolder = lstat(target.Path(), &folder) == 0;
			target.Append(kUserFiles[i]);
			status = r5_copy_file(source.Path(), target.Path());
			install_log("Settings: %s to %s: %s", kUserFiles[i], kTargets[j],
				strerror(status));
			if (status != B_OK)
				return status;
			// The file belongs to whoever owns the folder, so the person
			// can change their language later.
			if (haveFolder)
				lchown(target.Path(), folder.st_uid, folder.st_gid);
		}
	}

	// net_server's networks, with the Wi-Fi password as it is stored today
	// (docs/VPN-KIT.md). A machine file: the medium's copy, when the copy
	// did not take it.
	BPath networks;
	status = find_directory(B_SYSTEM_SETTINGS_DIRECTORY, &networks);
	if (status == B_OK)
		status = networks.Append("network/wireless_networks");
	if (status != B_OK)
		return status;
	BPath targetNetworks(targetDirectory.Path(),
		"system/settings/network/wireless_networks");
	struct stat st;
	if (stat(networks.Path(), &st) == 0
		&& stat(targetNetworks.Path(), &st) != 0) {
		status = r5_copy_file(networks.Path(), targetNetworks.Path());
		install_log("Settings: Wi-Fi networks: %s", strerror(status));
		if (status != B_OK)
			return status;
		// The saved Wi-Fi passwords are root's alone (accounts and
		// privilege audit P10).
		if (chmod(targetNetworks.Path(), 0600) != 0
			|| chown(targetNetworks.Path(), 0, 0) != 0) {
			install_log("Settings: Wi-Fi networks: %s", strerror(errno));
			return errno;
		}
	}
	return B_OK;
}


// Writes one settings file in \a folder; it belongs to the owner of the
// folder, as the files _CarrySettings() copies.
static status_t
write_settings_file(const BPath& folder, const char* name, const void* data,
	size_t size)
{
	struct stat folderStat;
	bool haveFolder = lstat(folder.Path(), &folderStat) == 0;
	BPath path(folder.Path(), name);
	BFile file(path.Path(), B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	ssize_t written = file.Write(data, size);
	if (written < 0)
		return written;
	if ((size_t)written != size)
		return B_IO_ERROR;
	file.Unset();
	chmod(path.Path(), 0644);
	if (haveFolder)
		lchown(path.Path(), folderStat.st_uid, folderStat.st_gid);
	return B_OK;
}


/*!	The location step (issue #5222): the time zone, whether the hardware
	clock keeps local time or UTC, and whether the time is set automatically.
	At start, launch_daemon's InitRealTimeClockJob reads "Time settings" and
	"RTC_time_settings" from root's settings, the copy of Sign in; Time
	reads the person's own copy. The system job update-time (data/launch/
	r5-time) reads system/settings/networktime settings and runs when it
	says "synchronize at boot" or does not exist. Without a "timezone" in
	\a choices (Recovery's Erase, when the old R5 had none) nothing is
	written.
*/
status_t
WorkerThread::_SetClock(const BPath& targetDirectory, const BMessage& choices)
{
	const char* zone = choices.GetString("timezone", NULL);
	if (zone == NULL || zone[0] == '\0')
		return B_OK;

	// The file the Locale Kit writes (LocaleRosterData::_SaveTimeSettings()).
	BMessage timeSettings;
	timeSettings.AddString("timezone", zone);
	BMallocIO zoneData;
	status_t status = timeSettings.Flatten(&zoneData);
	if (status != B_OK)
		return status;
	// Local time only next to Windows (owner, 10 Dec 2026), UTC otherwise.
	const char* clock = choices.GetBool("hardware clock local", false)
		? "local" : "gmt";

	BString personSettings("home/users/");
	personSettings << choices.GetString("login", "") << "/config/settings";
	const char* const kTargets[] = {
		personSettings.String(),
		"system/var/root/config/settings",
	};
	for (size_t i = 0; i < sizeof(kTargets) / sizeof(kTargets[0]); i++) {
		BPath folder(targetDirectory.Path(), kTargets[i]);
		create_directory(folder.Path(), 0755);
		status = write_settings_file(folder, "Time settings",
			zoneData.Buffer(), zoneData.BufferLength());
		if (status == B_OK) {
			status = write_settings_file(folder, "RTC_time_settings", clock,
				strlen(clock));
		}
		install_log("Clock: %s, hardware clock %s, to %s: %s", zone, clock,
			kTargets[i], strerror(status));
		if (status != B_OK)
			return status;
	}

	// Set the time automatically. The file is the computer's; one that
	// came along with the copy keeps its servers.
	bool automatic = choices.GetBool("time automatically", true);
	BPath networkTime(targetDirectory.Path(), "system/settings");
	BMessage settings;
	BFile old(BPath(networkTime.Path(), "networktime settings").Path(),
		B_READ_ONLY);
	bool haveFile = old.InitCheck() == B_OK && settings.Unflatten(&old) == B_OK
		&& settings.what == kNetworkTimeSettings;
	old.Unset();
	if (!haveFile && automatic) {
		// No file: update-time runs, Time's default.
		install_log("Clock: set the time automatically");
		return B_OK;
	}
	if (!haveFile) {
		// Time's defaults (Settings::ResetToDefaults() in the Time
		// preference's NetworkTimeView.cpp), so its Network time tab shows
		// the usual servers.
		settings.MakeEmpty();
		settings.what = kNetworkTimeSettings;
		settings.AddString("server", "pool.ntp.org");
		settings.AddString("server", "de.pool.ntp.org");
		settings.AddString("server", "time.nist.gov");
		settings.AddInt32("default server", 0);
		settings.AddBool("try all servers", true);
	}
	settings.RemoveName("synchronize at boot");
	settings.AddBool("synchronize at boot", automatic);
	BMallocIO data;
	status = settings.Flatten(&data);
	if (status == B_OK) {
		create_directory(networkTime.Path(), 0755);
		status = write_settings_file(networkTime, "networktime settings",
			data.Buffer(), data.BufferLength());
	}
	install_log("Clock: set the time automatically %s: %s",
		automatic ? "on" : "off", strerror(status));
	return status;
}


/*!	R5's own loader file next to another system: "R5X64.EFI" for
	"BOOTX64", and so on per architecture, as GRUB's grubx64.efi and
	systemd-boot's systemd-bootx64.efi carry theirs.
*/
static BString
r5_efi_loader_name()
{
	BString name = arch_efi_default_prefix();
	name.ReplaceFirst("BOOT", "R5");
	name << ".EFI";
	return name;
}


/*!	R5's EFI loader on the disk's EFI partition (docs/design/INSTALLER.md,
	section 5). It asks nothing, and nothing that was there is lost.

	On a disk with no other system it is the fallback loader
	EFI/BOOT/BOOTX64.EFI, the installer's EFI loader path since step 1: a
	loader of Haiku's family (Haiku's or R5's, r5_is_haiku_loader()) is
	replaced, because R5's loader starts every Haiku and R5 volume; any
	other loader is kept under the first free _old name (BOOTX64_old.EFI,
	then BOOTX64_old1.EFI and so on), so a second installation never
	renames over the loader the first one kept.

	Next to another system (Windows: _PreparePartition() lets only that one
	through) it is EFI/R5/R5X64.EFI, in R5's own folder as Linux puts its
	loader in EFI/<distribution>, and nothing in EFI/BOOT or EFI/Microsoft
	is touched (owner, 14 Dec 2026). Only the firmware entry that
	_AddBootEntry() adds starts it then.

	"entryPath" gets the loader's path as the firmware names it
	("\EFI\R5\R5X64.EFI"), "ownFolder" whether it is in EFI/R5. If the
	new loader cannot be written (a full EFI partition), the kept one goes
	back and a half-written file is removed.
*/
status_t
WorkerThread::_WriteFallbackLoader(partition_id efiID, BString& entryPath,
	bool& ownFolder)
{
	entryPath = "";
	ownFolder = false;
	BPath loaderPath;
	status_t status = find_directory(B_SYSTEM_DIRECTORY, &loaderPath);
	if (status == B_OK)
		status = loaderPath.Append("haiku_loader.efi");
	if (status != B_OK)
		return status;

	BPath mountPoint;
	bool mounted = false;
	status = _MountPartition(efiID, mountPoint, &mounted);
	if (status != B_OK)
		return status;

	// Looked at again on the read-write mount, right before the write.
	ownFolder = install_esp_has_other_system(mountPoint.Path(), NULL);
	if (ownFolder && install_esp_has_non_windows_system(mountPoint.Path())) {
		install_log("Loader: refused, the EFI partition holds the start "
			"files of a system other than Windows");
		status = B_NOT_ALLOWED;
	} else {
		BString folder = ownFolder ? "R5" : "BOOT";
		BString name = ownFolder ? r5_efi_loader_name()
			: arch_efi_default_prefix() << ".EFI";
		status = _WriteLoaderTo(mountPoint, loaderPath, folder.String(),
			name.String());
		if (status == B_OK)
			entryPath << "\\EFI\\" << folder << "\\" << name;
	}
	if (mounted)
		_UnmountPartition(efiID);
	return status;
}


/*!	Step 3 of docs/design/INSTALLER.md: R5 first in the firmware's start
	menu, and the next start goes to the new disk even with the stick still
	in (r5_efi_add_boot_entry(), r5_efi_set_boot_next(), through
	sudo_server; the installer runs as root). "entryPath" is the loader
	_WriteFallbackLoader() wrote. Not fatal on a disk with R5 alone: the
	fallback file starts R5 on most computers (section 7). Next to Windows
	this entry is the only way to R5's menu; the window then shows the
	one-time command for Windows instead (_InstallFinished()).
	B_NOT_SUPPORTED on a BIOS start, in safe mode and for the stick itself;
	every result is one line in the log. "_number" gets the entry's number
	once the entry is added, also when BootNext then fails (R5 is first in
	BootOrder then), and -1 when no entry was added.
*/
status_t
WorkerThread::_AddBootEntry(partition_id efiID, const BString& entryPath,
	int32& _number)
{
	_number = -1;
	BDiskDevice device;
	BPartition* partition = NULL;
	BPath path;
	uint16 number = 0;
	status_t status = fDDRoster.GetPartitionWithID(efiID, &device,
		&partition);
	if (status == B_OK)
		status = partition->GetPath(&path);
	if (status == B_OK) {
		status = r5_efi_add_boot_entry(path.Path(),
			entryPath.IsEmpty() ? NULL : entryPath.String(), &number);
	}
	if (status != B_OK) {
		install_log("Start: no boot entry for %s (%s)", entryPath.String(),
			strerror(status));
		return status;
	}
	_number = number;
	status = r5_efi_set_boot_next(number);
	install_log("Start: boot entry %04X (%s) first, BootNext: %s", number,
		entryPath.String(), strerror(status));
	return status;
}


status_t
WorkerThread::_WriteLoaderTo(const BPath& mountPoint, const BPath& loaderPath,
	const char* folder, const char* loaderName)
{
	BPath efiDir(mountPoint.Path(), "EFI");
	BPath bootDir(efiDir.Path(), folder);
	struct stat st;
	bool newFolder = stat(bootDir.Path(), &st) != 0;
	status_t status = create_directory(bootDir.Path(), 0755);
	if (status != B_OK) {
		install_log("Loader: %s: %s", bootDir.Path(), strerror(status));
		return status;
	}

	// The name without ".EFI", for the kept copies.
	BString base(loaderName);
	if (base.Length() > 4)
		base.Truncate(base.Length() - 4);
	BPath target(bootDir.Path(), loaderName);
	BPath old;
	bool haikuLoader = false;
	if (stat(target.Path(), &st) == 0) {
		// Moved aside first in both cases, so that a failed copy can put
		// it back; a loader of Haiku's family is removed after the copy.
		haikuLoader = r5_is_haiku_loader(target.Path());
		for (int32 i = 0; i < 100; i++) {
			BString oldName = base;
			oldName << (haikuLoader ? "_r5prev" : "_old");
			if (i > 0)
				oldName << i;
			oldName << ".EFI";
			old.SetTo(bootDir.Path(), oldName.String());
			if (stat(old.Path(), &st) != 0)
				break;
			old.Unset();
		}
		if (old.InitCheck() != B_OK) {
			install_log("Loader: no free name to keep the old %s",
				loaderName);
			return B_FILE_EXISTS;
		}
		BEntry entry(target.Path());
		// Never over an existing file (clobber false).
		status = entry.Rename(old.Path(), false);
		install_log("Loader: kept the old %s as %s: %s", loaderName,
			old.Leaf(), strerror(status));
		if (status != B_OK)
			return status;
	}
	status = r5_copy_file_data(loaderPath.Path(), target.Path());
	install_log("Loader: %s: %s", target.Path(), strerror(status));
	if (status != B_OK) {
		// A half-written file (a full EFI partition) does not stay.
		BEntry partial(target.Path());
		partial.Remove();
		if (old.InitCheck() == B_OK) {
			// Put the kept loader back, so the disk starts as before.
			BEntry kept(old.Path());
			status_t restored = kept.Rename(target.Path(), false);
			install_log("Loader: put the old %s back: %s", loaderName,
				strerror(restored));
		} else if (newFolder) {
			// The folder this call made, empty again.
			rmdir(bootDir.Path());
		}
	} else if (haikuLoader) {
		BEntry previous(old.Path());
		install_log("Loader: removed the previous Haiku family loader: %s",
			strerror(previous.Remove()));
	}
	return status;
}


status_t
WorkerThread::_PerformR5Install(const BMessage& choices)
{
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

	// 1. Prepare the disk. Nothing has been written before this point.
	_SetStatusMessage(B_TRANSLATE("Preparing disk"));
	partition_id bfsID = -1;
	partition_id efiID = -1;
	partition_id recoveryID = -1;
	bool changed = false;
	if (mode == R5_INSTALL_ERASE_DISK)
		err = _PrepareWholeDisk(deviceID, choices.GetInt64("minimum", 0),
			bfsID, efiID, recoveryID, changed);
	else
		err = _PreparePartition(choices, bfsID, efiID, recoveryID, changed);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, changed);
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_PREPARE, true);

	BPath targetDirectory;
	err = _MountPartition(bfsID, targetDirectory);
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
	_UnmountPartition(bfsID);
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
static status_t r5_lock_empty_passwords(const BPath& root);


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
	err = _CreateAccount(targetDirectory, choices);
	if (err != B_OK) {
		// See the copy above (L6).
		status_t lock = r5_lock_empty_passwords(targetDirectory);
		install_log("Account: empty passwords locked: %s", strerror(lock));
		return _R5Error(err, R5_STAGE_ACCOUNT, true);
	}

	// 4. Language, keyboard, Wi-Fi, and the clock of the location step.
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_SETTINGS, true);
	err = _CarrySettings(targetDirectory, choices.GetString("login", ""));
	if (err == B_OK)
		err = _SetClock(targetDirectory, choices);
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
		err = _WriteFallbackLoader(efiID, loaderEntryPath, loaderOwnFolder);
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
		bootEntry = _AddBootEntry(efiID, loaderEntryPath,
			bootEntryNumber);
	}
	return B_OK;
}


/*!	A small file at \a path under \a root, with \a mode; the folder on the
	way is made. A file that is there is replaced in one step with
	r5_admin_replace_file() (libr5admin): a new file made with \a mode
	from the start, never through a link, synced, then renamed over the old
	one. So shadow is never readable by others for a moment, and a cut-off
	write leaves the old file (installer and recovery audit A13).
*/
static status_t
r5_write_text_file(const BPath& root, const char* path, const char* text,
	mode_t mode)
{
	BPath file(root.Path(), path);
	status_t status = file.InitCheck();
	if (status != B_OK)
		return status;
	BPath parent;
	if (file.GetParent(&parent) == B_OK)
		create_directory(parent.Path(), 0755);
	return r5_admin_replace_file(file.Path(), text, strlen(text), mode);
}


/*!	The lines of a small text file at \a path under \a root, without the
	empty one after the last new line. ENOENT when there is no file.
*/
static status_t
r5_read_lines(const BPath& root, const char* path, BStringList& lines)
{
	lines.MakeEmpty();
	BPath file(root.Path(), path);
	BFile source(file.Path(), B_READ_ONLY);
	status_t status = source.InitCheck();
	if (status != B_OK)
		return status;
	off_t size = 0;
	status = source.GetSize(&size);
	if (status != B_OK)
		return status;
	if (size > 1024 * 1024)
		return B_BAD_DATA;
	BString text;
	char* buffer = text.LockBuffer(size + 1);
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t bytesRead = source.ReadAt(0, buffer, size);
	text.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);
	if (bytesRead < 0)
		return (status_t)bytesRead;
	if (!text.Split("\n", false, lines))
		return B_NO_MEMORY;
	while (lines.CountStrings() > 0
		&& lines.StringAt(lines.CountStrings() - 1).IsEmpty()) {
		lines.Remove(lines.CountStrings() - 1);
	}
	return B_OK;
}


/*!	Every line of \a shadow with an empty password gets "!", a locked
	password that nothing matches. True when a line changed.
*/
static bool
r5_lock_empty_lines(BStringList& shadow)
{
	bool changed = false;
	for (int32 i = 0; i < shadow.CountStrings(); i++) {
		BStringList fields;
		shadow.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 2 || !fields.StringAt(1).IsEmpty())
			continue;
		fields.Replace(1, "!");
		shadow.Replace(i, fields.Join(":"));
		changed = true;
	}
	return changed;
}


/*!	Every account in the shadow file under \a root with an empty password
	gets "!", a locked password that nothing matches. For a disk whose
	account step failed (installer security audit L6). B_OK when there is
	no shadow file.
*/
static status_t
r5_lock_empty_passwords(const BPath& root)
{
	BStringList shadow;
	status_t status = r5_read_lines(root, kR5ShadowPath, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	if (!r5_lock_empty_lines(shadow))
		return B_OK;
	BString text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(root, kR5ShadowPath, text.String(), 0600);
}


/*!	The shadow file of \a source, written under \a target with every
	account without a password locked, before the copy of an install
	(installer security audit L6). B_OK when the source has none, and when
	the target already has one: EntryFilter keeps an existing account file
	(issue #68); an install formats the partition first, so it has none.
*/
static status_t
r5_write_locked_shadow(const BPath& source, const BPath& target)
{
	BPath existing(target.Path(), kR5ShadowPath);
	struct stat st;
	if (existing.InitCheck() == B_OK && lstat(existing.Path(), &st) == 0)
		return B_OK;
	BStringList shadow;
	status_t status = r5_read_lines(source, kR5ShadowPath, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	r5_lock_empty_lines(shadow);

	// The folders on the way are made as the copy would make them, with
	// the source's attributes, owner and mode (BCopyEngine without
	// COPY_RECURSIVELY copies the folder, not what is in it); the copy
	// keeps a folder that is there. Like the installer's own copy engine,
	// an attribute that cannot be copied does not stop the install; it is
	// logged.
	class AttributeErrorsLogged : public BPrivate::BCopyEngine::BController {
	public:
		virtual bool AttributeFinished(const char* path,
			const char* attribute, uint32 attributeType, status_t error)
		{
			if (error != B_OK) {
				install_log("Copy: attribute \"%s\" of %s: %s", attribute,
					path, strerror(error));
			}
			return true;
		}
	};
	AttributeErrorsLogged controller;
	BPrivate::BCopyEngine folderEngine(0);
	folderEngine.SetController(&controller);
	static const char* const kFolders[] = {
		"system", "system/settings", "system/settings/etc"
	};
	for (size_t i = 0; i < sizeof(kFolders) / sizeof(kFolders[0]); i++) {
		BPath sourceFolder(source.Path(), kFolders[i]);
		BPath targetFolder(target.Path(), kFolders[i]);
		if ((status = sourceFolder.InitCheck()) != B_OK
			|| (status = targetFolder.InitCheck()) != B_OK) {
			return status;
		}
		if (lstat(targetFolder.Path(), &st) == 0)
			continue;
		status = folderEngine.CopyEntry(sourceFolder.Path(),
			targetFolder.Path());
		if (status != B_OK)
			return status;
	}
	BString text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(target, kR5ShadowPath, text.String(), 0600);
}


/*!	The accounts on the recovery partition as the image ships them: the
	people made while R5 ran from the medium (a home in /boot/home/users,
	the guest included) are left out of passwd, group and shadow, as
	sudo_server leaves them out of a new disk (installer audit H2), and
	the image's account (/boot/home/users/user) has no password again, as in the
	image (distro/image/r5_late_image), which an installed R5 asks for at
	the first sign-in. So a Try R5 session never reaches recovery, and
	Erase starts R5 as on the first day.
*/
static status_t
r5_reset_recovery_accounts(const BPath& root)
{
	static const char* kPasswd = "system/settings/etc/passwd";
	static const char* kGroup = "system/settings/etc/group";
	static const char* kShadow = "system/settings/etc/shadow";
	BString peoplePrefix(kR5PeopleHomes);
	peoplePrefix << '/';

	BStringList passwd;
	status_t status = r5_read_lines(root, kPasswd, passwd);
	if (status != B_OK)
		return status == ENOENT ? B_OK : status;
	BStringList dropped;
	BString admin;
	for (int32 i = 0; i < passwd.CountStrings(); i++) {
		BStringList fields;
		passwd.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 7)
			continue;
		const BString& home = fields.StringAt(5);
		if (home == kR5AdminHome && admin.IsEmpty())
			admin = fields.StringAt(0);
		else if (home == kR5PeopleHomes || home.StartsWith(peoplePrefix)) {
			dropped.Add(fields.StringAt(0));
			passwd.Remove(i--);
		}
	}
	BString text = passwd.Join("\n");
	text << '\n';
	status = r5_write_text_file(root, kPasswd, text.String(), 0644);
	if (status != B_OK)
		return status;

	BStringList group;
	status = r5_read_lines(root, kGroup, group);
	if (status == B_OK) {
		for (int32 i = 0; i < group.CountStrings(); i++) {
			BStringList fields;
			group.StringAt(i).Split(":", false, fields);
			if (fields.CountStrings() < 4)
				continue;
			BStringList members;
			fields.StringAt(3).Split(",", true, members);
			for (int32 j = 0; j < dropped.CountStrings(); j++)
				members.Remove(dropped.StringAt(j));
			fields.Replace(3, members.Join(","));
			group.Replace(i, fields.Join(":"));
		}
		text = group.Join("\n");
		text << '\n';
		status = r5_write_text_file(root, kGroup, text.String(), 0644);
	} else if (status == ENOENT)
		status = B_OK;
	if (status != B_OK)
		return status;

	BStringList shadow;
	status = r5_read_lines(root, kShadow, shadow);
	if (status == ENOENT)
		return B_OK;
	if (status != B_OK)
		return status;
	for (int32 i = 0; i < shadow.CountStrings(); i++) {
		BStringList fields;
		shadow.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 2)
			continue;
		if (dropped.HasString(fields.StringAt(0))) {
			shadow.Remove(i--);
			continue;
		}
		if (!admin.IsEmpty() && fields.StringAt(0) == admin) {
			fields.Replace(1, "");
			shadow.Replace(i, fields.Join(":"));
		}
	}
	text = shadow.Join("\n");
	text << '\n';
	return r5_write_text_file(root, kShadow, text.String(), 0600);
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
		_UnmountPartition(recoveryID);
		status = fDDRoster.GetPartitionWithID(recoveryID, &device,
			&partition);
		if (status != B_OK)
			return status;
		if (partition->IsMounted())
			return B_BUSY;
	}
	status = r5_initialize_partition(device, "Recovery", recoveryID,
		kPartitionTypeBFS, R5_RECOVERY_VOLUME_NAME, kR5BFSParameters);
	if (status != B_OK)
		return status;

	BPath mountPoint;
	status = _MountPartition(recoveryID, mountPoint);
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
	_UnmountPartition(recoveryID);
	return status;
}


/*!	Reads the settings file \a path of the volume at \a root into \a buffer.
	That volume is not trusted (installer and recovery audit A4): no link is
	followed, and only a small regular file is read. Returns the bytes read,
	or an error.
*/
static ssize_t
read_volume_settings(const BPath& root, const char* path, void* buffer,
	size_t size)
{
	int fd = r5_admin_open_nofollow(root.Path(), path, O_RDONLY);
	if (fd < 0)
		return errno;
	struct stat st;
	ssize_t length = B_BAD_DATA;
	if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)
		&& st.st_size <= (off_t)size) {
		length = read(fd, buffer, size);
		if (length < 0)
			length = errno;
	}
	close(fd);
	return length;
}


/*!	The time zone and clock of the R5 at \a root, as the location step of an
	install gives them to _SetClock(). Nothing when that R5 has no zone.
*/
static void
read_clock_settings(const BPath& root, BMessage& choices)
{
	char data[4096];
	ssize_t length = read_volume_settings(root,
		"system/var/root/config/settings/Time settings", data, sizeof(data));
	BMessage settings;
	const char* zone;
	if (length <= 0 || settings.Unflatten(data, (size_t)length) != B_OK
		|| settings.FindString("timezone", &zone) != B_OK) {
		return;
	}
	choices.AddString("timezone", zone);

	length = read_volume_settings(root,
		"system/var/root/config/settings/RTC_time_settings", data,
		sizeof(data));
	choices.AddBool("hardware clock local",
		length >= 5 && strncmp(data, "local", 5) == 0);

	length = read_volume_settings(root,
		"system/settings/networktime settings", data, sizeof(data));
	BMessage network;
	bool automatic = true;
	if (length > 0 && network.Unflatten(data, (size_t)length) == B_OK)
		automatic = network.GetBool("synchronize at boot", true);
	choices.AddBool("time automatically", automatic);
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
			read_clock_settings(oldRoot, clock);
		// Recovery mounted it read-only to read the accounts.
		_UnmountPartition(id);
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
		kPartitionTypeBFS, kR5VolumeName, kR5BFSParameters);
	if (status != B_OK)
		return _R5Error(status, R5_STAGE_PREPARE, true);

	BPath target;
	status = _MountPartition(id, target);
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
		status_t carried = _CarrySettings(target, kImageLogin);
		if (carried == B_OK)
			carried = _SetClock(target, clock);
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
	_UnmountPartition(id);
	if (status != B_OK)
		return _R5Error(status, stage, true);

	install_log("Erase from recovery: done");
	BMessage finished(MSG_INSTALL_FINISHED);
	fOwner.SendMessage(&finished);
	return B_OK;
}
// SPDX-SnippetEnd
