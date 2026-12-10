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
#include <List.h>
#include <fs_volume.h>
#include <Partition.h>
#include <Path.h>
#include <StringFormat.h>
#include <StringList.h>
#include <TimeFormat.h>
#include <Volume.h>
#include <VolumeRoster.h>

#include <R5Admin.h>
#include <R5RecoveryPartition.h>
#include <R5Storage.h>
#include <StringForSize.h>

#include "DiskList.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RecoveryVolumes"


// #pragma mark - MainVolume


namespace {


// The BFS partitions on the disk recovery started from, in the order of
// the disk: not the recovery partition, not recovery's own volume. Recovery
// never looks at another disk (installer and recovery audit A1): Erase
// formats what it finds here.
class MainVolumeVisitor : public BDiskDeviceVisitor {
public:
	MainVolumeVisitor(partition_id bootDevice, partition_id bootPartition)
		:
		fBootDevice(bootDevice),
		fBootPartition(bootPartition)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		if (partition->ID() == fBootPartition
			|| partition->Device() == NULL
			|| partition->Device()->ID() != fBootDevice
			|| partition->ContentType() == NULL
			|| strcmp(partition->ContentType(), kPartitionTypeBFS) != 0
			|| r5_is_recovery_partition_type(partition->Type())) {
			return false;
		}
		fCandidates.AddItem((void*)(addr_t)partition->ID());
		return false;
	}

	int32 CountCandidates() const
	{
		return fCandidates.CountItems();
	}

