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

#include <set>
#include <string>
#include <strings.h>

#include <Alert.h>
#include <Autolock.h>
#include <Catalog.h>
#include <Directory.h>
#include <DiskDeviceVisitor.h>
#include <DiskDeviceTypes.h>
#include <FindDirectory.h>
#include <fs_index.h>
#include <Locale.h>
#include <Menu.h>
#include <MenuItem.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <String.h>
#include <VolumeRoster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <AdminLock.h>
#include <R5Admin.h>
#include <R5Security.h>
#include <SudoProtocol.h>
#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/stat.h>
// Haiku's private BCopyEngine (headers/private/storage), not the
// installer's own "CopyEngine.h".
#include <CopyEngine.h>
#include <File.h>
#include <fs_volume.h>
#include <PartitioningInfo.h>

#include "DiskList.h"
#include "InstallLog.h"
// SPDX-SnippetEnd

#include "AutoLocker.h"
#include "CopyEngine.h"
#include "InstallerDefs.h"
#include "PackageViews.h"
#include "PartitionMenuItem.h"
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

const uint32 MSG_START_INSTALLING = 'eSRT';


class SourceVisitor : public BDiskDeviceVisitor {
public:
	SourceVisitor(BMenu* menu);
	virtual bool Visit(BDiskDevice* device);
	virtual bool Visit(BPartition* partition, int32 level);

private:
	BMenu* fMenu;
};


class TargetVisitor : public BDiskDeviceVisitor {
public:
	TargetVisitor(BMenu* menu);
	virtual bool Visit(BDiskDevice* device);
	virtual bool Visit(BPartition* partition, int32 level);

private:
	BMenu* fMenu;
};


class EFIVisitor : public BDiskDeviceVisitor {
public:
	EFIVisitor(BMenu* menu, partition_id bootId);
	virtual bool Visit(BDiskDevice* device);
	virtual bool Visit(BPartition* partition, int32 level);

private:
	BMenu* fMenu;
	partition_id fBootId;
};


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
			// When launched from a non-root administrator desktop, shadow is
			// mode 0600 root-owned; sudo_server copies it in kMsgSudoFinishInstall.
			if (geteuid() != 0)
				fIgnorePaths.insert("system/settings/etc/shadow");
// SPDX-SnippetEnd

			fPackageFSRootPaths.insert("system");
			fPackageFSRootPaths.insert("home/config");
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

		return true;
	}

private:
	typedef std::set<std::string> StringSet;

			StringSet			fIgnorePaths;
			StringSet			fPackageFSRootPaths;
			dev_t				fSourceDevice;
};


// #pragma mark - WorkerThread


WorkerThread::WorkerThread(const BMessenger& owner)
	:
	BLooper("copy_engine"),
	fOwner(owner),
	fPackages(NULL),
	fSpaceRequired(0),
	fCancelSemaphore(-1)
{
	Run();
}


