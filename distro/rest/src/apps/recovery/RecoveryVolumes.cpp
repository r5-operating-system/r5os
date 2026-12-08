/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "RecoveryVolumes.h"

#include <dirent.h>
#include <errno.h>
#include <new>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <Catalog.h>
#include <DateFormat.h>
#include <Directory.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <DiskDeviceVisitor.h>
#include <Entry.h>
#include <fs_volume.h>
#include <Partition.h>
#include <Path.h>
#include <StringFormat.h>
#include <StringList.h>
#include <TimeFormat.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <R5RecoveryPartition.h>
#include <StringForSize.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecoveryVolumes"


// #pragma mark - MainVolume


namespace {


// The R5 volumes on fixed disks: BFS, not the recovery partition.
class MainVolumeVisitor : public BDiskDeviceVisitor {
public:
	MainVolumeVisitor(partition_id bootDevice, partition_id bootPartition)
		:
		fBootDevice(bootDevice),
		fBootPartition(bootPartition),
		fFirst(-1),
		fFirstDevice(-1),
		fSameDisk(-1)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		if (partition->ID() == fBootPartition
			|| partition->Device()->IsRemovableMedia()
			|| partition->ContentType() == NULL
			|| strcmp(partition->ContentType(), kPartitionTypeBFS) != 0
			|| r5_is_recovery_partition_type(partition->Type())) {
			return false;
		}
		if (partition->Device()->ID() == fBootDevice) {
			if (fSameDisk < 0)
				fSameDisk = partition->ID();
		} else if (fFirst < 0) {
			fFirst = partition->ID();
			fFirstDevice = partition->Device()->ID();
		}
		return false;
	}

	partition_id Chosen() const
	{
		return fSameDisk >= 0 ? fSameDisk : fFirst;
	}

private:
	partition_id	fBootDevice;
	partition_id	fBootPartition;
	partition_id	fFirst;
	partition_id	fFirstDevice;
	partition_id	fSameDisk;
};


BString
size_text(off_t bytes)
{
	char buffer[64];
	return BString(BPrivate::string_for_size((double)bytes, buffer,
		sizeof(buffer)));
}


}	// namespace


MainVolume::MainVolume()
	:
	fStatus(B_NO_INIT),
	fPartitionID(-1)
{
}


MainVolume::~MainVolume()
{
	// The volume stays mounted read-only until recovery restarts.
}


status_t
MainVolume::FindAndMount()
{
	BDiskDeviceRoster roster;
	BVolume bootVolume;
	BDiskDevice bootDisk;
	BPartition* bootPartition = NULL;
	partition_id bootDeviceID = -1;
	partition_id bootPartitionID = -1;
	if (BVolumeRoster().GetBootVolume(&bootVolume) == B_OK
		&& roster.FindPartitionByVolume(bootVolume, &bootDisk,
			&bootPartition) == B_OK) {
		bootDeviceID = bootDisk.ID();
		bootPartitionID = bootPartition->ID();
	}

	MainVolumeVisitor visitor(bootDeviceID, bootPartitionID);
	roster.VisitEachPartition(&visitor);
	partition_id id = visitor.Chosen();
	if (id < 0) {
		syslog(LOG_WARNING, "Recovery: no R5 volume found\n");
		return fStatus = B_ENTRY_NOT_FOUND;
	}

	BDiskDevice device;
	BPartition* partition = NULL;
	status_t status = roster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return fStatus = status;

	if (!partition->IsMounted()) {
		// Read-only: signing in, the states and copying files never write
		// to it (INSTALLER.md, section 16, point 4).
		status = partition->Mount(NULL, B_MOUNT_READ_ONLY);
		if (status < B_OK) {
			syslog(LOG_ERR, "Recovery: mounting the R5 volume failed: %s\n",
				strerror(status));
			return fStatus = status;
		}
	}

	BPath mountPoint;
	status = partition->GetMountPoint(&mountPoint);
	if (status != B_OK)
		return fStatus = status;

	BString packages(mountPoint.Path());
	packages << "/system/packages";
	struct stat st;
	if (stat(packages.String(), &st) != 0 || !S_ISDIR(st.st_mode)) {
		syslog(LOG_WARNING, "Recovery: %s holds no R5\n", mountPoint.Path());
		return fStatus = B_ENTRY_NOT_FOUND;
	}

	fPath = mountPoint.Path();
	fPartitionID = id;
	fDiskName.SetToFormat(B_TRANSLATE("Internal disk (%s)"),
		size_text(device.Size()).String());
	syslog(LOG_INFO, "Recovery: R5 volume at %s, read-only\n", fPath.String());
	return fStatus = B_OK;
}


