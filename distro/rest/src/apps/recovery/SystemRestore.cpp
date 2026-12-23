/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "SystemRestore.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <new>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <Partition.h>
#include <StorageDefs.h>
#include <String.h>
#include <StringList.h>

#include <R5Update.h>

#include "RecoveryVolumes.h"


static const char* const kMountPoint = "/r5-recovery-main";
static const char* const kPackages = "system/packages";
static const char* const kAdministrative = "system/packages/administrative";
static const char* const kActivationFile = "activated-packages";


namespace {


/*!	The R5 volume, read-write for the life of the object, at a folder only
	root can enter (as the update service mounts the recovery partition,
	distro/update/server/Recovery.cpp).
*/
class WritableVolume {
public:
	WritableVolume(partition_id id)
		:
		fID(id),
		fMounted(false)
	{
	}

	~WritableVolume()
	{
		if (!fMounted)
			return;
		sync();
		BDiskDevice device;
		BPartition* partition = NULL;
		status_t status = BDiskDeviceRoster().GetPartitionWithID(fID, &device,
			&partition);
		if (status == B_OK)
			status = partition->Unmount();
		if (status != B_OK) {
			syslog(LOG_ERR, "Recovery: the R5 volume was not unmounted: %s\n",
				strerror(status));
		}
		rmdir(kMountPoint);
	}

	status_t Mount()
	{
		BDiskDeviceRoster roster;
		BDiskDevice device;
		BPartition* partition = NULL;
		status_t status = roster.GetPartitionWithID(fID, &device, &partition);
		if (status == B_OK && partition->IsMounted()) {
			status = partition->Unmount();
			// Unmount() updates the device: its partition objects may be
			// made again.
			if (status == B_OK)
				status = roster.GetPartitionWithID(fID, &device, &partition);
		}
		if (status != B_OK) {
			syslog(LOG_ERR, "Recovery: the R5 volume is in use: %s\n",
				strerror(status));
			return status;
		}

		if (mkdir(kMountPoint, 0700) != 0 && errno != EEXIST)
			return errno;
		struct stat st;
		if (lstat(kMountPoint, &st) != 0 || !S_ISDIR(st.st_mode)
			|| st.st_uid != 0 || (st.st_mode & 0077) != 0) {
			return B_NOT_ALLOWED;
		}
		status = partition->Mount(kMountPoint, 0);
		if (status < B_OK) {
			syslog(LOG_ERR, "Recovery: the R5 volume cannot be mounted "
				"read-write: %s\n", strerror(status));
			rmdir(kMountPoint);
			return status;
		}
		fMounted = true;
		return B_OK;
	}

private:
	partition_id	fID;
	bool			fMounted;
};


bool
is_plain_name(const BString& name)
{
	return !name.IsEmpty() && name != "." && name != ".."
		&& name.FindFirst('/') < 0;
}


/*!	True when \a relative under \a root is a file (or a folder), reached
	without a link: the R5 volume is not trusted (recovery_open()).
*/
bool
is_there(const char* root, const char* relative, bool folder)
{
	struct stat st;
	int fd = recovery_open(root, relative,
		folder ? O_RDONLY | O_DIRECTORY : O_RDONLY, &st);
	if (fd < 0)
		return false;
	close(fd);
	return folder ? S_ISDIR(st.st_mode) : S_ISREG(st.st_mode);
}


/*!	The file names in an "activated-packages" list, opened as \a fd, which is
	closed here. With -1 the error of the open that failed.
*/
status_t
read_package_list(int fd, BStringList& files)
{
	if (fd < 0)
		return errno != 0 ? errno : B_ENTRY_NOT_FOUND;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_size > 1024 * 1024) {
		close(fd);
		return B_BAD_DATA;
	}
	BString text;
	char* buffer = text.LockBuffer(st.st_size + 1);
	if (buffer == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}
	ssize_t bytesRead = read(fd, buffer, st.st_size);
	close(fd);
	text.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);
	if (bytesRead != st.st_size)
		return B_IO_ERROR;
	BStringList lines;
	if (!text.Split("\n", true, lines))
		return B_NO_MEMORY;
	for (int32 i = 0; i < lines.CountStrings(); i++) {
		const BString name(lines.StringAt(i));
		if (!is_plain_name(name))
			return B_BAD_DATA;
		// Lists written before 24 Dec 2026 name every package twice.
		if (!files.HasString(name) && !files.Add(name))
			return B_NO_MEMORY;
	}
	return B_OK;
}


/*!	The state folders, oldest first (state_<date>_<time> sorts by age). */
status_t
read_states(const char* root, BStringList& states)
{
	int fd = recovery_open(root, kAdministrative, O_RDONLY | O_DIRECTORY,
		NULL);
	if (fd < 0)
		return errno != 0 ? errno : B_ENTRY_NOT_FOUND;
	DIR* directory = fdopendir(fd);
	if (directory == NULL) {
		close(fd);
		return B_NO_MEMORY;
	}
	while (struct dirent* entry = readdir(directory)) {
		if (strncmp(entry->d_name, "state_", 6) == 0)
			states.Add(entry->d_name);
	}
	closedir(directory);
	states.Sort();
	return B_OK;
}


