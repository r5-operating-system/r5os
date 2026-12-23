/*
 * Copyright 2009, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2005-2008, Jérôme DUVAL.
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 *
 * SPDX-License-Identifier: MIT
 */

#include "LoaderInstall.h"

#include <new>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Entry.h>
#include <File.h>
#include <FindDirectory.h>
#include <Partition.h>
#include <Path.h>
#include <R5Admin.h>
#include <R5Storage.h>
#include <String.h>

#include "DiskList.h"
#include "InstallLog.h"
#include "PartitionTools.h"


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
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


static status_t
r5_write_loader_to(const BPath& mountPoint, const BPath& loaderPath,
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


/*!	R5's EFI loader on the disk's EFI partition (docs/design/INSTALLER.md,
	section 5). It asks nothing, and nothing that was there is lost.

	On a disk with no other system it is the fallback loader
	EFI/BOOT/BOOTX64.EFI, the installer's EFI loader path since step 1: a
	loader of Haiku's family (Haiku's or R5's, r5_is_haiku_loader()) is
	replaced, because R5's loader starts every Haiku and R5 volume; any
	other loader is kept under the first free _old name (BOOTX64_old.EFI,
	then BOOTX64_old1.EFI and so on), so a second installation never
	renames over the loader the first one kept.

	Next to another system (Windows: r5_prepare_partition() lets only that one
	through) it is EFI/R5/R5X64.EFI, in R5's own folder as Linux puts its
	loader in EFI/<distribution>, and nothing in EFI/BOOT or EFI/Microsoft
	is touched (owner, 14 Dec 2026). Only the firmware entry that
	r5_add_boot_entry() adds starts it then.

	"entryPath" gets the loader's path as the firmware names it
	("\EFI\R5\R5X64.EFI"), "ownFolder" whether it is in EFI/R5. If the
	new loader cannot be written (a full EFI partition), the kept one goes
	back and a half-written file is removed.
*/
status_t
r5_write_fallback_loader(partition_id efiID, BString& entryPath,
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
	status = r5_mount_partition(efiID, mountPoint, &mounted);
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
		status = r5_write_loader_to(mountPoint, loaderPath, folder.String(),
			name.String());
		if (status == B_OK)
			entryPath << "\\EFI\\" << folder << "\\" << name;
	}
	if (mounted)
		r5_unmount_partition(efiID);
	return status;
}


/*!	Step 3 of docs/design/INSTALLER.md: R5 first in the firmware's start
	menu, and the next start goes to the new disk even with the stick still
	in (r5_efi_add_boot_entry(), r5_efi_set_boot_next(), through
	sudo_server; the installer runs as root). "entryPath" is the loader
	r5_write_fallback_loader() wrote. Not fatal on a disk with R5 alone: the
	fallback file starts R5 on most computers (section 7). Next to Windows
	this entry is the only way to R5's menu; the window then shows the
	one-time command for Windows instead (_InstallFinished()).
	B_NOT_SUPPORTED on a BIOS start, in safe mode and for the stick itself;
	every result is one line in the log. "_number" gets the entry's number
	once the entry is added, also when BootNext then fails (R5 is first in
	BootOrder then), and -1 when no entry was added.
*/
status_t
r5_add_boot_entry(partition_id efiID, const BString& entryPath,
	int32& _number)
{
	BDiskDeviceRoster roster;
	_number = -1;
	BDiskDevice device;
	BPartition* partition = NULL;
	BPath path;
	uint16 number = 0;
	status_t status = roster.GetPartitionWithID(efiID, &device,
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
// SPDX-SnippetEnd