void
WorkerThread::MessageReceived(BMessage* message)
{
	CALLED();

	switch (message->what) {
		case MSG_START_INSTALLING:
			_PerformInstall(message->GetInt32("source", -1),
				message->GetInt32("target", -1));
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case MSG_R5_START_INSTALL:
			_PerformR5Install(*message);
			// The password was only needed for the account step.
			install_wipe_password(*message);
			message->RemoveName("password");
			break;
// SPDX-SnippetEnd

		case MSG_WRITE_BOOT_SECTOR:
		{
			int32 id;
			if (message->FindInt32("id", &id) != B_OK) {
				_SetStatusMessage(B_TRANSLATE("Boot sector not written "
					"because of an internal error."));
				break;
			}

			// TODO: Refactor with _PerformInstall()
			BPath targetDirectory;
			BDiskDevice device;
			BPartition* partition;

			if (fDDRoster.GetPartitionWithID(id, &device, &partition) == B_OK) {
				if (!partition->IsMounted()) {
					if (partition->Mount() < B_OK) {
						_SetStatusMessage(B_TRANSLATE("The partition can't be "
							"mounted. Please choose a different partition."));
						break;
					}
				}
				if (partition->GetMountPoint(&targetDirectory) != B_OK) {
					_SetStatusMessage(B_TRANSLATE("The mount point could not "
						"be retrieved."));
					break;
				}
			} else if (fDDRoster.GetDeviceWithID(id, &device) == B_OK) {
				if (!device.IsMounted()) {
					if (device.Mount() < B_OK) {
						_SetStatusMessage(B_TRANSLATE("The disk can't be "
							"mounted. Please choose a different disk."));
						break;
					}
				}
				if (device.GetMountPoint(&targetDirectory) != B_OK) {
					_SetStatusMessage(B_TRANSLATE("The mount point could not "
						"be retrieved."));
					break;
				}
			}

			if (_WriteBootSector(targetDirectory) != B_OK) {
				_SetStatusMessage(
					B_TRANSLATE("Error writing boot sector."));
				break;
			}
			_SetStatusMessage(
				B_TRANSLATE("Boot sector successfully written."));
		}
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


void
WorkerThread::InstallEFILoader(partition_id id, bool rename)
{
	// Executed in window thread.
	BDiskDevice device;
	BPartition* partition;
	BDirectory destDir;
	BPath loaderPath;
	BFile loaderToCopy;
	BFile loaderDest;
	BPath destPath;
	BEntry existingEntry;
	off_t size;
	BString errText;
	status_t err = B_OK;

	BString archLoader = arch_efi_default_prefix();
	archLoader.Append(".EFI");
	BString archLoaderBackup = arch_efi_default_prefix();
	archLoaderBackup.Append("_old.EFI");

	if (find_directory(B_SYSTEM_DIRECTORY, &loaderPath) != B_OK
		|| loaderPath.Append("haiku_loader.efi") != B_OK
		|| loaderToCopy.SetTo(loaderPath.Path(), B_READ_ONLY) != B_OK
		|| loaderToCopy.InitCheck() != B_OK
		|| loaderToCopy.GetSize(&size) != B_OK)
		errText.SetTo(B_TRANSLATE("Failed to find EFI loader file!"));

	char* buffer = new char[size];
	if (errText.IsEmpty() && loaderToCopy.Read(buffer, size) != size)
		errText.SetTo(B_TRANSLATE("Failed to read EFI loader file!"));

	if (errText.IsEmpty()
		&& (fDDRoster.GetPartitionWithID(id, &device, &partition) != B_OK
		|| (!partition->IsMounted() && partition->Mount() != B_OK)
		|| partition->GetMountPoint(&destPath) != B_OK))
		errText.SetTo(B_TRANSLATE("Failed to access installation destination!"));

	if (errText.IsEmpty()
		&& (destPath.Append("EFI/BOOT") != B_OK
		|| create_directory(destPath.Path(), 0755) != B_OK
		|| destDir.SetTo(destPath.Path()) != B_OK
		|| destDir.InitCheck() != B_OK))
		errText.SetTo(B_TRANSLATE("Failed to create EFI loader directory!"));

	if (errText.IsEmpty() && rename
		&& (destDir.FindEntry(archLoader, &existingEntry) != B_OK
		|| existingEntry.Rename(archLoaderBackup, true) != B_OK))
		errText.SetTo(B_TRANSLATE("Failed to rename existing loader!"));

	if (errText.IsEmpty()
		&& (err = destDir.CreateFile(archLoader, &loaderDest, true)) == B_FILE_EXISTS) {
		BAlert* confirmAlert = new BAlert("", B_TRANSLATE("An EFI loader is already installed "
			"on the selected partition! Would you like to rename it?"),
			B_TRANSLATE("Rename"), B_TRANSLATE("Cancel"));
		confirmAlert->SetFlags(confirmAlert->Flags() | B_CLOSE_ON_ESCAPE);
		if (confirmAlert->Go() == 0)
			InstallEFILoader(id, true);
		delete[] buffer;
		return;
	} else if (errText.IsEmpty() && (err != B_OK || loaderDest.Write(buffer, size) != size))
		errText.SetTo(B_TRANSLATE("Failed to copy EFI loader to selected partition!"));

	delete[] buffer;
	BAlert* alert = new BAlert("", B_TRANSLATE("EFI loader successfully installed!"),
		B_TRANSLATE("OK"));
	alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
	alert->SetType(B_INFO_ALERT);
	if (!errText.IsEmpty()) {
		alert->SetType(B_STOP_ALERT);
		alert->SetText(errText);
	}
	alert->Go();
}


void
WorkerThread::ScanDisksPartitions(BMenu *srcMenu, BMenu *targetMenu, BMenu* EFIMenu)
{
	// NOTE: This is actually executed in the window thread.
	BDiskDevice device;
	BPartition *partition = NULL;

	SourceVisitor srcVisitor(srcMenu);
	fDDRoster.VisitEachMountedPartition(&srcVisitor, &device, &partition);

	TargetVisitor targetVisitor(targetMenu);
	fDDRoster.VisitEachPartition(&targetVisitor, &device, &partition);

	BDiskDevice bootDevice;
	BPartition* bootPartition;
	partition_id bootId = -1;
	if (fDDRoster.FindPartitionByMountPoint(BOOT_PATH, &bootDevice, &bootPartition) == B_OK
		&& bootPartition->Parent() != NULL)
		bootId = bootPartition->Parent()->ID();

	EFIVisitor EFIVisitor(EFIMenu, bootId);
	fDDRoster.VisitEachPartition(&EFIVisitor, &device, &partition);
}


void
WorkerThread::SetPackagesList(BList *list)
{
	// Executed in window thread.
	BAutolock _(this);

	delete fPackages;
	fPackages = list;
}


void
WorkerThread::StartInstall(partition_id sourcePartitionID,
	partition_id targetPartitionID)
{
	// Executed in window thread.
	BMessage message(MSG_START_INSTALLING);
	message.AddInt32("source", sourcePartitionID);
	message.AddInt32("target", targetPartitionID);

	PostMessage(&message, this);
}


void
WorkerThread::WriteBootSector(BMenu* targetMenu)
{
	// Executed in window thread.
	CALLED();

	PartitionMenuItem* item = (PartitionMenuItem*)targetMenu->FindMarked();
	if (item == NULL) {
		ERR("bad menu items\n");
		return;
	}

	BMessage message(MSG_WRITE_BOOT_SECTOR);
	message.AddInt32("id", item->ID());
	PostMessage(&message, this);
}


// #pragma mark -


status_t
WorkerThread::_WriteBootSector(BPath &path)
{
	BPath bootPath;
	find_directory(B_BEOS_BOOT_DIRECTORY, &bootPath);
	BString command;
	command.SetToFormat("makebootable \"%s\"", path.Path());
	_SetStatusMessage(B_TRANSLATE("Writing bootsector."));
	return system(command.String());
}


status_t
WorkerThread::_LaunchFinishScript(BPath &path)
{
	_SetStatusMessage(B_TRANSLATE("Finishing installation."));

	BString command;
	command.SetToFormat("mkdir -p \"%s/system/cache/tmp\"", path.Path());
	if (system(command.String()) != 0)
		return B_ERROR;
	command.SetToFormat("mkdir -p \"%s/system/packages/administrative\"",
		path.Path());
	if (system(command.String()) != 0)
		return B_ERROR;

	// Ask for first boot processing of all the packages copied into the new
	// installation, since by just copying them the normal package processing
	// isn't done.  package_daemon will detect the magic file and do it.
	command.SetToFormat("echo 'First Boot written by Installer.' > "
		"\"%s/system/packages/administrative/FirstBootProcessingNeeded\"",
		path.Path());
	if (system(command.String()) != 0)
		return B_ERROR;

	command.SetToFormat("rm -f \"%s/home/Desktop/Installer\"", path.Path());
	return system(command.String());
}


status_t
WorkerThread::_PerformInstall(partition_id sourcePartitionID,
	partition_id targetPartitionID)
{
	CALLED();

	BPath targetDirectory;
	BPath srcDirectory;
	BPath trashPath;
	BPath testPath;
	BDirectory targetDir;
	BDiskDevice device;
	BPartition* partition;
	BVolume targetVolume;
	status_t err = B_OK;
	int32 entries = 0;
	entry_ref testRef;
	const char* mountError = B_TRANSLATE("The disk can't be mounted. Please "
		"choose a different disk.");

	if (sourcePartitionID < 0 || targetPartitionID < 0) {
		ERR("bad source or target partition ID\n");
		return _InstallationError(err);
	}

	// check if target is initialized
	// ask if init or mount as is
	if (fDDRoster.GetPartitionWithID(targetPartitionID, &device,
			&partition) == B_OK) {
		if (!partition->IsMounted()) {
			if ((err = partition->Mount()) < B_OK) {
				_SetStatusMessage(mountError);
				ERR("BPartition::Mount");
				return _InstallationError(err);
			}
		}
		if ((err = partition->GetVolume(&targetVolume)) != B_OK) {
			ERR("BPartition::GetVolume");
			return _InstallationError(err);
		}
		if ((err = partition->GetMountPoint(&targetDirectory)) != B_OK) {
			ERR("BPartition::GetMountPoint");
			return _InstallationError(err);
		}
	} else if (fDDRoster.GetDeviceWithID(targetPartitionID, &device) == B_OK) {
		if (!device.IsMounted()) {
			if ((err = device.Mount()) < B_OK) {
				_SetStatusMessage(mountError);
				ERR("BDiskDevice::Mount");
				return _InstallationError(err);
			}
		}
		if ((err = device.GetVolume(&targetVolume)) != B_OK) {
			ERR("BDiskDevice::GetVolume");
			return _InstallationError(err);
		}
		if ((err = device.GetMountPoint(&targetDirectory)) != B_OK) {
			ERR("BDiskDevice::GetMountPoint");
			return _InstallationError(err);
		}
	} else
		return _InstallationError(err);  // shouldn't happen

	// check if target has enough space
	if (fSpaceRequired > 0 && targetVolume.FreeBytes() < fSpaceRequired) {
		BAlert* alert = new BAlert("", B_TRANSLATE("The destination disk may "
			"not have enough space. Try choosing a different disk or choose "
			"to not install optional items."),
			B_TRANSLATE("Try installing anyway"), B_TRANSLATE("Cancel"), 0,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetShortcut(1, B_ESCAPE);
		if (alert->Go() != 0)
			return _InstallationError(err);
	}

	if (fDDRoster.GetPartitionWithID(sourcePartitionID, &device, &partition)
			== B_OK) {
		if ((err = partition->GetMountPoint(&srcDirectory)) != B_OK) {
			ERR("BPartition::GetMountPoint");
			return _InstallationError(err);
		}
	} else if (fDDRoster.GetDeviceWithID(sourcePartitionID, &device) == B_OK) {
		if ((err = device.GetMountPoint(&srcDirectory)) != B_OK) {
			ERR("BDiskDevice::GetMountPoint");
			return _InstallationError(err);
		}
	} else
		return _InstallationError(err); // shouldn't happen

	// check not installing on itself
	if (strcmp(srcDirectory.Path(), targetDirectory.Path()) == 0) {
		_SetStatusMessage(B_TRANSLATE("You can't install the contents of a "
			"disk onto itself. Please choose a different disk."));
		return _InstallationError(err);
	}

	// check not installing on boot volume
	if (strncmp(BOOT_PATH, targetDirectory.Path(), strlen(BOOT_PATH)) == 0) {
		BString text(B_TRANSLATE("Are you sure you want to "
		"install onto the current boot disk? The %appname% will have to "
		"reboot your machine if you proceed."));
		text.ReplaceFirst("%appname%", B_TRANSLATE_SYSTEM_NAME("Installer"));
		BAlert* alert = new BAlert("", text, B_TRANSLATE("OK"),
			B_TRANSLATE("Cancel"), 0, B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetShortcut(1, B_ESCAPE);
		if (alert->Go() != 0) {
			_SetStatusMessage("Installation stopped.");
			return _InstallationError(err);
		}
	}

	// check if target volume's trash dir has anything in it
	// (target volume w/ only an empty trash dir is considered
	// an empty volume)
	if (find_directory(B_TRASH_DIRECTORY, &trashPath, false,
		&targetVolume) == B_OK && targetDir.SetTo(trashPath.Path()) == B_OK) {
			while (targetDir.GetNextRef(&testRef) == B_OK) {
				// Something in the Trash
				entries++;
				break;
			}
	}

	targetDir.SetTo(targetDirectory.Path());

	// check if target volume otherwise has any entries
	while (entries == 0 && targetDir.GetNextRef(&testRef) == B_OK) {
		if (testPath.SetTo(&testRef) == B_OK && testPath != trashPath)
			entries++;
	}

	if (entries != 0) {
		BAlert* alert = new BAlert("", B_TRANSLATE("The target volume is not "
			"empty. If it already contains a Haiku installation, it will be "
			"overwritten. This will remove all installed software.\n\n"
			"If you want to upgrade your system without removing installed "
			"software, see the Haiku User Guide's topic on the application "
			"\"SoftwareUpdater\" for update instructions.\n\n"
			"Are you sure you want to continue the installation?"),
			B_TRANSLATE("Install anyway"), B_TRANSLATE("Cancel"), 0,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetShortcut(1, B_ESCAPE);
		if (alert->Go() != 0) {
		// TODO: Would be cool to offer the option here to clean additional
		// folders at the user's choice.
			return _InstallationError(B_CANCELED);
		}
		err = _PrepareCleanInstall(targetDirectory);
		if (err != B_OK)
			return _InstallationError(err);
	}

	// Begin actual installation

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (geteuid() != 0) {
		// The administrator prompt (2 Dec 2026): ask the person at the
		// screen. This is the worker's own thread, not a window's.
		BAdminKit::BAdminRequest elevation(
			B_TRANSLATE("Install R5 Operating System on a disk"));
		status_t answer = elevation.Go();
		if (answer == B_CANCELED || answer == B_TIMED_OUT)
			return _InstallationError(B_CANCELED);
		if (answer != B_OK) {
			BAlert* alert = new BAlert("Installer",
				B_TRANSLATE("Only an administrator can install R5 Operating System."),
				B_TRANSLATE("OK"), NULL, NULL, B_WIDTH_AS_USUAL, B_STOP_ALERT);
			alert->Go();
			return _InstallationError(B_NOT_ALLOWED);
		}
	}
// SPDX-SnippetEnd

	ProgressReporter reporter(fOwner, new BMessage(MSG_STATUS_MESSAGE));
	EntryFilter entryFilter(srcDirectory.Path(), targetDirectory.Path());
	CopyEngine engine(&reporter, &entryFilter);
	BList unzipEngines;

	// Create the default indices which should always be present on a proper
	// boot volume. We don't care if the source volume does not have them.
	// After all, the user might be re-installing to another drive and may
	// want problems fixed along the way...
	err = _CreateDefaultIndices(targetDirectory);
	if (err != B_OK)
		return _InstallationError(err);
	// Mirror all the indices which are present on the source volume onto
	// the target volume.
	err = _MirrorIndices(srcDirectory, targetDirectory);
	if (err != B_OK)
		return _InstallationError(err);

	// Let the engine collect information for the progress bar later on
	engine.ResetTargets(srcDirectory.Path());
	err = engine.CollectTargets(srcDirectory.Path(), fCancelSemaphore);
	if (err != B_OK)
		return _InstallationError(err);

	// Collect selected packages also
	if (fPackages) {
		int32 count = fPackages->CountItems();
		for (int32 i = 0; i < count; i++) {
			Package *p = static_cast<Package*>(fPackages->ItemAt(i));
			const BPath& pkgPath = p->Path();
			err = pkgPath.InitCheck();
			if (err != B_OK)
				return _InstallationError(err);
			err = engine.CollectTargets(pkgPath.Path(), fCancelSemaphore);
			if (err != B_OK)
				return _InstallationError(err);
		}
	}

	// collect information about all zip packages
	err = _ProcessZipPackages(srcDirectory.Path(), targetDirectory.Path(),
		&reporter, unzipEngines);
	if (err != B_OK)
		return _InstallationError(err);

	reporter.StartTimer();

	// copy source volume
	err = engine.Copy(srcDirectory.Path(), targetDirectory.Path(),
		fCancelSemaphore);
	if (err != B_OK)
		return _InstallationError(err);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// When running as a non-root administrator from the live desktop,
	// CopyEngine::SetOwner() cannot restore root ownership and cannot read
	// mode-0600 /etc/shadow. Ask sudo_server (uid 0, verified via libr5admin)
	// to mirror ownership and copy shadow if not already present on target.
	if (geteuid() != 0) {
		BMessage finishReq(kMsgSudoFinishInstall);
		finishReq.AddString("source", srcDirectory.Path());
		finishReq.AddString("target", targetDirectory.Path());
		BMessage finishReply;
		status_t adminErr = r5_admin_send(BMessenger(kSudoServerSignature),
			&finishReq, &finishReply, 120 * 1000000LL);
		if (adminErr != B_OK)
			return _InstallationError(adminErr);
		status_t finishStatus = finishReply.GetInt32("status", B_ERROR);
		if (finishStatus != B_OK)
			return _InstallationError(finishStatus);
	}
// SPDX-SnippetEnd

	// copy selected packages
	if (fPackages) {
		int32 count = fPackages->CountItems();
		// FIXME: find_directory doesn't return the folder in the target volume,
		// so we are hard coding this for now.
		BPath targetPkgDir(targetDirectory.Path(), "system/packages");
		err = targetPkgDir.InitCheck();
		if (err != B_OK)
			return _InstallationError(err);
		for (int32 i = 0; i < count; i++) {
			Package *p = static_cast<Package*>(fPackages->ItemAt(i));
			const BPath& pkgPath = p->Path();
			err = pkgPath.InitCheck();
			if (err != B_OK)
				return _InstallationError(err);
			BPath targetPath(targetPkgDir.Path(), pkgPath.Leaf());
			err = targetPath.InitCheck();
			if (err != B_OK)
				return _InstallationError(err);
			err = engine.Copy(pkgPath.Path(), targetPath.Path(),
				fCancelSemaphore);
			if (err != B_OK)
				return _InstallationError(err);
		}
	}

	// Extract all zip packages. If an error occured, delete the rest of
	// the engines, but stop extracting.
	for (int32 i = 0; i < unzipEngines.CountItems(); i++) {
		UnzipEngine* engine = reinterpret_cast<UnzipEngine*>(
			unzipEngines.ItemAtFast(i));
		if (err == B_OK)
			err = engine->UnzipPackage();
		delete engine;
	}
	if (err != B_OK)
		return _InstallationError(err);

	err = _WriteBootSector(targetDirectory);
	if (err != B_OK)
		return _InstallationError(err);

	err = _LaunchFinishScript(targetDirectory);
	if (err != B_OK)
		return _InstallationError(err);

	fOwner.SendMessage(MSG_INSTALL_FINISHED);
	return B_OK;
}


status_t
WorkerThread::_PrepareCleanInstall(const BPath& targetDirectory) const
{
	// When a target volume has files (other than the trash), the /system
	// folder will be purged, except for the /system/settings subdirectory.
	BPath systemPath(targetDirectory.Path(), "system", true);
	status_t ret = systemPath.InitCheck();
	if (ret != B_OK)
		return ret;

	BEntry systemEntry(systemPath.Path());
	ret = systemEntry.InitCheck();
	if (ret != B_OK)
		return ret;
	if (!systemEntry.Exists())
		// target does not exist, done
		return B_OK;
	if (!systemEntry.IsDirectory())
		// the system entry is a file or a symlink
		return systemEntry.Remove();

	BDirectory systemDirectory(&systemEntry);
	ret = systemDirectory.InitCheck();
	if (ret != B_OK)
		return ret;

	BEntry subEntry;
	char fileName[B_FILE_NAME_LENGTH];
	while (systemDirectory.GetNextEntry(&subEntry) == B_OK) {
		ret = subEntry.GetName(fileName);
		if (ret != B_OK)
			return ret;

		if (subEntry.IsDirectory() && strcmp(fileName, "settings") == 0) {
			// Keep the settings folder
			continue;
		} else if (subEntry.IsDirectory()) {
			ret = CopyEngine::RemoveFolder(subEntry);
			if (ret != B_OK)
				return ret;
		} else {
			ret = subEntry.Remove();
			if (ret != B_OK)
				return ret;
		}
	}

	return B_OK;
}


status_t
WorkerThread::_InstallationError(status_t error)
{
	BMessage statusMessage(MSG_RESET);
	if (error == B_CANCELED)
		_SetStatusMessage(B_TRANSLATE("Installation canceled."));
	else
		statusMessage.AddInt32("error", error);
	ERR("_PerformInstall failed");
	fOwner.SendMessage(&statusMessage);
	return error;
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
		entry.GetPath(&path);
		status_t ret = unzipEngine->SetTo(path.Path(), targetPath);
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
static const char* kR5EFIType = "EFI system data";
static const char* kR5BFSType = "Be File System";
static const char* kR5VolumeName = "R5";
static const char* kR5BFSParameters = "block_size 2048;\n";
static const char* kR5FATParameters = "fat 32";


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


void
WorkerThread::StartR5Install(const BMessage& choices)
{
	// Executed in window thread.
	BMessage message(choices);
	message.what = MSG_R5_START_INSTALL;
	PostMessage(&message, this);
	install_wipe_password(message);
}


void
install_wipe_password(BMessage& message)
{
	const void* data;
	ssize_t size;
	if (message.FindData("password", B_STRING_TYPE, &data, &size) == B_OK
		&& size > 0) {
		BSecurityKit::BSecureBuffer::WipeMemory(const_cast<void*>(data),
			size);
	}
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


/*!	Erase a disk: a GUID partition map, an EFI partition (FAT32, 256 MiB)
	and BFS on the rest (docs/design/INSTALLER.md, section 5).
*/
status_t
WorkerThread::_PrepareWholeDisk(partition_id deviceID, off_t minimum,
	partition_id& bfsID, partition_id& efiID, bool& changed)
{
	bfsID = -1;
	efiID = -1;
	changed = false;

	BDiskDevice device;
	status_t status = fDDRoster.GetDeviceWithID(deviceID, &device);
	if (status != B_OK) {
		install_log("Erase: disk %" B_PRId32 " not found", deviceID);
		return status;
	}
	BPath path;
	device.GetPath(&path);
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
	if (device.Size() < minimum) {
		install_log("Erase: refused, the disk is too small (%" B_PRIdOFF
			" bytes needed)", minimum);
		return B_DEVICE_FULL;
	}

	status = _UnmountAll(device);
	if (status != B_OK)
		return status;
	device.Update();

	// 1. The partition map.
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK) {
			install_log("Erase: PrepareModifications: %s", strerror(status));
			return status;
		}
		if (device.ContentType() != NULL) {
			status = device.Uninitialize();
			if (status != B_OK) {
				install_log("Erase: Uninitialize: %s", strerror(status));
				return status;
			}
		}
		status = device.Initialize(kPartitionTypeEFI, NULL, NULL);
		if (status != B_OK) {
			install_log("Erase: Initialize GPT: %s", strerror(status));
			return status;
		}
		// From here on the disk is changed, also when the commit fails
		// halfway.
		changed = true;
		status = scope.Commit();
		if (status != B_OK) {
			install_log("Erase: commit GPT: %s", strerror(status));
			return status;
		}
	}
	device.Update();

	// 2. The EFI partition and BFS on the rest.
	off_t efiOffset = 0;
	off_t bfsOffset = 0;
	{
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK)
			return status;
		BPartitioningInfo info;
		status = device.GetPartitioningInfo(&info);
		off_t spaceOffset = 0;
		off_t spaceSize = 0;
		if (status == B_OK)
			status = info.GetPartitionableSpaceAt(0, &spaceOffset, &spaceSize);
		if (status != B_OK) {
			install_log("Erase: no free space after the partition map: %s",
				strerror(status));
			return status;
		}

		// Both partitions start on a 1 MiB boundary, as Windows and Linux
		// align them; Haiku's GPT module only aligns to 4 KiB.
		efiOffset = install_align_up(spaceOffset);
		off_t efiSize = kR5EFISize;
		BString efiName("EFI");
		status = device.ValidateCreateChild(&efiOffset, &efiSize, kR5EFIType,
			&efiName, NULL);
		BPartition* efi = NULL;
		if (status == B_OK) {
			status = device.CreateChild(efiOffset, efiSize, kR5EFIType,
				efiName.String(), NULL, &efi);
		}
		if (status == B_OK)
			status = efi->Initialize(kPartitionTypeFAT32, "EFI",
				kR5FATParameters);
		if (status != B_OK) {
			install_log("Erase: EFI partition: %s", strerror(status));
			return status;
		}

		bfsOffset = install_align_up(efiOffset + efiSize);
		off_t bfsEnd = (spaceOffset + spaceSize) / kR5Alignment * kR5Alignment;
		off_t bfsSize = bfsEnd - bfsOffset;
		if (bfsSize < minimum - efiSize) {
			install_log("Erase: refused, %" B_PRIdOFF " bytes left for R5",
				bfsSize);
			return B_DEVICE_FULL;
		}
		BString bfsName(kR5VolumeName);
		status = device.ValidateCreateChild(&bfsOffset, &bfsSize, kR5BFSType,
			&bfsName, NULL);
		// The partition map may move or shrink the partition.
		if (status == B_OK && bfsSize < minimum - efiSize) {
			install_log("Erase: refused, %" B_PRIdOFF " bytes left for R5 "
				"after the partition map's check", bfsSize);
			return B_DEVICE_FULL;
		}
		BPartition* bfs = NULL;
		if (status == B_OK) {
			status = device.CreateChild(bfsOffset, bfsSize, kR5BFSType,
				bfsName.String(), NULL, &bfs);
		}
		if (status == B_OK)
			status = bfs->Initialize(kPartitionTypeBFS, kR5VolumeName,
				kR5BFSParameters);
		if (status != B_OK) {
			install_log("Erase: BFS partition: %s", strerror(status));
			return status;
		}
		status = scope.Commit();
		if (status != B_OK) {
			install_log("Erase: commit partitions: %s", strerror(status));
			return status;
		}
	}
	device.Update();

	// The IDs of new partitions are read back by their place on the disk.
	for (int32 i = 0; i < device.CountChildren(); i++) {
		BPartition* child = device.ChildAt(i);
		if (child->Offset() == efiOffset)
			efiID = child->ID();
		else if (child->Offset() == bfsOffset)
			bfsID = child->ID();
	}
	install_log("Erase: done, EFI %" B_PRId32 ", BFS %" B_PRId32, efiID,
		bfsID);
	return bfsID >= 0 ? B_OK : B_ENTRY_NOT_FOUND;
}


/*!	"Choose a partition myself": BFS on an existing BFS or empty partition,
	or a new BFS partition in free space.
*/
status_t
WorkerThread::_PreparePartition(const BMessage& choices, partition_id& bfsID,
	partition_id& efiID, bool& changed)
{
	bfsID = -1;
	efiID = -1;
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
	// an EFI partition and no other system on it. The start files of
	// another system are never touched.
	if (install_find_esp(device) < 0) {
		install_log("Partition: refused, the disk has no EFI partition");
		return B_NOT_SUPPORTED;
	}
	if (install_has_other_system(device)) {
		install_log("Partition: refused, another system is on the disk");
		return B_NOT_ALLOWED;
	}
	off_t minimum = choices.GetInt64("minimum", 0);
	if (minimum < install_minimum_floor())
		minimum = install_minimum_floor();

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
		if (partition->Size() < minimum) {
			install_log("Partition: refused, %" B_PRIdOFF " bytes is too small",
				partition->Size());
			return B_DEVICE_FULL;
		}
		if (partition->IsMounted()) {
			status = partition->Unmount();
			if (status != B_OK) {
				install_log("Partition: unmount: %s", strerror(status));
				return status;
			}
			device.Update();
			partition = device.FindDescendant(id);
			if (partition == NULL || !install_partition_usable(partition))
				return B_ENTRY_NOT_FOUND;
		}
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK)
			return status;
		// An empty partition of another type gets the BFS type first, so
		// that the boot loader finds it.
		if (partition->Type() == NULL
			|| strcmp(partition->Type(), kR5BFSType) != 0) {
			status = partition->SetType(kR5BFSType);
			if (status != B_OK) {
				install_log("Partition: set type: %s", strerror(status));
				return status;
			}
		}
		status = partition->Initialize(kPartitionTypeBFS, kR5VolumeName,
			kR5BFSParameters);
		if (status != B_OK) {
			install_log("Partition: Initialize BFS: %s", strerror(status));
			return status;
		}
		changed = true;
		status = scope.Commit();
		if (status != B_OK) {
			install_log("Partition: commit: %s", strerror(status));
			return status;
		}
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
		if (size < minimum || size <= 0) {
			install_log("Free space: refused, %" B_PRIdOFF " bytes is too small",
				size);
			return B_DEVICE_FULL;
		}
		R5ModificationScope scope(device);
		if ((status = scope.InitCheck()) != B_OK)
			return status;
		BString name(kR5VolumeName);
		status = device.ValidateCreateChild(&offset, &size, kR5BFSType, &name,
			NULL);
		// The partition map may move or shrink the partition.
		if (status == B_OK && size < minimum) {
			install_log("Free space: refused, %" B_PRIdOFF " bytes after the "
				"partition map's check", size);
			return B_DEVICE_FULL;
		}
		BPartition* bfs = NULL;
		if (status == B_OK) {
			status = device.CreateChild(offset, size, kR5BFSType,
				name.String(), NULL, &bfs);
		}
		if (status == B_OK)
			status = bfs->Initialize(kPartitionTypeBFS, kR5VolumeName,
				kR5BFSParameters);
		if (status != B_OK) {
			install_log("Free space: new partition: %s", strerror(status));
			return status;
		}
		changed = true;
		status = scope.Commit();
		if (status != B_OK) {
			install_log("Free space: commit: %s", strerror(status));
			return status;
		}
		device.Update();
		for (int32 i = 0; i < device.CountChildren(); i++) {
			if (device.ChildAt(i)->Offset() == offset)
				bfsID = device.ChildAt(i)->ID();
		}
		if (bfsID < 0)
			return B_ENTRY_NOT_FOUND;
	} else
		return B_BAD_VALUE;

	efiID = _FindEFIPartition(deviceID);
	install_log("Partition: BFS %" B_PRId32 ", EFI %" B_PRId32, bfsID, efiID);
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
		if (child->Type() != NULL && strcmp(child->Type(), kR5EFIType) == 0
			&& child->ContentType() != NULL
			&& strcmp(child->ContentType(), kPartitionTypeFAT32) == 0
			&& !child->IsReadOnly())
			return child->ID();
	}
	return -1;
}


status_t
WorkerThread::_MountPartition(partition_id id, BPath& mountPoint,
	bool* mountedHere)
{
	if (mountedHere != NULL)
		*mountedHere = false;
	BDiskDevice device;
	BPartition* partition;
	status_t status = fDDRoster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return status;
	if (!partition->IsMounted()) {
		dev_t volume = partition->Mount();
		if (volume < B_OK) {
			install_log("Mount %" B_PRId32 ": %s", id, strerror(volume));
			return volume;
		}
		if (mountedHere != NULL)
			*mountedHere = true;
	}
	return partition->GetMountPoint(&mountPoint);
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
	install_log("Unmount %" B_PRId32 ": %s", id, strerror(status));
}


/*!	The copy of _PerformInstall() without its questions: the indices, the
	files of the medium, the zip packages and the ownership step.
*/
status_t
WorkerThread::_CopySystem(const BPath& srcDirectory,
	const BPath& targetDirectory)
{
	ProgressReporter reporter(fOwner, new BMessage(MSG_STATUS_MESSAGE));
	EntryFilter entryFilter(srcDirectory.Path(), targetDirectory.Path());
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

	BVolume targetVolume;
	BEntry targetEntry(targetDirectory.Path());
	entry_ref targetRef;
	if (targetEntry.GetRef(&targetRef) == B_OK
		&& targetVolume.SetTo(targetRef.device) == B_OK) {
		install_log("Copy: %" B_PRIdOFF " bytes free on the target",
			targetVolume.FreeBytes());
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
	// has the owners of the medium; _PerformInstall()'s sudo_server step
	// for a non-root start is not needed here.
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
	install_wipe_password(request);
	request.RemoveName("password");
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


/*!	Language, keyboard and Wi-Fi come along (answer R2.4). The copy of the
	medium already holds the files of /boot/home; this also takes them when
	the person at the live desktop has a home of their own.
*/
status_t
WorkerThread::_CarrySettings(const BPath& targetDirectory)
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
		BPath target(targetDirectory.Path(), "home/config/settings");
		target.Append(kUserFiles[i]);
		status = r5_copy_file(source.Path(), target.Path());
		install_log("Settings: %s: %s", kUserFiles[i], strerror(status));
		if (status != B_OK)
			return status;
	}

	// net_server's networks, with the Wi-Fi password as it is stored today
	// (docs/VPN-KIT.md). A machine file: the medium's copy, when the copy
	// did not take it.
	BPath networks("/boot/system/settings/network/wireless_networks");
	BPath targetNetworks(targetDirectory.Path(),
		"system/settings/network/wireless_networks");
	struct stat st;
	if (stat(networks.Path(), &st) == 0
		&& stat(targetNetworks.Path(), &st) != 0) {
		status = r5_copy_file(networks.Path(), targetNetworks.Path());
		install_log("Settings: Wi-Fi networks: %s", strerror(status));
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*!	The fallback loader EFI/BOOT/BOOTX64.EFI on the disk's EFI partition,
	written by itself (docs/design/INSTALLER.md, section 5). Unlike
	InstallEFILoader() it asks nothing: an existing loader of another
	system is kept under the _old name, as InstallEFILoader() renames it.
*/
status_t
WorkerThread::_WriteFallbackLoader(partition_id efiID)
{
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
	status = _WriteLoaderTo(mountPoint, loaderPath);
	if (mounted)
		_UnmountPartition(efiID);
	return status;
}


status_t
WorkerThread::_WriteLoaderTo(const BPath& mountPoint, const BPath& loaderPath)
{
	BPath bootDir(mountPoint.Path(), "EFI/BOOT");
	status_t status = create_directory(bootDir.Path(), 0755);
	if (status != B_OK) {
		install_log("Loader: %s: %s", bootDir.Path(), strerror(status));
		return status;
	}

	BString loaderName = arch_efi_default_prefix();
	loaderName << ".EFI";
	BString oldName = arch_efi_default_prefix();
	oldName << "_old.EFI";
	BPath target(bootDir.Path(), loaderName.String());
	struct stat st;
	if (stat(target.Path(), &st) == 0) {
		BPath old(bootDir.Path(), oldName.String());
		BEntry entry(target.Path());
		status = entry.Rename(old.Path(), true);
		install_log("Loader: kept the old %s as %s: %s", loaderName.String(),
			oldName.String(), strerror(status));
		if (status != B_OK)
			return status;
	}
	status = r5_copy_file(loaderPath.Path(), target.Path());
	install_log("Loader: %s: %s", target.Path(), strerror(status));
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
	_SetStatusMessage(B_TRANSLATE("Preparing the disk."));
	partition_id bfsID = -1;
	partition_id efiID = -1;
	bool changed = false;
	if (mode == R5_INSTALL_ERASE_DISK)
		err = _PrepareWholeDisk(deviceID, choices.GetInt64("minimum", 0),
			bfsID, efiID, changed);
	else
		err = _PreparePartition(choices, bfsID, efiID, changed);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, changed);
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_PREPARE, true);

	BPath targetDirectory;
	err = _MountPartition(bfsID, targetDirectory);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_PREPARE, true);
	// From here on the new volume is unmounted again at every return.
	err = _InstallOnto(choices, srcDirectory, targetDirectory, efiID);
	if (err == B_OK)
		sync();
	_UnmountPartition(bfsID);
	if (err != B_OK)
		return err;

	install_log("Install: done");
	fOwner.SendMessage(MSG_INSTALL_FINISHED);
	return B_OK;
}