/*!	Installs the package files \a paths on the volume at kMountPoint. */
status_t
install_packages(const BStringList& paths, int32& replaced)
{
	// The library opens these by their path. Another volume or a link in
	// that place is refused here; "administrative" may be missing.
	BString list(kAdministrative);
	list << '/' << kActivationFile;
	BString folder(kMountPoint);
	folder << '/' << kAdministrative;
	BString listPath(kMountPoint);
	listPath << '/' << list;
	struct stat st;
	if (!is_there(kMountPoint, kPackages, true)
		|| (lstat(folder.String(), &st) == 0
			&& !is_there(kMountPoint, kAdministrative, true))
		|| (lstat(listPath.String(), &st) == 0
			&& !is_there(kMountPoint, list.String(), false))) {
		syslog(LOG_ERR, "Recovery: the package folders of the R5 volume are "
			"not plain folders\n");
		return B_NOT_ALLOWED;
	}

	int32 count = paths.CountStrings();
	const char** files = new(std::nothrow) const char*[count];
	if (files == NULL)
		return B_NO_MEMORY;
	for (int32 i = 0; i < count; i++)
		files[i] = paths.StringAt(i).String();
	char oldState[B_FILE_NAME_LENGTH];
	status_t status = r5_update_install_offline(kMountPoint, files, count,
		R5_UPDATE_OFFLINE_KEEP_OLD_STATE, oldState, sizeof(oldState),
		&replaced);
	delete[] files;
	if (status != B_OK) {
		syslog(LOG_ERR, "Recovery: no packages were installed: %s\n",
			strerror(status));
		return status;
	}
	syslog(LOG_INFO, "Recovery: %" B_PRId32 " of %" B_PRId32 " packages "
		"replaced, the earlier ones are in \"%s\"\n", replaced, count,
		oldState);
	return B_OK;
}


/*!	After a build that did not start, the loader keeps starting the state
	in the boot counter, whatever the newest packages are
	(docs/BOOT-TRY.md). The newest are the chosen ones now, so the counter
	goes away. There is none on a BIOS start and on most computers.
*/
void
clear_boot_counter()
{
	status_t status = r5_update_confirm_boot_try(true);
	if (status != B_OK) {
		syslog(LOG_INFO, "Recovery: the boot counter was not removed: %s\n",
			strerror(status));
	}
}


}	// namespace


status_t
recovery_roll_back(partition_id partition, const char* state, int32& replaced)
{
	replaced = 0;
	if (state == NULL || strncmp(state, "state_", 6) != 0
		|| !is_plain_name(state)) {
		return B_BAD_VALUE;
	}

	WritableVolume volume(partition);
	status_t status = volume.Mount();
	if (status != B_OK)
		return status;

	BStringList states;
	status = read_states(kMountPoint, states);
	if (status != B_OK)
		return status;
	int32 stateIndex = states.IndexOf(state);
	if (stateIndex < 0)
		return B_ENTRY_NOT_FOUND;
	BString listFile(kAdministrative);
	listFile << '/' << state << '/' << kActivationFile;
	BStringList files;
	status = read_package_list(
		recovery_open(kMountPoint, listFile.String(), O_RDONLY, NULL), files);
	if (status != B_OK) {
		syslog(LOG_ERR, "Recovery: the package list of %s: %s\n", state,
			strerror(status));
		return status;
	}

	// A state folder holds only what the next change replaced: a package is
	// in its own folder, in a newer one, or still in system/packages, where
	// the loader and commit_go_back() of the update service look too.
	BStringList paths;
	for (int32 i = 0; i < files.CountStrings(); i++) {
		BString relative;
		bool found = false;
		for (int32 s = stateIndex; s < states.CountStrings() && !found; s++) {
			relative = kAdministrative;
			relative << '/' << states.StringAt(s) << '/' << files.StringAt(i);
			found = is_there(kMountPoint, relative.String(), false);
		}
		if (!found) {
			relative = kPackages;
			relative << '/' << files.StringAt(i);
			found = is_there(kMountPoint, relative.String(), false);
		}
		if (!found) {
			syslog(LOG_ERR, "Recovery: %s of %s is missing\n",
				files.StringAt(i).String(), state);
			return B_ENTRY_NOT_FOUND;
		}
		BString path(kMountPoint);
		path << '/' << relative;
		if (!paths.Add(path))
			return B_NO_MEMORY;
	}

	status = install_packages(paths, replaced);
	if (status == B_OK)
		clear_boot_counter();
	return status;
}


status_t
recovery_restore(partition_id partition, int32& replaced)
{
	replaced = 0;

	// What recovery runs: its own list, or every package without one, as
	// packagefs reads it.
	BStringList files;
	BString listFile("/boot/");
	listFile << kAdministrative << '/' << kActivationFile;
	status_t status = read_package_list(
		open(listFile.String(), O_RDONLY | O_CLOEXEC), files);
	if (status == B_ENTRY_NOT_FOUND) {
		DIR* directory = opendir("/boot/system/packages");
		if (directory == NULL)
			return errno;
		while (struct dirent* entry = readdir(directory)) {
			BString name(entry->d_name);
			if (name.EndsWith(".hpkg"))
				files.Add(name);
		}
		closedir(directory);
		status = B_OK;
	}
	if (status != B_OK)
		return status;
	if (files.IsEmpty())
		return B_ENTRY_NOT_FOUND;

	BStringList paths;
	for (int32 i = 0; i < files.CountStrings(); i++) {
		BString path("/boot/system/packages/");
		path << files.StringAt(i);
		if (!paths.Add(path))
			return B_NO_MEMORY;
	}

	WritableVolume volume(partition);
	status = volume.Mount();
	if (status == B_OK)
		status = install_packages(paths, replaced);
	if (status == B_OK)
		clear_boot_counter();
	return status;
}
