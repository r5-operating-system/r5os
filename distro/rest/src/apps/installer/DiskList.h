/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef DISK_LIST_H
#define DISK_LIST_H


#include <DiskDeviceDefs.h>
#include <ObjectList.h>
#include <String.h>
#include <StringList.h>


class BBitmap;
class BDiskDevice;
class BPartition;


// One card on "Choose a partition": a partition, or free space between
// partitions (docs/design/INSTALLER.md, P9).
struct InstallPartition {
								InstallPartition();

			partition_id		id;
				// -1 for free space
			partition_id		parent;
				// the partitioning system the free space belongs to
			off_t				offset;
			off_t				size;
			BString				title;
			BString				name;
				// the volume's own name, empty when it has none; the erase
				// alert names the partition by it
			bool				freeSpace;
			bool				selectable;
			bool				hasFiles;
				// something that will be erased: a file system, or contents
				// that cannot be read (encrypted, or not known to R5)
			bool				tooSmall;
				// gray only because it is smaller than neededSize
			bool				earlierR5;
				// R5 of an earlier or stopped installation
				// (install_is_earlier_r5()): also usable next to Windows
			bool				fits;
				// R5 and its recovery partition fit here, whatever the
				// disk's other rules say; the window uses it when
				// SystemCheck finds a system the scan did not see
			off_t				neededSize;
				// the smallest size that fits at this place
				// (install_partition_needed()); the card says it when
				// tooSmall
};


// One card on "Choose a disk" (P7).
struct InstallDisk {
								InstallDisk();
								~InstallDisk();

			partition_id		id;
			BString				name;
			BString				model;
				// the device's own name (BPartition::Name() of the device,
				// B_GET_DEVICE_NAME), as DriveSetup shows it; may be empty
			BString				path;
			off_t				size;
			BString				contents;
				// "Windows", "Files", "Empty"; the window puts the names of
				// the systems SystemCheck found here ("Windows and Ubuntu")
			BString				layout;
				// the partitions' places, sizes and types: SystemCheck's
				// answer is kept for this layout
			BStringList			systems;
				// the systems SystemCheck found, Windows first (B8 names);
				// empty until it has looked
			bool				hasWindows;
			bool				otherSystem;
				// Windows, Linux, macOS or another system: its partitions
				// stay gray; only free space next to Windows can be used
			bool				nextToWindows;
				// Windows is the only other system and the disk has an EFI
				// partition: its free space can take R5, whose loader goes
				// to EFI/R5 (owner, 14 Dec 2026)
			bool				windowsAsleep;
				// SystemCheck found Windows hibernated or in Fast Startup:
				// nothing next to it can be chosen
			bool				hasESP;
				// a GUID partition map with an EFI system partition
			bool				supported;
				// R5 can start from it (install_check_sector_size());
				// false: nothing on it can be chosen
			bool				selectable;
				// erasing it fits (install_erased_disk_fits())
			off_t				neededSize;
				// the smallest disk that erasing takes
				// (install_erased_disk_needed()); a gray card says it
			off_t				partitionNeeded;
				// the smallest partition or free space that "Choose a
				// partition myself" takes on this disk
				// (install_partition_needed())
			float				systemFraction;
			float				usedFraction;
			BBitmap*			icon;
			BObjectList<InstallPartition, true> partitions;
};


class DiskList {
public:
								DiskList();

			status_t			Scan(float iconSide);
			int32				CountDisks() const;
			InstallDisk*		DiskAt(int32 index) const;
			InstallDisk*		DiskWithID(partition_id id) const;
			partition_id		SourcePartition() const
									{ return fSource; }
			off_t				MinimumSize() const
									{ return fMinimumSize; }
				// what R5 itself needs; the recovery partition comes on
				// top (Scan() and the worker add it)

private:
			BObjectList<InstallDisk, true> fDisks;
			partition_id		fSource;
			off_t				fMinimumSize;
};


// The GPT type name of an EFI system partition. Haiku has no public
// constant for it: kPartitionTypeEFI is the GUID partition map itself.
extern const char* kInstallEFIType;
// The EFI partition that erasing a disk makes. FAT32 needs 65525 clusters:
// with 4096-byte sectors that is 256 MiB and a little, so 300 MiB, as
// Microsoft advises for such disks.
static const off_t kInstallEFISize = 300LL * 1024 * 1024;

