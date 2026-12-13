/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ArchiveMounts.h"

#include <Autolock.h>
#include <Message.h>
#include <OS.h>
#include <fs_info.h>
#include <fs_volume.h>

#include <MountServer.h>

#include <dirent.h>
#include <errno.h>
#include <grp.h>
#include <limits.h>
#include <new>
#include <pwd.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>


// Owned by uid 0 and 0755: a mount point is a folder of its own in it.
// It is on the boot volume, so Tracker puts no icon on the desktop for a
// volume mounted there.
static const char* kMountBase = "/boot/system/var/r5-archives";
static const int32 kMaxMountsPerUser = 32;


struct ArchiveMounts::Mount {
	dev_t		device;
	dev_t		archiveDevice;
	ino_t		archiveNode;
	uid_t		uid;
	gid_t		gid;
	team_id		team;
	BString		archive;
	BString		mountPoint;
	bool		released;
	bool		mounting;
		// a slot taken while fs_mount_volume() runs without fLock
};


// True when "uid" (with "gid" and its other groups) may do "mode" (R_OK,
// X_OK) with what "st" describes.
static bool
may_access(const struct stat& st, uid_t uid, gid_t gid, const gid_t* groups,
	int groupCount, int mode)
{
	if (uid == 0)
		return true;
	mode_t bits;
	bool inGroup = st.st_gid == gid;
	for (int i = 0; !inGroup && i < groupCount; i++)
		inGroup = groups[i] == st.st_gid;
	if (st.st_uid == uid)
		bits = (st.st_mode >> 6) & 7;
	else if (inGroup)
		bits = (st.st_mode >> 3) & 7;
	else
		bits = st.st_mode & 7;
	return (bits & mode) == (mode_t)mode;
}


// The person may read the file at "path" (no link in it any more): every
// folder on the way can be entered and the file read, by the rules of
// that person's uid and groups. Also used for disk images (DiskImages.cpp).
status_t
check_readable(const char* path, uid_t uid, gid_t gid, struct stat& file)
{
	gid_t groups[64];
	int groupCount = 0;
	struct passwd pwd;
	struct passwd* result = NULL;
	char buffer[1024];
	if (getpwuid_r(uid, &pwd, buffer, sizeof(buffer), &result) == 0
		&& result != NULL) {
		groupCount = 64;
		if (getgrouplist(pwd.pw_name, gid, groups, &groupCount) < 0)
			groupCount = 0;
	}

	BString walked;
	const char* p = path;
	while (true) {
		const char* slash = strchr(p + 1, '/');
		if (slash == NULL)
			break;
		walked.SetTo(path, slash - path);
		struct stat st;
		if (lstat(walked.String(), &st) != 0)
			return errno;
		if (!S_ISDIR(st.st_mode))
			return B_NOT_A_DIRECTORY;
		if (!may_access(st, uid, gid, groups, groupCount, X_OK))
			return B_PERMISSION_DENIED;
		p = slash;
	}
	if (lstat(path, &file) != 0)
		return errno;
	if (!S_ISREG(file.st_mode))
		return B_BAD_TYPE;
	if (!may_access(file, uid, gid, groups, groupCount, R_OK))
		return B_PERMISSION_DENIED;
	return B_OK;
}


static status_t
make_base()
{
	struct stat st;
	if (lstat(kMountBase, &st) == 0) {
		if (!S_ISDIR(st.st_mode) || st.st_uid != 0)
			return B_NOT_ALLOWED;
		if ((st.st_mode & 0777) != 0755)
			chmod(kMountBase, 0755);
		return B_OK;
	}
	if (mkdir(kMountBase, 0755) != 0)
		return errno;
	chmod(kMountBase, 0755);
	return B_OK;
}


ArchiveMounts::ArchiveMounts()
	:
	fLock("archive mounts"),
	fNextNumber(1),
	fQuitSem(-1),
	fPulseThread(-1)
{
	// What an earlier mount server left: empty mount points.
	_CleanUp();

	// A mount that was busy when it was released, or whose program died,
	// is tried again every 3 seconds. A thread of its own, not a
	// BMessageRunner: the pulse must not depend on the registrar.
	fQuitSem = create_sem(0, "archive mounts quit");
	if (fQuitSem >= 0) {
		fPulseThread = spawn_thread(&_PulseThread, "archive mounts pulse",
			B_LOW_PRIORITY, this);
		if (fPulseThread >= 0)
			resume_thread(fPulseThread);
	}
}