/*!	Stages 2 to 5 on the mounted target. Returns the error _R5Error()
	reported, or B_OK.
*/
status_t
WorkerThread::_InstallOnto(const BMessage& choices, const BPath& srcDirectory,
	const BPath& targetDirectory, partition_id efiID)
{
	if (strcmp(targetDirectory.Path(), srcDirectory.Path()) == 0
		|| strcmp(targetDirectory.Path(), BOOT_PATH) == 0) {
		return _R5Error(B_NOT_ALLOWED, R5_STAGE_PREPARE, true);
	}
	install_log("Install: target mounted at %s", targetDirectory.Path());

	// 2. Copy. The copy engine stops itself when the person stops.
	status_t err = _CopySystem(srcDirectory, targetDirectory);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_COPY, true);

	// 3. The account.
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_ACCOUNT, true);
	err = _CreateAccount(targetDirectory, choices);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_ACCOUNT, true);

	// 4. Language, keyboard and Wi-Fi.
	if (_R5Canceled())
		return _R5Error(B_CANCELED, R5_STAGE_SETTINGS, true);
	err = _CarrySettings(targetDirectory);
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
		err = _WriteFallbackLoader(efiID);
		if (err != B_OK)
			return _R5Error(err, R5_STAGE_START, true);
	} else
		install_log("Start: no EFI partition on this disk, BIOS only");

	err = _LaunchFinishScript(target);
	if (err != B_OK)
		return _R5Error(err, R5_STAGE_START, true);
	return B_OK;
}
// SPDX-SnippetEnd