// The EFI system partition (FAT) of a disk with a GUID partition map, or -1.
partition_id install_find_esp(BDiskDevice& device);
// True when Windows, Linux, macOS or another system is on the disk. When
// the disk's EFI partition is mounted, its start files count too
// (install_esp_has_other_system()).
bool install_has_other_system(BDiskDevice& device);
// True when a system other than Windows is on the disk: by a partition
// type (Linux, Apple, a dynamic disk, ...), or, when the disk's EFI
// partition is mounted, by its start files
// (install_esp_has_non_windows_system()).
bool install_has_non_windows_system(BDiskDevice& device);
// True when the EFI partition mounted at mountPoint holds the start
// files of another system: a folder under EFI that BSystemCheck counts as a
// system (Microsoft, ubuntu, ...; r5_get_esp_system_folders()), or a
// fallback loader in EFI/BOOT (BOOTX64.EFI and the like) that is not of
// Haiku's family. windows is set when the folder is Microsoft's. This
// sees a Windows that is not mounted and has no reserved or recovery
// partition, which the partition types alone do not.
bool install_esp_has_other_system(const char* mountPoint, bool* windows);
// True when the EFI partition mounted at mountPoint holds the start files
// of a system other than Windows: a system folder that is not Microsoft's,
// or, without a Microsoft folder, a fallback loader in EFI/BOOT that is not
// of Haiku's family. With Windows there, the fallback loader counts as
// Windows' own; R5 never touches it then.
bool install_esp_has_non_windows_system(const char* mountPoint);
// True when R5 may format this partition: writable, no partitions inside,
// BFS or no file system with no type or the BFS type, and not a start,
// reserved or recovery partition. The window greys the other cards and the
// worker checks it again before it writes. The size is not checked.
bool install_partition_usable(BPartition* partition);
// The disk's partitions as one string: its own size, and the place, size,
// type and file system of each partition. A mount does not change it. A card
// swapped in its reader keeps the disk's number, so the erase question, the
// window and the worker compare this too.
BString install_disk_layout(BPartition* disk);
// The size in bytes of the sectors the disk is addressed in, from its
// geometry. BPartition::BlockSize() of a disk is not that: a file system on
// the whole disk puts its own block size there. An error when the disk cannot
// be asked.
status_t install_sector_size(const BDiskDevice& device, uint32& sectorSize);
// B_NOT_SUPPORTED when R5 cannot start from the disk: the boot loader knows
// disks with sectors of 512 bytes, and of 4096 when the computer started through
// EFI. Another error when the disk cannot be asked. The window greys the disk
// and the worker refuses it by this, for every way to install, before anything
// is deleted.
status_t install_check_sector_size(const BDiskDevice& device);
// The smallest disk or partition R5 is installed on (4 GB).
off_t install_minimum_floor();
// The R5 recovery partition already on the disk (an earlier R5's, of the
// size the installer makes), or -1. "Choose a partition myself" uses it
// again; without one the choice must hold 6 GB more for a new one
// (docs/design/INSTALLER.md, section 16).
partition_id install_find_recovery(BDiskDevice& device);
// Up to the next 1 MiB boundary, as Windows and Linux align partitions.
off_t install_align_up(off_t offset);
// Down to the 1 MiB boundary before it.
off_t install_align_down(off_t offset);
// The bytes R5's partition gets in the space of "size" bytes at "offset"
// when a new recovery partition of 6 GB takes the end of it, both on
// 1 MiB boundaries, exactly as r5_create_r5_and_recovery() places
// them. 0 or less when they do not fit (installer and recovery audit A2).
off_t install_room_next_to_recovery(off_t offset, off_t size);
// True when a disk of "diskSize" bytes, erased, holds R5 of "minimum"
// bytes (its EFI partition included) next to a new recovery partition:
// the GUID partition map at both ends, the EFI partition of 300 MiB and
// the 1 MiB boundaries are counted, on the safe side, as
// r5_prepare_whole_disk() lays the disk out. The window and the
// worker use the same rule, and the worker checks it before it erases.
bool install_erased_disk_fits(off_t diskSize, off_t minimum);
// The smallest disk that install_erased_disk_fits() takes for "minimum":
// the number a gray disk card shows (#5199).
off_t install_erased_disk_needed(off_t minimum);
// The smallest partition or free space at "offset" that "Choose a partition
// myself" takes: "minimum" when the disk has a recovery partition to use
// again, else room for R5 and a new recovery partition, with the 1 MiB
// boundaries of install_room_next_to_recovery(). The number a gray
// partition card shows (#5199).
off_t install_partition_needed(off_t offset, off_t minimum,
	bool hasRecovery);
// R5's partition as the installer lays it out: the partition of R5's
// partition type right before "recovery", the recovery partition, in the
// same partition map, with nothing between them. Its file system may be
// damaged or gone. NULL when there is none.
BPartition* install_r5_partition_before(BPartition* recovery);
// True when "partition" is that one, before the disk's own recovery
// partition: what an earlier or a stopped installation of R5 left. It may be
// used again next to Windows, where no other partition may. The window and
// the worker use the same rule.
bool install_is_earlier_r5(BDiskDevice& device, BPartition* partition);

// The text of the recovery marker (R5_RECOVERY_MARKER): it says which
// partition holds the R5 that recovery belongs to, by its place and size on
// the disk. A recovery partition that is used again is not always right
// after its R5.
BString install_recovery_marker_text(const BPartition* r5);
// The partition of the R5 that the running recovery system belongs to, on
// the disk of "recovery", the partition it started from: the one its marker
// names, whatever is in it now. A marker from before 23 Dec 2026 names
// none; then it is install_r5_partition_before(). NULL when there is none:
// recovery then reads and erases nothing, never another system's partition
// (installer audit of 23 Dec 2026, finding 1).
BPartition* install_recovery_r5_partition(BPartition* recovery);

// Haiku's string_for_size(), as DriveSetup and Tracker show a size.
BString install_size_string(off_t bytes);
// "Samsung SSD 980 · " before \a rest, or \a rest alone when the disk gives
// no model name (owner, 7 Dec 2026).
BString install_with_model(const InstallDisk* disk, const BString& rest);
// "Samsung SSD 980, 476.9 GB", or the size alone: the parenthesis of the
// erase alert.
BString install_disk_detail(const InstallDisk* disk);


#endif	// DISK_LIST_H