ArchiveMounts::~ArchiveMounts()
{
	if (fQuitSem >= 0)
		delete_sem(fQuitSem);
	if (fPulseThread >= 0) {
		status_t result;
		wait_for_thread(fPulseThread, &result);
	}
}


/*static*/ status_t
ArchiveMounts::_PulseThread(void* data)
{
	ArchiveMounts* self = (ArchiveMounts*)data;
	while (acquire_sem_etc(self->fQuitSem, 1, B_RELATIVE_TIMEOUT, 3000000)
			== B_TIMED_OUT) {
		self->Pulse();
	}
	return B_OK;
}


void
ArchiveMounts::_CleanUp()
{
	DIR* dir = opendir(kMountBase);
	if (dir == NULL)
		return;
	dev_t baseDevice = dev_for_path(kMountBase);
	while (struct dirent* entry = readdir(dir)) {
		if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0)
			continue;
		BString path(kMountBase);
		path << "/" << entry->d_name;
		// Only folders that are no mount any more.
		if (dev_for_path(path.String()) == baseDevice)
			rmdir(path.String());
	}
	closedir(dir);
}


ArchiveMounts::Mount*
ArchiveMounts::_Find(dev_t device)
{
	for (int32 i = 0; i < fMounts.CountItems(); i++) {
		Mount* mount = fMounts.ItemAt(i);
		if (!mount->mounting && mount->device == device)
			return mount;
	}
	return NULL;
}


status_t
ArchiveMounts::_Mount(const char* requested, const r5_admin_sender& sender,
	dev_t* _device)
{
	if (requested == NULL || requested[0] != '/')
		return B_BAD_VALUE;
	char resolved[PATH_MAX];
	if (realpath(requested, resolved) == NULL)
		return errno;

	struct stat file;
	status_t status = check_readable(resolved, sender.uid, sender.gid, file);
	if (status != B_OK) {
		syslog(LOG_NOTICE, "mount_server: no archive mount of %s for uid %d: "
			"%s", resolved, (int)sender.uid, strerror(status));
		return status;
	}

	// fLock is not held while the archive is mounted: that starts a
	// userlandfs server and reads the archive, and the pulse thread would
	// wait for all of it. A "mounting" slot counts for the limit meanwhile.
	fLock.Lock();
	int32 ofThisUser = 0;
	for (int32 i = 0; i < fMounts.CountItems(); i++) {
		Mount* mount = fMounts.ItemAt(i);
		if (mount->uid != sender.uid)
			continue;
		ofThisUser++;
		if (mount->mounting)
			continue;
		if (mount->archiveDevice == file.st_dev
			&& mount->archiveNode == file.st_ino) {
			fs_info info;
			if (fs_stat_dev(mount->device, &info) == 0) {
				mount->released = false;
				mount->team = sender.team;
				*_device = mount->device;
				fLock.Unlock();
				return B_OK;
			}
		}
	}
	if (ofThisUser >= kMaxMountsPerUser) {
		fLock.Unlock();
		return B_BUSY;
	}

	Mount* slot = new(std::nothrow) Mount;
	if (slot == NULL || !fMounts.AddItem(slot)) {
		delete slot;
		fLock.Unlock();
		return B_NO_MEMORY;
	}
	slot->device = -1;
	slot->archiveDevice = file.st_dev;
	slot->archiveNode = file.st_ino;
	slot->uid = sender.uid;
	slot->gid = sender.gid;
	slot->team = sender.team;
	slot->archive = resolved;
	slot->released = false;
	slot->mounting = true;
	BString mountPoint;
	mountPoint.SetToFormat("%s/%d-%" B_PRId32, kMountBase, (int)sender.uid,
		fNextNumber++);
	slot->mountPoint = mountPoint;
	fLock.Unlock();

	status = _MountSlot(slot, resolved, file, sender);

	BAutolock _(fLock);
	if (status != B_OK) {
		fMounts.RemoveItem(slot);
		return status;
	}
	slot->mounting = false;
	*_device = slot->device;
	return B_OK;
}


