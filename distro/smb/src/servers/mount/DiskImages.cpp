/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DiskImages.h"

#include <Autolock.h>
#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <DiskDeviceTypes.h>
#include <DiskDeviceVisitor.h>
#include <Message.h>
#include <Partition.h>
#include <Path.h>
#include <fs_info.h>
#include <fs_volume.h>

#include <MountServer.h>

#include "ArchiveMounts.h"

#include <errno.h>
#include <fcntl.h>
#include <grp.h>
#include <limits.h>
#include <new>
#include <pwd.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <syslog.h>
#include <unistd.h>


static const int32 kMaxImagesPerUser = 8;
// What is compared between the image as the person reads it and the disk
// that was registered: the start (the ISO 9660 and UDF descriptors) and
// blocks at places chosen after the registration.
static const size_t kHeadSize = 64 * 1024;
static const size_t kSampleSize = 2048;
static const int kRandomSamples = 8;


struct DiskImages::Image {
	partition_id	device;
	dev_t			volume;
	uid_t			uid;
	dev_t			fileDevice;
	ino_t			fileNode;
	BString			path;
	bool			mounting;
		// a slot taken while the image is registered and mounted without
		// fLock
	bool			forced;
		// its owner logged out and a forced unmount was tried
};


static DiskImages* sDefault = NULL;


// The parts of an image that are compared, all within its size.
struct Samples {
	off_t	offsets[1 + kRandomSamples];
	size_t	lengths[1 + kRandomSamples];
	int		count;
	size_t	total;
};


static void
choose_samples(off_t size, Samples& samples)
{
	samples.count = 0;
	samples.total = 0;
	size_t head = size < (off_t)kHeadSize ? (size_t)size : kHeadSize;
	if (head > 0) {
		samples.offsets[0] = 0;
		samples.lengths[0] = head;
		samples.count = 1;
		samples.total = head;
	}

	off_t blocks = size / kSampleSize;
	if (blocks < 2)
		return;
	int random = open("/dev/urandom", O_RDONLY);
	if (random < 0)
		return;
	for (int i = 0; i < kRandomSamples; i++) {
		uint64 value;
		if (read(random, &value, sizeof(value)) != (ssize_t)sizeof(value))
			break;
		samples.offsets[samples.count] = (off_t)(value % (uint64)blocks)
			* kSampleSize;
		samples.lengths[samples.count] = kSampleSize;
		samples.total += kSampleSize;
		samples.count++;
	}
	close(random);
}


static status_t
read_samples(int fd, const Samples& samples, uint8* buffer)
{
	for (int i = 0; i < samples.count; i++) {
		size_t done = 0;
		while (done < samples.lengths[i]) {
			ssize_t bytes = pread(fd, buffer + done,
				samples.lengths[i] - done, samples.offsets[i] + done);
			if (bytes <= 0)
				return bytes < 0 ? errno : B_IO_ERROR;
			done += bytes;
		}
		buffer += samples.lengths[i];
	}
	return B_OK;
}