static void
make_partition_label(BPartition* partition, char* label, char* menuLabel,
	bool showContentType, bool markBootDisk)
{
	char size[20];
	string_for_size(partition->Size(), size, sizeof(size));

	BPath path;
	partition->GetPath(&path);

	BString bootMark("");
	if (markBootDisk)
		bootMark.SetTo(B_TRANSLATE_COMMENT(" (boot disk)",
			"Marks EFI partitions on boot disk - preserve leading space"));

	if (showContentType) {
		const char* type = partition->ContentType();
		if (type == NULL)
			type = B_TRANSLATE_COMMENT("Unknown type", "Partition content type");

		sprintf(label, "%s%s - %s [%s] (%s)", partition->ContentName().String(), bootMark.String(),
			size, path.Path(), type);
	} else {
		sprintf(label, "%s%s - %s [%s]", partition->ContentName().String(), bootMark.String(),
			size, path.Path());
	}

	sprintf(menuLabel, "%s%s - %s", partition->ContentName().String(), bootMark.String(), size);
}


// #pragma mark - SourceVisitor


SourceVisitor::SourceVisitor(BMenu *menu)
	: fMenu(menu)
{
}

bool
SourceVisitor::Visit(BDiskDevice *device)
{
	return Visit(device, 0);
}


bool
SourceVisitor::Visit(BPartition *partition, int32 level)
{
	BPath path;

	if (partition->ContentType() == NULL)
		return false;

	bool isBootPartition = false;
	if (partition->IsMounted()) {
		BPath mountPoint;
		if (partition->GetMountPoint(&mountPoint) != B_OK)
			return false;
		isBootPartition = strcmp(BOOT_PATH, mountPoint.Path()) == 0;
	}

	if (!isBootPartition
		&& strcmp(partition->ContentType(), kPartitionTypeBFS) != 0) {
		// Except only BFS partitions, except this is the boot partition
		// (ISO9660 with write overlay for example).
		return false;
	}

	// TODO: We could probably check if this volume contains
	// the Haiku kernel or something. Does it make sense to "install"
	// from your BFS volume containing the music collection?
	// TODO: Then the check for BFS could also be removed above.

	char label[255];
	char menuLabel[255];
	make_partition_label(partition, label, menuLabel, false, false);
	PartitionMenuItem* item = new PartitionMenuItem(partition->ContentName(),
		label, menuLabel, new BMessage(SOURCE_PARTITION), partition->ID());
	item->SetMarked(isBootPartition);
	fMenu->AddItem(item);
	return false;
}