	partition_id CandidateAt(int32 index) const
	{
		return (partition_id)(addr_t)fCandidates.ItemAt(index);
	}

private:
	partition_id	fBootDevice;
	partition_id	fBootPartition;
	BList			fCandidates;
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
	fPartitionID(-1),
	fDevice(-1),
	fEraseTarget(-1)
{
}


MainVolume::~MainVolume()
{
	// The volume stays mounted read-only until recovery restarts.
}


status_t
MainVolume::FindAndMount()
{
	fPath = "";
	fPartitionID = -1;
	fDevice = -1;
	fEraseTarget = -1;

	// Only the disk recovery started from (audit A1). Without knowing it,
	// no volume is used at all: Erase would not know which disk it is on.
	BDiskDeviceRoster roster;
	BVolume bootVolume;
	BDiskDevice bootDisk;
	BPartition* bootPartition = NULL;
	if (BVolumeRoster().GetBootVolume(&bootVolume) != B_OK
		|| roster.FindPartitionByVolume(bootVolume, &bootDisk,
			&bootPartition) != B_OK) {
		syslog(LOG_ERR, "Recovery: the disk recovery started from is not "
			"known\n");
		return fStatus = B_ENTRY_NOT_FOUND;
	}
	partition_id bootDeviceID = bootDisk.ID();
	MainVolumeVisitor visitor(bootDeviceID, bootPartition->ID());
	bootDisk.VisitEachDescendant(&visitor);

	// Every BFS partition on that disk, until one holds R5: a data
	// partition before R5's is unmounted again and the next one is tried
	// (audit A9).
	for (int32 i = 0; i < visitor.CountCandidates(); i++) {
		if (_TryPartition(visitor.CandidateAt(i), bootDeviceID) == B_OK) {
			syslog(LOG_INFO, "Recovery: R5 volume at %s, read-only\n",
				fPath.String());
			fEraseTarget = fPartitionID;
			return fStatus = B_OK;
		}
	}
	// R5 is not readable: Erase can still format R5's own partition, the
	// one right before the recovery partition (audit A10).
	if (BPartition* r5 = install_r5_partition_before(bootPartition)) {
		fEraseTarget = r5->ID();
		fDiskName.SetToFormat(B_TRANSLATE("Internal disk (%s)"),
			size_text(bootDisk.Size()).String());
		syslog(LOG_WARNING, "Recovery: R5's partition %" B_PRId32 " holds no "
			"readable R5; Erase can format it\n", fEraseTarget);
	}
	syslog(LOG_WARNING, "Recovery: no R5 volume found on the disk recovery "
		"started from\n");
	return fStatus = B_ENTRY_NOT_FOUND;
}


/*!	Mounts partition \a id read-only when it is not mounted, and keeps it
	when it holds R5 (system/packages, not through a link). A partition this
	call mounted and that holds no R5 is unmounted again.
*/
status_t
MainVolume::_TryPartition(int32 id, int32 bootDeviceID)
{
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition = NULL;
	status_t status = roster.GetPartitionWithID(id, &device, &partition);
	if (status != B_OK)
		return status;
	if (device.ID() != bootDeviceID)
		return B_NOT_ALLOWED;

	bool mountedHere = false;
	if (!partition->IsMounted()) {
		// Read-only: signing in, the states and copying files never write
		// to it (INSTALLER.md, section 16, point 4).
		status = partition->Mount(NULL, B_MOUNT_READ_ONLY);
		if (status < B_OK) {
			syslog(LOG_ERR, "Recovery: mounting partition %" B_PRId32
				" failed: %s\n", id, strerror(status));
			return status;
		}
		mountedHere = true;
		// Mount() updates the device, and its partition objects may be made
		// again: read the partition again by its ID, and ask the mounted
		// volume for its root, as WorkerThread::_MountPartition() does.
		status = roster.GetPartitionWithID(id, &device, &partition);
		if (status != B_OK) {
			syslog(LOG_ERR, "Recovery: partition %" B_PRId32 " gone after "
				"mounting: %s\n", id, strerror(status));
			return status;
		}
	}

	BVolume volume;
	BDirectory root;
	BPath mountPoint;
	status = partition->GetVolume(&volume);
	if (status == B_OK)
		status = volume.GetRootDirectory(&root);
	if (status == B_OK)
		status = mountPoint.SetTo(&root, NULL);

	bool holdsR5 = false;
	if (status == B_OK) {
		struct stat st;
		int fd = recovery_open(mountPoint.Path(), "system/packages",
			O_RDONLY | O_DIRECTORY, &st);
		if (fd >= 0) {
			holdsR5 = S_ISDIR(st.st_mode);
			close(fd);
		}
	}
	if (!holdsR5) {
		syslog(LOG_WARNING, "Recovery: partition %" B_PRId32 " holds no R5"
			"%s\n", id, mountedHere ? ", unmounted again" : "");
		if (mountedHere)
			partition->Unmount();
		return status != B_OK ? status : B_ENTRY_NOT_FOUND;
	}

	fPath = mountPoint.Path();
	fPartitionID = id;
	fDevice = volume.Device();
	fDiskName.SetToFormat(B_TRANSLATE("Internal disk (%s)"),
		size_text(device.Size()).String());
	return B_OK;
}


int
recovery_open(const char* root, const char* relative, int flags,
	struct stat* _st)
{
	// The R5 volume is not trusted: anyone with the disk in hand can put a
	// link anywhere on it (audit A4). Nothing on the way is followed, and
	// what is opened must be on the volume itself.
	struct stat rootStat;
	if (root == NULL || root[0] == '\0' || stat(root, &rootStat) != 0)
		return -1;
	int fd = r5_admin_open_nofollow(root, relative, flags);
	if (fd < 0)
		return -1;
	struct stat st;
	if (fstat(fd, &st) != 0 || st.st_dev != rootStat.st_dev) {
		close(fd);
		errno = B_NOT_ALLOWED;
		return -1;
	}
	if (_st != NULL)
		*_st = st;
	return fd;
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
	// Not through a link on the untrusted volume (audit A4).
	int fd = recovery_open(root, "system/packages/administrative",
		O_RDONLY | O_DIRECTORY, NULL);
	if (fd < 0)
		return 0;
	DIR* dir = fdopendir(fd);
	if (dir == NULL) {
		close(fd);
		return 0;
	}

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
	// people are listed here too. No link is followed on the way, as
	// r5_admin_volume_administrators() reads it (audit A4).
	struct stat st;
	int fd = recovery_open(root, "system/settings/etc/passwd", O_RDONLY, &st);
	if (fd < 0)
		return 0;
	if (!S_ISREG(st.st_mode) || st.st_size > 1024 * 1024) {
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
		// Only /boot/home and /boot/home/users/<one name>: no "..", no
		// further folders, no link on the way (audit A4). The passwd file
		// of a disk that was in someone else's hands is not trusted.
		BString home = fields.StringAt(5);
		BString relative;
		if (home == "/boot/home")
			relative = "home";
		else if (home.StartsWith("/boot/home/users/")) {
			// One name, not hidden, and never the shared folder
			// (r5_admin_is_account_home(), 10 Dec 2026).
			if (!r5_admin_is_account_home(home.String()))
				continue;
			BString name(home.String() + strlen("/boot/home/users/"));
			relative << "home/users/" << name;
		} else
			continue;

		int homeFD = recovery_open(root, relative.String(),
			O_RDONLY | O_DIRECTORY, &st);
		if (homeFD < 0)
			continue;
		close(homeFD);
		if (!S_ISDIR(st.st_mode))
			continue;
		BString onVolume(root);
		onVolume << '/' << relative;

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

	BDiskDeviceRoster diskRoster;
	BVolume volume;
	while (roster.GetNextVolume(&volume) == B_OK) {
		if (volume == bootVolume || !volume.IsPersistent()
			|| volume.IsReadOnly()) {
			continue;
		}
		// A USB stick, a memory card, and also a USB hard disk or SSD that
		// says its media is fixed (audit A6): the rule of the mount_server
		// (r5_is_external_disk(), libr5storage). Never an internal disk.
		BDiskDevice device;
		BPartition* partition = NULL;
		if (diskRoster.FindPartitionByVolume(volume, &device, &partition)
				!= B_OK
			|| !r5_is_external_disk(&device)) {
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