/*!	The kernel opens a file to register by its path, after the check that
	the person may read it. Someone who can rename in a folder on that path
	could put another file there in between. So the disk that was
	registered is compared with the image as the person reads it, in a
	process that runs as that person: its file must be the one checked
	before, and both must hold the same bytes at the start and at places
	chosen only now. Then the person sees nothing through the disk that
	they could not read anyway.
*/
static status_t
verify_as_person(const char* path, const struct stat& file,
	const r5_admin_sender& sender, const char* rawPath)
{
	Samples samples;
	choose_samples(file.st_size, samples);
	if (samples.total == 0)
		return B_BAD_DATA;

	uint8* registered = (uint8*)malloc(samples.total);
	uint8* asPerson = (uint8*)malloc(samples.total);
	if (registered == NULL || asPerson == NULL) {
		free(registered);
		free(asPerson);
		return B_NO_MEMORY;
	}

	// Everything the child needs is prepared here: after fork() it only
	// makes system calls.
	gid_t groups[64];
	int groupCount = 0;
	struct passwd pwd;
	struct passwd* result = NULL;
	char buffer[1024];
	if (getpwuid_r(sender.uid, &pwd, buffer, sizeof(buffer), &result) == 0
		&& result != NULL) {
		groupCount = 64;
		if (getgrouplist(pwd.pw_name, sender.gid, groups, &groupCount) < 0)
			groupCount = 0;
	}

	status_t status = B_OK;
	int fds[2];
	if (pipe(fds) != 0)
		status = errno;
	pid_t child = -1;
	if (status == B_OK) {
		child = fork();
		if (child < 0) {
			status = errno;
			close(fds[0]);
			close(fds[1]);
		}
	}
	if (status == B_OK && child == 0) {
		close(fds[0]);
		if (setgroups(groupCount, groups) != 0 || setgid(sender.gid) != 0
			|| setuid(sender.uid) != 0 || getuid() != sender.uid
			|| geteuid() != sender.uid) {
			_exit(2);
		}
		int fd = open(path, O_RDONLY | O_NOFOLLOW);
		struct stat st;
		if (fd < 0 || fstat(fd, &st) != 0 || st.st_dev != file.st_dev
			|| st.st_ino != file.st_ino || st.st_size != file.st_size) {
			_exit(3);
		}
		if (read_samples(fd, samples, asPerson) != B_OK)
			_exit(4);
		size_t written = 0;
		while (written < samples.total) {
			ssize_t bytes = write(fds[1], asPerson + written,
				samples.total - written);
			if (bytes <= 0)
				_exit(5);
			written += bytes;
		}
		_exit(0);
	}

	if (status == B_OK) {
		close(fds[1]);
		size_t got = 0;
		while (got < samples.total) {
			ssize_t bytes = read(fds[0], asPerson + got, samples.total - got);
			if (bytes < 0 && errno == EINTR)
				continue;
			if (bytes <= 0)
				break;
			got += bytes;
		}
		close(fds[0]);
		int childStatus = 0;
		while (waitpid(child, &childStatus, 0) < 0 && errno == EINTR)
			;
		if (!WIFEXITED(childStatus) || WEXITSTATUS(childStatus) != 0
			|| got != samples.total) {
			status = B_PERMISSION_DENIED;
		}
	}

	if (status == B_OK) {
		int raw = open(rawPath, O_RDONLY);
		if (raw < 0)
			status = errno;
		else {
			status = read_samples(raw, samples, registered);
			close(raw);
		}
	}
	if (status == B_OK && memcmp(registered, asPerson, samples.total) != 0)
		status = B_PERMISSION_DENIED;

	free(registered);
	free(asPerson);
	return status;
}


// The ISO 9660 or UDF volume of a registered image.
class ImageVolumeVisitor : public BDiskDeviceVisitor {
public:
	ImageVolumeVisitor()
		:
		fID(-1)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		const char* type = partition->ContentType();
		if (type != NULL && (strcasecmp(type, kPartitionTypeISO9660) == 0
				|| strcasecmp(type, kPartitionTypeUDF) == 0)) {
			fID = partition->ID();
			return true;
		}
		return false;
	}

	partition_id ID() const
	{
		return fID;
	}

private:
	partition_id	fID;
};


class MountedVisitor : public BDiskDeviceVisitor {
public:
	MountedVisitor()
		:
		fMounted(false)
	{
	}

	virtual bool Visit(BDiskDevice* device)
	{
		return Visit(device, 0);
	}

	virtual bool Visit(BPartition* partition, int32 level)
	{
		fMounted = partition->IsMounted();
		return fMounted;
	}

	bool Mounted() const
	{
		return fMounted;
	}

private:
	bool	fMounted;
};


static bool
device_has_mounted_volume(partition_id id)
{
	BDiskDevice device;
	if (BDiskDeviceRoster().GetDeviceWithID(id, &device) != B_OK)
		return false;
	MountedVisitor visitor;
	device.VisitEachDescendant(&visitor);
	return visitor.Mounted();
}


DiskImages::DiskImages()
	:
	fLock("disk images")
{
	sDefault = this;
}


DiskImages::~DiskImages()
{
	if (sDefault == this)
		sDefault = NULL;
}


/*static*/ DiskImages*
DiskImages::Default()
{
	return sDefault;
}


DiskImages::Image*
DiskImages::_FindDevice(partition_id device)
{
	for (int32 i = 0; i < fImages.CountItems(); i++) {
		Image* image = fImages.ItemAt(i);
		if (image->device == device)
			return image;
	}
	return NULL;
}


void
DiskImages::_Forget(Image* image)
{
	delete fImages.RemoveItemAt(fImages.IndexOf(image));
}


bool
DiskImages::IsImageDevice(partition_id device)
{
	if (device < 0)
		return false;
	BAutolock _(fLock);
	return _FindDevice(device) != NULL;
}