// #pragma mark - TargetVisitor


TargetVisitor::TargetVisitor(BMenu *menu)
	: fMenu(menu)
{
}


bool
TargetVisitor::Visit(BDiskDevice *device)
{
	if (device->IsReadOnlyMedia())
		return false;
	return Visit(device, 0);
}


bool
TargetVisitor::Visit(BPartition *partition, int32 level)
{
	if (partition->ContentSize() < 20 * 1024 * 1024) {
		// reject partitions which are too small anyway
		// TODO: Could depend on the source size
		return false;
	}

	if (partition->CountChildren() > 0) {
		// Looks like an extended partition, or the device itself.
		// Do not accept this as target...
		return false;
	}

	// TODO: After running DriveSetup and doing another scan, it would
	// be great to pick the partition which just appeared!

	bool isBootPartition = false;
	if (partition->IsMounted()) {
		BPath mountPoint;
		partition->GetMountPoint(&mountPoint);
		isBootPartition = strcmp(BOOT_PATH, mountPoint.Path()) == 0;
	}

	// Only writable non-boot BFS partitions are valid targets, but we want to
	// display the other partitions as well, to inform the user that they are
	// detected but somehow not appropriate.
	bool isValidTarget = isBootPartition == false
		&& !partition->IsReadOnly()
		&& partition->ContentType() != NULL
		&& strcmp(partition->ContentType(), kPartitionTypeBFS) == 0;

	char label[255];
	char menuLabel[255];
	make_partition_label(partition, label, menuLabel, !isValidTarget, false);
	PartitionMenuItem* item = new PartitionMenuItem(partition->ContentName(),
		label, menuLabel, new BMessage(TARGET_PARTITION), partition->ID());

	item->SetIsValidTarget(isValidTarget);


	fMenu->AddItem(item);
	return false;
}