// #pragma mark - package states


static bool
parse_state_time(const char* folder, time_t& when)
{
	// Haiku's package daemon names them state_<%Y-%m-%d_%H:%M:%S>.
	struct tm tm;
	memset(&tm, 0, sizeof(tm));
	if (sscanf(folder, "state_%d-%d-%d_%d:%d:%d", &tm.tm_year, &tm.tm_mon,
			&tm.tm_mday, &tm.tm_hour, &tm.tm_min, &tm.tm_sec) != 6) {
		return false;
	}
	tm.tm_year -= 1900;
	tm.tm_mon -= 1;
	tm.tm_isdst = -1;
	when = mktime(&tm);
	return when != (time_t)-1;
}


static bool
is_today(time_t when)
{
	time_t now = time(NULL);
	struct tm a;
	struct tm b;
	localtime_r(&when, &a);
	localtime_r(&now, &b);
	return a.tm_year == b.tm_year && a.tm_yday == b.tm_yday;
}


static BString
day_text(time_t when)
{
	// "3 December" in the person's language.
	BDateFormat format;
	BString text;
	format.SetDateFormat(B_LONG_DATE_FORMAT, "d MMMM");
	if (format.Format(text, when, B_LONG_DATE_FORMAT) != B_OK)
		text = "";
	return text;
}


static int
compare_states(const PackageState* a, const PackageState* b)
{
	if (a->when == b->when)
		return 0;
	return a->when > b->when ? -1 : 1;
}


int32
recovery_package_states(const char* root, PackageStateList& states)
{
	states.MakeEmpty();
	BString path(root);
	path << "/system/packages/administrative";
	DIR* dir = opendir(path.String());
	if (dir == NULL)
		return 0;

	BTimeFormat timeFormat;
	while (struct dirent* entry = readdir(dir)) {
		time_t when;
		if (strncmp(entry->d_name, "state_", 6) != 0
			|| !parse_state_time(entry->d_name, when)) {
			continue;
		}
		PackageState* state = new(std::nothrow) PackageState;
		if (state == NULL)
			break;
		state->folder = entry->d_name;
		state->when = when;

		BString clock;
		timeFormat.Format(clock, when, B_SHORT_TIME_FORMAT);
		if (is_today(when)) {
			state->title.SetToFormat(B_TRANSLATE("Today, %s"),
				clock.String());
			state->summary = B_TRANSLATE("Before today's update");
		} else {
			BString day = day_text(when);
			state->title.SetToFormat(B_TRANSLATE_COMMENT("%s, %s",
				"\"3 December, 09:41\": the day, then the time"),
				day.String(), clock.String());
			state->summary.SetToFormat(
				B_TRANSLATE("Before the update of %s"), day.String());
		}
		states.AddItem(state);
	}
	closedir(dir);

	states.SortItems(compare_states);
	return states.CountItems();
}


// #pragma mark - homes


