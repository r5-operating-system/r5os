/*
 * Copyright 2009, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2005, Jérôme DUVAL.
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef WORKER_THREAD_H
#define WORKER_THREAD_H

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Looper.h>
#include <Messenger.h>
#include <Partition.h>
#include <Volume.h>

class BList;
class ProgressReporter;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class BString;
// SPDX-SnippetEnd

class WorkerThread : public BLooper {
public:
								WorkerThread(const BMessenger& owner);

	virtual	void				MessageReceived(BMessage* message);

			void				SetLock(sem_id cancelSemaphore)
									{ fCancelSemaphore = cancelSemaphore; }

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The R5 installer (docs/design/INSTALLER.md, step 1). The
			// message holds the person's choices; see InstallerDefs.h.
			void				StartR5Install(const BMessage& choices);
			// Recovery's "Erase everything and install R5 again": formats
			// the R5 partition and copies the recovery system onto it
			// (InstallerDefs.h, MSG_R5_START_ERASE).
			void				StartR5Erase(partition_id partition);
// SPDX-SnippetEnd

private:
			status_t			_WriteBootSector(BPath& path);
			status_t			_LaunchFinishScript(BPath& path);

			status_t			_MirrorIndices(const BPath& srcDirectory,
									const BPath& targetDirectory) const;
			status_t			_CreateDefaultIndices(
									const BPath& targetDirectory) const;
			status_t			_ProcessZipPackages(const char* sourcePath,
									const char* targetPath,
									ProgressReporter* reporter,
									BList& unzipEngines);

			void				_SetStatusMessage(const char* status);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// What a copy of the system is for: the new R5, the recovery
			// partition, or R5 again from recovery (Erase).
			enum copy_kind {
				kCopyInstall,
				kCopyRecovery,
				kCopyErase
			};

			status_t			_PerformR5Install(const BMessage& choices);
			status_t			_InstallOnto(const BMessage& choices,
									const BPath& srcDirectory,
									const BPath& targetDirectory,
									partition_id efiID,
									partition_id recoveryID,
									status_t& bootEntry,
									int32& bootEntryNumber,
									BString& loaderEntryPath,
									bool& loaderOwnFolder);
			status_t			_SetUpRecovery(const BPath& srcDirectory,
									partition_id recoveryID);
			status_t			_CreateR5AndRecovery(BDiskDevice& device,
									const char* step, off_t offset,
									off_t size, off_t minimum,
									partition_id& bfsID,
									partition_id& recoveryID,
									bool& changed);
			status_t			_PerformR5Erase(const BMessage& message);
			status_t			_R5Error(status_t error, int32 stage,
									bool diskChanged);
			bool				_IsInstallationMedium(
									partition_id deviceID);
			status_t			_UnmountAll(BDiskDevice& device);
			status_t			_PrepareWholeDisk(partition_id deviceID,
									off_t minimum, partition_id& bfsID,
									partition_id& efiID,
									partition_id& recoveryID, bool& changed);
			status_t			_PreparePartition(const BMessage& choices,
									partition_id& bfsID,
									partition_id& efiID,
									partition_id& recoveryID, bool& changed);
			status_t			_MountPartition(partition_id id,
									BPath& mountPoint,
									bool* mountedHere = NULL,
									bool readOnly = false);
			void				_UnmountPartition(partition_id id);
			bool				_R5Canceled();
			partition_id		_FindEFIPartition(partition_id deviceID);
			status_t			_CopySystem(const BPath& sourceDirectory,
									const BPath& targetDirectory,
									copy_kind kind = kCopyInstall);
			status_t			_CreateAccount(const BPath& targetDirectory,
									const BMessage& choices);
			status_t			_CarrySettings(const BPath& targetDirectory,
									const char* login);
			status_t			_SetClock(const BPath& targetDirectory,
									const BMessage& choices);
			status_t			_WriteFallbackLoader(partition_id efiID,
									BString& entryPath, bool& ownFolder);
			status_t			_AddBootEntry(partition_id efiID,
									const BString& entryPath,
									int32& number);
			status_t			_WriteLoaderTo(const BPath& mountPoint,
									const BPath& loaderPath,
									const char* folder,
									const char* loaderName);
// SPDX-SnippetEnd

private:
			class EntryFilter;

private:
			BMessenger			fOwner;
			BDiskDeviceRoster	fDDRoster;
			sem_id				fCancelSemaphore;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			int32				fRefusal;
				// install_refusal, for MSG_RESET
// SPDX-SnippetEnd
};


#endif // WORKER_THREAD_H
