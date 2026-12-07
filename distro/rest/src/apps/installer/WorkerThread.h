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
class BMenu;
class ProgressReporter;

class WorkerThread : public BLooper {
public:
								WorkerThread(const BMessenger& owner);

	virtual	void				MessageReceived(BMessage* message);

			void 				InstallEFILoader(partition_id id, bool rename);

			void				ScanDisksPartitions(BMenu* srcMenu,
									BMenu* dstMenu, BMenu* EFIMenu);

			void				SetPackagesList(BList* list);
			void				SetSpaceRequired(off_t bytes)
									{ fSpaceRequired = bytes; };

			bool				Cancel();
			void				SetLock(sem_id cancelSemaphore)
									{ fCancelSemaphore = cancelSemaphore; }

			void				StartInstall(partition_id sourcePartitionID,
									partition_id targetPartitionID);
			void				WriteBootSector(BMenu* dstMenu);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The R5 installer (docs/design/INSTALLER.md, step 1). The
			// message holds the person's choices; see InstallerDefs.h.
			void				StartR5Install(const BMessage& choices);
// SPDX-SnippetEnd

private:
			status_t			_WriteBootSector(BPath& path);
			status_t			_LaunchFinishScript(BPath& path);

			status_t			_PerformInstall(partition_id sourcePartitionID,
									partition_id targetPartitionID);
			status_t			_PrepareCleanInstall(
									const BPath& targetDirectory) const;
			status_t			_InstallationError(status_t error);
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
			status_t			_PerformR5Install(const BMessage& choices);
			status_t			_InstallOnto(const BMessage& choices,
									const BPath& srcDirectory,
									const BPath& targetDirectory,
									partition_id efiID);
			status_t			_R5Error(status_t error, int32 stage,
									bool diskChanged);
			bool				_IsInstallationMedium(
									partition_id deviceID);
			status_t			_UnmountAll(BDiskDevice& device);
			status_t			_PrepareWholeDisk(partition_id deviceID,
									off_t minimum, partition_id& bfsID,
									partition_id& efiID, bool& changed);
			status_t			_PreparePartition(const BMessage& choices,
									partition_id& bfsID,
									partition_id& efiID, bool& changed);
			status_t			_MountPartition(partition_id id,
									BPath& mountPoint,
									bool* mountedHere = NULL);
			void				_UnmountPartition(partition_id id);
			bool				_R5Canceled();
			partition_id		_FindEFIPartition(partition_id deviceID);
			status_t			_CopySystem(const BPath& sourceDirectory,
									const BPath& targetDirectory);
			status_t			_CreateAccount(const BPath& targetDirectory,
									const BMessage& choices);
			status_t			_CarrySettings(const BPath& targetDirectory);
			status_t			_WriteFallbackLoader(partition_id efiID);
			status_t			_WriteLoaderTo(const BPath& mountPoint,
									const BPath& loaderPath);
// SPDX-SnippetEnd

private:
			class EntryFilter;

private:
			BMessenger			fOwner;
			BDiskDeviceRoster	fDDRoster;
			BList*				fPackages;
			off_t				fSpaceRequired;
			sem_id				fCancelSemaphore;
};

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Overwrites the "password" string of \a message where it is stored, before
// RemoveName(): BMessage frees a removed field without clearing it.
void install_wipe_password(BMessage& message);
// SPDX-SnippetEnd

#endif // WORKER_THREAD_H