int32
recovery_home_owners(const char* root, HomeOwnerList& owners)
{
	owners.MakeEmpty();

	// The same file r5_admin_volume_administrators() reads; standard
	// people are listed here too.
	BString passwdPath(root);
	passwdPath << "/system/settings/etc/passwd";
	int fd = open(passwdPath.String(), O_RDONLY | O_NOFOLLOW);
	if (fd < 0)
		return 0;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_size > 1024 * 1024) {
		close(fd);
		return 0;
	}
	BString text;
	char* buffer = text.LockBuffer(st.st_size + 1);
	ssize_t bytesRead = buffer != NULL ? read(fd, buffer, st.st_size) : -1;
	close(fd);
	text.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);

	BStringList lines;
	text.Split("\n", true, lines);
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		BStringList fields;
		lines.StringAt(i).Split(":", false, fields);
		if (fields.CountStrings() < 7)
			continue;
		BString home = fields.StringAt(5);
		if (home != "/boot/home" && !home.StartsWith("/boot/home/users/"))
			continue;

		BString onVolume(root);
		onVolume << home.String() + 5;
			// "/boot/home..." becomes "<root>/home..."
		if (stat(onVolume.String(), &st) != 0 || !S_ISDIR(st.st_mode))
			continue;

		HomeOwner* owner = new(std::nothrow) HomeOwner;
		if (owner == NULL)
			break;
		owner->login = fields.StringAt(0);
		owner->realName = fields.StringAt(4);
		if (owner->realName.IsEmpty())
			owner->realName = owner->login;
		owner->home = onVolume;
		owner->size = -1;
		owners.AddItem(owner);
	}
	return owners.CountItems();
}


static off_t
folder_size(const char* path, int32 depth)
{
	if (depth > 64)
		return 0;
	DIR* dir = opendir(path);
	if (dir == NULL)
		return 0;
	off_t total = 0;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		BString child(path);
		child << '/' << entry->d_name;
		struct stat st;
		if (lstat(child.String(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			total += folder_size(child.String(), depth + 1);
		else if (S_ISREG(st.st_mode))
			total += st.st_size;
	}
	closedir(dir);
	return total;
}


off_t
recovery_folder_size(const char* path, bool skipUsers)
{
	if (!skipUsers)
		return folder_size(path, 0);

	// The administrator's home holds the other homes in "users".
	DIR* dir = opendir(path);
	if (dir == NULL)
		return 0;
	off_t total = 0;
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0
			|| strcmp(entry->d_name, "users") == 0) {
			continue;
		}
		BString child(path);
		child << '/' << entry->d_name;
		struct stat st;
		if (lstat(child.String(), &st) != 0)
			continue;
		if (S_ISDIR(st.st_mode))
			total += folder_size(child.String(), 1);
		else if (S_ISREG(st.st_mode))
			total += st.st_size;
	}
	closedir(dir);
	return total;
}


// #pragma mark - copy targets


int32
recovery_copy_targets(CopyTargetList& targets)
{
	targets.MakeEmpty();
	BVolumeRoster roster;
	BVolume bootVolume;
	roster.GetBootVolume(&bootVolume);

	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume == bootVolume || !volume.IsPersistent()
			|| !volume.IsRemovable() || volume.IsReadOnly()) {
			continue;
		}
		BDirectory rootDirectory;
		BEntry rootEntry;
		BPath rootPath;
		if (volume.GetRootDirectory(&rootDirectory) != B_OK
			|| rootDirectory.GetEntry(&rootEntry) != B_OK
			|| rootEntry.GetPath(&rootPath) != B_OK) {
			continue;
		}
		char name[B_FILE_NAME_LENGTH];
		if (volume.GetName(name) != B_OK)
			strlcpy(name, rootPath.Leaf(), sizeof(name));

		CopyTarget* target = new(std::nothrow) CopyTarget;
		if (target == NULL)
			break;
		target->name = name;
		target->path = rootPath.Path();
		target->capacity = volume.Capacity();
		target->free = volume.FreeBytes();
		targets.AddItem(target);
	}
	return targets.CountItems();
}