// #pragma mark - EFIVisitor


EFIVisitor::EFIVisitor(BMenu *menu, partition_id bootId)
	:
	fMenu(menu),
	fBootId(bootId)
{
}


bool
EFIVisitor::Visit(BDiskDevice *device)
{
	if (device->IsReadOnlyMedia())
		return false;
	return Visit(device, 0);
}


bool
EFIVisitor::Visit(BPartition *partition, int32 level)
{
	// Makes sure this is a large enough writeable FAT32 non-extended EFI partition on a GUID disk
	if (partition->IsReadOnly()
		|| partition->ContentSize() < 1024 * 1024
		|| partition->CountChildren() > 0
		|| partition->Type() == NULL
		|| strcmp(partition->Type(), "EFI system data") != 0
		|| partition->ContentType() == NULL
		|| strcmp(partition->ContentType(), kPartitionTypeFAT32) != 0
		|| partition->Parent() == NULL
		|| partition->Parent()->ContentType() == NULL
		|| strcmp(partition->Parent()->ContentType(), kPartitionTypeEFI) != 0)
		return false;

	char label[255];
	char menuLabel[255];
	make_partition_label(partition, label, menuLabel, false, partition->Parent()->ID() == fBootId);
	BMessage* message = new BMessage(EFI_PARTITION);
	message->AddInt32("id", partition->ID());
	BMenuItem* item = new BMenuItem(label, message);
	fMenu->AddItem(item);
	return false;
}