// Mounts the archive for a slot taken in _Mount(), without fLock. The slot
// stays in the list and is not touched by anyone else while "mounting".
status_t
ArchiveMounts::_MountSlot(Mount* slot, const char* resolved,
	const struct stat& file, const r5_admin_sender& sender)
{
	status_t status = make_base();
	if (status != B_OK)
		return status;
	const BString& mountPoint = slot->mountPoint;
	// The person's own folder, closed to others, also before the mount
	// covers it.
	if (mkdir(mountPoint.String(), 0700) != 0)
		return errno;
	chown(mountPoint.String(), sender.uid, sender.gid);

	// archivefs checks that the file it opens is the one checked here.
	// "archivefs:<uid>" starts a userlandfs server of its own for each
	// person, which gives up uid 0 for that person's before it reads the
	// archive: a zip someone made is never parsed as root.
	BString parameters;
	parameters.SetToFormat("archivefs:%u %u %u %" B_PRIdDEV " %" B_PRIdINO
		" %s", (unsigned)sender.uid, (unsigned)sender.uid,
		(unsigned)sender.gid, file.st_dev, file.st_ino, resolved);
	dev_t device = fs_mount_volume(mountPoint.String(), NULL, "userlandfs",
		B_MOUNT_READ_ONLY, parameters.String());
	if (device < 0) {
		rmdir(mountPoint.String());
		syslog(LOG_NOTICE, "mount_server: archivefs did not mount %s: %s",
			resolved, strerror(device));
		return device;
	}

	slot->device = device;
	return B_OK;
}


bool
ArchiveMounts::_TryUnmount(Mount* mount)
{
	fs_info info;
	if (fs_stat_dev(mount->device, &info) == 0) {
		if (fs_unmount_volume(mount->mountPoint.String(), 0) != B_OK)
			return false;
	}
	rmdir(mount->mountPoint.String());
	return true;
}


status_t
ArchiveMounts::_Release(dev_t device, const r5_admin_sender& sender)
{
	BAutolock _(fLock);
	Mount* mount = _Find(device);
	if (mount == NULL)
		return B_ENTRY_NOT_FOUND;
	if (sender.uid != 0 && sender.uid != mount->uid)
		return B_PERMISSION_DENIED;
	mount->released = true;
	if (_TryUnmount(mount))
		delete fMounts.RemoveItemAt(fMounts.IndexOf(mount));
	return B_OK;
}


status_t
ArchiveMounts::_Source(dev_t device, const r5_admin_sender& sender,
	BString& path)
{
	BAutolock _(fLock);
	Mount* mount = _Find(device);
	if (mount == NULL)
		return B_ENTRY_NOT_FOUND;
	if (sender.uid != 0 && sender.uid != mount->uid)
		return B_PERMISSION_DENIED;
	path = mount->archive;
	return B_OK;
}


void
ArchiveMounts::HandleRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	status_t status;
	switch (request->what) {
		case kMountArchive:
		{
			dev_t device = -1;
			status = _Mount(request->GetString("path", NULL), sender, &device);
			if (status == B_OK)
				reply->AddInt32("device", device);
			break;
		}
		case kReleaseArchive:
			status = _Release(request->GetInt32("device", -1), sender);
			break;
		case kArchiveSource:
		{
			BString path;
			status = _Source(request->GetInt32("device", -1), sender, path);
			if (status == B_OK)
				reply->AddString("path", path);
			break;
		}
		default:
			status = B_BAD_VALUE;
			break;
	}
	reply->AddInt32("error", status);
}


void
ArchiveMounts::Pulse()
{
	BAutolock _(fLock);
	for (int32 i = fMounts.CountItems() - 1; i >= 0; i--) {
		Mount* mount = fMounts.ItemAt(i);
		if (mount->mounting)
			continue;
		fs_info info;
		bool gone = fs_stat_dev(mount->device, &info) != 0;
		team_info team;
		bool orphaned = get_team_info(mount->team, &team) != B_OK;
		if (gone || mount->released || orphaned) {
			if (_TryUnmount(mount))
				delete fMounts.RemoveItemAt(i);
		}
	}
}