void
DiskImages::Unmounted(partition_id device)
{
	BAutolock _(fLock);
	Image* image = _FindDevice(device);
	if (image == NULL || image->mounting)
		return;
	if (device_has_mounted_volume(device))
		return;
	status_t status = BDiskDeviceRoster().UnregisterFileDevice(device);
	syslog(LOG_INFO, "mount_server: disk image %s of uid %d unregistered: %s",
		image->path.String(), (int)image->uid, strerror(status));
	_Forget(image);
}


void
DiskImages::CleanUp()
{
	BAutolock _(fLock);
	for (int32 i = fImages.CountItems() - 1; i >= 0; i--) {
		Image* image = fImages.ItemAt(i);
		if (image->mounting || device_has_mounted_volume(image->device))
			continue;
		BDiskDeviceRoster().UnregisterFileDevice(image->device);
		syslog(LOG_INFO, "mount_server: disk image %s of uid %d was unmounted "
			"elsewhere and is unregistered", image->path.String(),
			(int)image->uid);
		_Forget(image);
	}
}


// Unmounts the volume of an image, with fLock held: its owner has logged
// out, so what is still open in it is closed by force.
status_t
DiskImages::_Unmount(Image* image)
{
	BDiskDevice device;
	status_t status = BDiskDeviceRoster().GetDeviceWithID(image->device,
		&device);
	if (status != B_OK)
		return status;
	ImageVolumeVisitor visitor;
	device.VisitEachDescendant(&visitor);
	BPartition* partition = visitor.ID() >= 0
		? device.FindDescendant(visitor.ID()) : NULL;
	if (partition == NULL || !partition->IsMounted())
		return B_OK;

	BPath mountPoint;
	partition->GetMountPoint(&mountPoint);
	status = partition->Unmount();
	if (status != B_OK && !image->forced) {
		// Only once: this closes the files, but it waits up to 10 seconds
		// when a program that was started from the image still runs. When
		// that has ended an ordinary unmount is enough.
		image->forced = true;
		status = partition->Unmount(B_FORCE_UNMOUNT);
	}
	if (status != B_OK)
		return status;
	// The mount point the kernel made in the root folder, as
	// AutoMounter::_UnmountAndEjectVolume() removes it.
	if (mountPoint.InitCheck() == B_OK
		&& dev_for_path(mountPoint.Path()) == dev_for_path("/")) {
		rmdir(mountPoint.Path());
	}
	return B_OK;
}


bool
DiskImages::KeepSignedIn(const uid_t* signedIn, int32 count)
{
	BAutolock _(fLock);
	bool busy = false;
	for (int32 i = fImages.CountItems() - 1; i >= 0; i--) {
		Image* image = fImages.ItemAt(i);
		// Only people (uid 1000 and up) sign in and out.
		if (image->mounting || image->uid < 1000)
			continue;
		bool present = false;
		for (int32 j = 0; !present && j < count; j++)
			present = signedIn[j] == image->uid;
		if (present) {
			image->forced = false;
			continue;
		}

		const bool first = !image->forced;
		status_t status = _Unmount(image);
		if (status != B_OK) {
			if (status == B_BUSY)
				busy = true;
			if (first) {
				syslog(LOG_WARNING, "mount_server: disk image %s of uid %d, "
					"who logged out, did not unmount: %s",
					image->path.String(), (int)image->uid, strerror(status));
			}
			continue;
		}
		status = BDiskDeviceRoster().UnregisterFileDevice(image->device);
		syslog(LOG_INFO, "mount_server: disk image %s of uid %d, who logged "
			"out, unmounted and unregistered: %s", image->path.String(),
			(int)image->uid, strerror(status));
		_Forget(image);
	}
	return busy;
}


status_t
DiskImages::_Mount(const char* requested, const r5_admin_sender& sender,
	dev_t* _volume)
{
	if (requested == NULL || requested[0] != '/')
		return B_BAD_VALUE;
	char resolved[PATH_MAX];
	if (realpath(requested, resolved) == NULL)
		return errno;

	struct stat file;
	status_t status = check_readable(resolved, sender.uid, sender.gid, file);
	if (status != B_OK) {
		syslog(LOG_NOTICE, "mount_server: no disk image mount of %s for uid "
			"%d: %s", resolved, (int)sender.uid, strerror(status));
		return status;
	}

	CleanUp();

	BDiskDeviceRoster roster;
	fLock.Lock();
	int32 ofThisUser = 0;
	for (int32 i = 0; i < fImages.CountItems(); i++) {
		Image* image = fImages.ItemAt(i);
		bool sameFile = image->fileDevice == file.st_dev
			&& image->fileNode == file.st_ino;
		if (sameFile && (image->mounting || image->uid != sender.uid)) {
			// Being opened right now, or open for someone else.
			fLock.Unlock();
			return B_BUSY;
		}
		if (image->uid != sender.uid)
			continue;
		ofThisUser++;
		if (sameFile) {
			// Open already: the same volume again.
			*_volume = image->volume;
			fLock.Unlock();
			return B_OK;
		}
	}
	if (ofThisUser >= kMaxImagesPerUser) {
		fLock.Unlock();
		return B_BUSY;
	}

	// A file someone registered by hand (diskimage) is not taken over.
	BDiskDevice existing;
	if (roster.GetFileDeviceForPath(resolved, &existing) == B_OK) {
		fLock.Unlock();
		return B_BUSY;
	}

	Image* image = new(std::nothrow) Image;
	if (image == NULL || !fImages.AddItem(image)) {
		delete image;
		fLock.Unlock();
		return B_NO_MEMORY;
	}
	image->device = -1;
	image->volume = -1;
	image->uid = sender.uid;
	image->fileDevice = file.st_dev;
	image->fileNode = file.st_ino;
	image->path = resolved;
	image->mounting = true;
	image->forced = false;
	fLock.Unlock();

	partition_id device = roster.RegisterFileDevice(resolved);
	if (device < 0) {
		status = device;
	} else if (device_has_mounted_volume(device)) {
		// Registered by someone else in the meantime: not ours.
		status = B_BUSY;
		device = -1;
	} else {
		fLock.Lock();
		image->device = device;
		fLock.Unlock();
		status = _MountRegistered(image, resolved, file, sender);
		if (status != B_OK)
			roster.UnregisterFileDevice(device);
	}

	BAutolock _(fLock);
	if (status != B_OK) {
		syslog(LOG_NOTICE, "mount_server: disk image %s of uid %d not "
			"mounted: %s", resolved, (int)sender.uid, strerror(status));
		_Forget(image);
		return status;
	}
	image->mounting = false;
	*_volume = image->volume;
	syslog(LOG_INFO, "mount_server: disk image %s mounted read-only for uid "
		"%d", resolved, (int)sender.uid);
	return B_OK;
}


// Mounts an image registered in _Mount(), without fLock. The slot stays in
// the list and is not touched by anyone else while "mounting".
status_t
DiskImages::_MountRegistered(Image* image, const char* resolved,
	const struct stat& file, const r5_admin_sender& sender)
{
	BDiskDevice device;
	status_t status = BDiskDeviceRoster().GetDeviceWithID(image->device,
		&device);
	if (status != B_OK)
		return status;
	BPath rawPath;
	status = device.GetPath(&rawPath);
	if (status != B_OK)
		return status;

	status = verify_as_person(resolved, file, sender, rawPath.Path());
	if (status != B_OK)
		return status;

	ImageVolumeVisitor visitor;
	device.VisitEachDescendant(&visitor);
	if (visitor.ID() < 0)
		return B_BAD_TYPE;
	BPartition* partition = device.FindDescendant(visitor.ID());
	if (partition == NULL)
		return B_BAD_TYPE;
	if (partition->IsMounted())
		return B_BUSY;

	// iso9660 and UDF take the owner only from a uid 0 caller, as FAT does
	// (fs/r5_fs_owner.h).
	BString parameters;
	parameters.SetToFormat("uid %u gid %u", (unsigned)sender.uid,
		(unsigned)sender.gid);
	dev_t volume = partition->Mount(NULL, B_MOUNT_READ_ONLY,
		parameters.String());
	if (volume < 0)
		return volume;
	image->volume = volume;
	return B_OK;
}


void
DiskImages::HandleRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	status_t status;
	switch (request->what) {
		case kMountDiskImage:
		{
			dev_t volume = -1;
			status = _Mount(request->GetString("path", NULL), sender, &volume);
			if (status == B_OK)
				reply->AddInt32("device", volume);
			break;
		}
		default:
			status = B_BAD_VALUE;
			break;
	}
	reply->AddInt32("error", status);
}
