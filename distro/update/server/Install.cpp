/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Install.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <new>

#include <DataIO.h>
#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>
#include <Path.h>
#include <Roster.h>
#include <StringList.h>

#include <package/CommitTransactionResult.h>
#include <package/InstallationLocationInfo.h>
#include <package/PackageInfo.h>
#include <package/PackageInfoSet.h>

#include <package/ActivationTransaction.h>
#include <package/DaemonClient.h>
#include <package/PackageSource.h>
#include <RemoveEngine.h>
#include <RosterPrivate.h>
#include <SHA256.h>

#include <R5Admin.h>

#include "PackageRequirements.h"
#include "r5_os_version.h"


using namespace BPackageKit;
using BPackageKit::BPrivate::BActivationTransaction;
using BPackageKit::BPrivate::BDaemonClient;


static const char* const kPackagesDirectory = "/boot/system/packages";
static const char* const kAdministrativeDirectory
	= "/boot/system/packages/administrative";


status_t
sha256_file(const char* path, uint8* digest, off_t* _size)
{
	int fd = open(path, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (fd < 0)
		return errno;

	SHA256 sha;
	sha.Init();
	off_t total = 0;
	uint8 buffer[64 * 1024];
	for (;;) {
		ssize_t bytesRead = read(fd, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			if (errno == EINTR)
				continue;
			status_t error = errno;
			close(fd);
			return error;
		}
		if (bytesRead == 0)
			break;
		sha.Update(buffer, bytesRead);
		total += bytesRead;
	}
	close(fd);

	memcpy(digest, sha.Digest(), kSHA256Size);
	if (_size != NULL)
		*_size = total;
	return B_OK;
}


status_t
active_state_name(BString& name, BString& error)
{
	BDaemonClient client;
	BInstallationLocationInfo info;
	status_t status = client.GetInstallationLocationInfo(
		B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, info);
	if (status != B_OK) {
		error.SetToFormat("package_daemon did not answer: %s",
			strerror(status));
		return status;
	}
	name = info.ActiveStateName();
	return B_OK;
}


static status_t
add_active_packages(const BInstallationLocationInfo& info,
	PackageLinksList& present)
{
	BPackageInfoSet::Iterator it
		= info.LatestActivePackageInfos().GetIterator();
	while (const BPackageInfo* active = it.Next()) {
		PackageLinks* links = new(std::nothrow) PackageLinks;
		if (links == NULL || !present.AddItem(links)) {
			delete links;
			return B_NO_MEMORY;
		}
		status_t status = links->SetTo(*active);
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


static status_t
set_links(const ChannelPackage& package, PackageLinks& links, BString& error)
{
	links.name = package.name;
	status_t status = B_OK;
	for (int32 i = 0; status == B_OK && i < package.provides.CountStrings();
			i++) {
		status = links.AddProvides(package.provides.StringAt(i).String());
	}
	for (int32 i = 0; status == B_OK && i < package.requires_.CountStrings();
			i++) {
		status = links.AddRequires(package.requires_.StringAt(i).String());
	}
	if (status != B_OK) {
		error.SetToFormat("channel.json: what %s provides or requires cannot "
			"be read.", package.name.String());
	}
	return status;
}


status_t
plan_update(const ChannelList& list, UpdatePlan& plan, BString& error)
{
	plan.packages.MakeEmpty();
	plan.replaces.MakeEmpty();
	plan.unchanged = 0;
	plan.notInstalled = 0;
	plan.buildId = list.buildId;

	BDaemonClient client;
	BInstallationLocationInfo info;
	status_t status = client.GetInstallationLocationInfo(
		B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, info);
	if (status != B_OK) {
		error.SetToFormat("package_daemon did not answer: %s",
			strerror(status));
		return status;
	}

	PackageLinksList present(100);
	if ((status = add_active_packages(info, present)) != B_OK)
		return status;

	// One per list entry, in the same order.
	PackageLinksList offered(100);
	BStringList activeFiles;

	for (int32 i = 0; i < list.packages.CountItems(); i++) {
		ChannelPackage* package = list.packages.ItemAt(i);
		PackageLinks* links = new(std::nothrow) PackageLinks;
		if (links == NULL || !offered.AddItem(links)) {
			delete links;
			return B_NO_MEMORY;
		}
		status = set_links(*package, *links, error);
		if (status != B_OK)
			return status;

		const BPackageInfo* active = NULL;
		BPackageInfoSet::Iterator it
			= info.LatestActivePackageInfos().GetIterator();
		while (const BPackageInfo* candidate = it.Next()) {
			if (candidate->Name() == package->name) {
				active = candidate;
				break;
			}
		}
		if (active == NULL || active->FileName().IsEmpty()) {
			// The list names every package the build made. One that an
			// earlier build had too was removed here.
			links->wanted = package->since > R5_OS_BUILD;
			if (!activeFiles.Add(""))
				return B_NO_MEMORY;
			continue;
		}
		if (!activeFiles.Add(active->FileName()))
			return B_NO_MEMORY;

		BPath path(kPackagesDirectory, active->FileName());
		uint8 digest[kSHA256Size];
		off_t size;
		if (sha256_file(path.Path(), digest, &size) == B_OK
			&& size == package->size
			&& memcmp(digest, package->sha256, kSHA256Size) == 0) {
			plan.unchanged++;
			continue;
		}

		links->wanted = true;
	}

	if (list.hasRequirements) {
		BString missing;
		status = want_required_packages(present, offered, missing);
		if (status != B_OK) {
			error.SetToFormat("The update is not complete: %s. Nothing was "
				"installed.", missing.String());
			return status;
		}
	}

	for (int32 i = 0; i < offered.CountItems(); i++) {
		const BString installedFile = activeFiles.StringAt(i);
		if (!offered.ItemAt(i)->wanted) {
			if (installedFile.IsEmpty())
				plan.notInstalled++;
			continue;
		}
		ChannelPackage* package = list.packages.ItemAt(i);
		if (installedFile.IsEmpty()) {
			syslog(LOG_INFO, "update_service: %s comes new with build %s",
				package->name.String(), list.buildId.String());
		}
		if (!plan.packages.AddItem(package)
			|| !plan.replaces.Add(installedFile)) {
			return B_NO_MEMORY;
		}
	}
	return B_OK;
}


static status_t
make_cache_directory()
{
	if (mkdir(UPDATE_CACHE_DIRECTORY, 0700) != 0 && errno != EEXIST)
		return errno;

	struct stat st;
	if (lstat(UPDATE_CACHE_DIRECTORY, &st) != 0)
		return errno;
	if (!S_ISDIR(st.st_mode) || st.st_uid != 0)
		return B_NOT_ALLOWED;
	if ((st.st_mode & 0777) != 0700 && chmod(UPDATE_CACHE_DIRECTORY, 0700) != 0)
		return errno;
	return B_OK;
}


status_t
download_packages(ChannelClient& client, const BString& packagesPath,
	const UpdatePlan& plan, BString& error)
{
	status_t status = make_cache_directory();
	if (status != B_OK) {
		error.SetToFormat("Cannot use %s: %s", UPDATE_CACHE_DIRECTORY,
			strerror(status));
		return status;
	}

	for (int32 i = 0; i < plan.packages.CountItems(); i++) {
		const ChannelPackage* package = plan.packages.ItemAt(i);
		BPath target(UPDATE_CACHE_DIRECTORY, package->file);

		uint8 digest[kSHA256Size];
		off_t size;
		if (sha256_file(target.Path(), digest, &size) == B_OK
			&& size == package->size
			&& memcmp(digest, package->sha256, kSHA256Size) == 0) {
			continue;
		}

		BString partial(target.Path());
		partial << ".part";
		unlink(partial.String());
		BFile file(partial.String(), B_WRITE_ONLY | B_CREATE_FILE
			| B_ERASE_FILE | B_FAIL_IF_EXISTS);
		if ((status = file.InitCheck()) != B_OK) {
			error.SetToFormat("Cannot write %s: %s", partial.String(),
				strerror(status));
			return status;
		}

		BString urlPath("/");
		urlPath << packagesPath << "/" << package->file;
		status = client.Get(urlPath.String(), &file, package->size, error);
		if (status == B_OK)
			status = file.Sync();
		file.Unset();
		if (status == B_OK) {
			status = sha256_file(partial.String(), digest, &size);
			if (status == B_OK && (size != package->size
					|| memcmp(digest, package->sha256, kSHA256Size) != 0)) {
				error.SetToFormat("%s does not match the signed list.",
					package->file.String());
				status = B_BAD_DATA;
			}
		}
		if (status == B_OK && rename(partial.String(), target.Path()) != 0)
			status = errno;
		if (status != B_OK) {
			unlink(partial.String());
			if (error.IsEmpty()) {
				error.SetToFormat("%s: %s", package->file.String(),
					strerror(status));
			}
			return status;
		}
		syslog(LOG_INFO, "update_service: downloaded %s",
			package->file.String());
	}
	return B_OK;
}


status_t
commit_update(const UpdatePlan& plan, BString& oldState, BString& error)
{
	BDaemonClient client;
	BActivationTransaction transaction;
	BDirectory transactionDirectory;
	status_t status = client.CreateTransaction(
		B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, transaction,
		transactionDirectory);
	if (status != B_OK) {
		error.SetToFormat("package_daemon refused a transaction: %s",
			strerror(status));
		return status;
	}

	BPath transactionPath;
	BEntry transactionEntry;
	if ((status = transactionDirectory.GetEntry(&transactionEntry)) != B_OK
		|| (status = transactionEntry.GetPath(&transactionPath)) != B_OK) {
		error = "Cannot find the transaction folder.";
		return status;
	}

	for (int32 i = 0; i < plan.packages.CountItems(); i++) {
		const ChannelPackage* package = plan.packages.ItemAt(i);
		// The new file needs a name of its own: packagefs checks a package
		// to activate against the packages active now, before any is
		// deactivated, and refuses the same name (B_NAME_IN_USE,
		// packagefs Volume::_ChangeActivation()). Every build has the same
		// version, so the list's name is often the installed one; then it
		// becomes "<name>-<build id>.hpkg", which the list check and the
		// next update still read as package <name>.
		const BString installedFile = plan.replaces.StringAt(i);
		BString newFile = package->file;
		if (newFile == installedFile || (installedFile.IsEmpty()
				&& access(BPath(kPackagesDirectory, newFile.String()).Path(),
					F_OK) == 0)) {
			newFile.SetToFormat("%s-%s.hpkg", package->name.String(),
				plan.buildId.String());
		}
		if (newFile == installedFile || plan.buildId.IsEmpty()) {
			error.SetToFormat("%s: no file name of its own",
				package->file.String());
			BRemoveEngine().RemoveEntry(
				BRemoveEngine::Entry(transactionPath.Path()));
			return B_NAME_IN_USE;
		}
		BPath source(UPDATE_CACHE_DIRECTORY, package->file);
		BPath target(transactionPath.Path(), newFile.String());

		// Checked once more right before it is handed over: the cache is
		// root's, but this is the last moment before it becomes the system.
		uint8 digest[kSHA256Size];
		off_t size;
		status = sha256_file(source.Path(), digest, &size);
		if (status == B_OK && (size != package->size
				|| memcmp(digest, package->sha256, kSHA256Size) != 0)) {
			status = B_BAD_DATA;
		}
		if (status == B_OK && rename(source.Path(), target.Path()) != 0)
			status = errno;
		if (status != B_OK) {
			error.SetToFormat("%s: %s", package->file.String(),
				strerror(status));
			BRemoveEngine().RemoveEntry(
				BRemoveEngine::Entry(transactionPath.Path()));
			return status;
		}
		// an update of R5's own; without the mark it is only not known
		BPackageKit::BPrivate::PackageSource::SetToR5(target.Path());

		if (!transaction.AddPackageToActivate(newFile)
			|| (!installedFile.IsEmpty()
				&& !transaction.AddPackageToDeactivate(installedFile))) {
			BRemoveEngine().RemoveEntry(
				BRemoveEngine::Entry(transactionPath.Path()));
			return B_NO_MEMORY;
		}
	}

	BCommitTransactionResult result;
	status = client.CommitTransaction(transaction, result);
	if (status == B_OK && result.Error() != B_TRANSACTION_OK)
		status = B_ERROR;
	if (status != B_OK) {
		error = result.FullErrorMessage();
		if (error.IsEmpty())
			error.SetToFormat("The transaction failed: %s", strerror(status));
		// package_daemon leaves a failed transaction's folder; the files in
		// it are the downloads, which the next check fetches again.
		BRemoveEngine().RemoveEntry(
			BRemoveEngine::Entry(transactionPath.Path()));
		return status;
	}

	oldState = result.OldStateDirectory();

	// package_daemon moved the files out; the empty folder is the client's
	// to remove, as BPackageManager::_CommitPackageChanges() does. It may be
	// gone already (QEMU, 11 Dec 2026: every install said "No such file").
	if (rmdir(transactionPath.Path()) != 0 && errno != ENOENT) {
		syslog(LOG_ERR, "update_service: %s not removed: %s",
			transactionPath.Path(), strerror(errno));
	}
	return B_OK;
}


static int
compare_strings(const void* a, const void* b)
{
	return strcmp(*(const char* const*)a, *(const char* const*)b);
}


status_t
prune_old_states(int32 keep, int32* _removed)
{
	if (_removed != NULL)
		*_removed = 0;

	BDirectory directory(kAdministrativeDirectory);
	status_t status = directory.InitCheck();
	if (status != B_OK)
		return status;

	BStringList states;
	char buffer[sizeof(dirent) + B_FILE_NAME_LENGTH];
	dirent* entry = (dirent*)buffer;
	while (directory.GetNextDirents(entry, sizeof(buffer), 1) == 1) {
		if (strncmp(entry->d_name, "state_", 6) == 0)
			states.Add(entry->d_name);
	}

	int32 count = states.CountStrings();
	if (count <= keep)
		return B_OK;

	// state_<date>_<time>: the names sort by age, oldest first.
	const char** names = (const char**)malloc(count * sizeof(char*));
	if (names == NULL)
		return B_NO_MEMORY;
	for (int32 i = 0; i < count; i++)
		names[i] = states.StringAt(i).String();
	qsort(names, count, sizeof(char*), compare_strings);

	int32 removed = 0;
	for (int32 i = 0; i < count - keep; i++) {
		BPath path(kAdministrativeDirectory, names[i]);
		status = BRemoveEngine().RemoveEntry(BRemoveEngine::Entry(path.Path()));
		if (status != B_OK) {
			syslog(LOG_ERR, "update_service: cannot remove %s: %s",
				path.Path(), strerror(status));
			// Stop at the first one left: removing a newer one would break
			// the one that stays.
			break;
		}
		syslog(LOG_INFO, "update_service: removed %s", names[i]);
		removed++;
	}
	free(names);

	if (_removed != NULL)
		*_removed = removed;
	return status;
}


void
clean_update_cache()
{
	BDirectory directory(UPDATE_CACHE_DIRECTORY);
	if (directory.InitCheck() != B_OK)
		return;
	BEntry entry;
	while (directory.GetNextEntry(&entry) == B_OK)
		entry.Remove();
}


status_t
restart_computer()
{
	BRoster roster;
	BRoster::Private rosterPrivate(roster);
	return rosterPrivate.ShutDown(true, false, false);
}


//	#pragma mark - 13 Dec 2026: the saved list, the history, going back


static const size_t kMaxInstalledListSize = 256 * 1024;


status_t
save_installed_list(const ChannelList& list)
{
	BMessage archive('r5uL');
	archive.AddString("build id", list.buildId);
	archive.AddInt32("build", list.build);
	for (int32 i = 0; i < list.packages.CountItems(); i++) {
		const ChannelPackage* package = list.packages.ItemAt(i);
		archive.AddString("name", package->name);
		archive.AddString("file", package->file);
		archive.AddInt64("size", package->size);
		archive.AddData("sha256", B_RAW_TYPE, package->sha256, kSHA256Size);
	}
	BMallocIO data;
	status_t status = archive.Flatten(&data);
	if (status != B_OK)
		return status;
	return r5_admin_replace_file(INSTALLED_LIST_FILE, data.Buffer(),
		data.BufferLength(), 0600, 0, 0);
}


status_t
load_installed_list(ChannelList& list)
{
	BFile file(INSTALLED_LIST_FILE, B_READ_ONLY);
	if (file.InitCheck() != B_OK)
		return file.InitCheck();
	struct stat st;
	if (file.GetStat(&st) != B_OK || st.st_uid != 0
		|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0
		|| st.st_size > (off_t)kMaxInstalledListSize) {
		return B_NOT_ALLOWED;
	}
	BMessage archive;
	status_t status = archive.Unflatten(&file);
	if (status != B_OK)
		return status;

	list.buildId = archive.GetString("build id", "");
	list.build = archive.GetInt32("build", 0);
	list.packages.MakeEmpty();
	const char* name;
	for (int32 i = 0; archive.FindString("name", i, &name) == B_OK; i++) {
		const void* digest;
		ssize_t digestSize;
		if (archive.FindData("sha256", B_RAW_TYPE, i, &digest, &digestSize)
				!= B_OK || digestSize != (ssize_t)kSHA256Size) {
			return B_BAD_DATA;
		}
		ChannelPackage* package = new(std::nothrow) ChannelPackage;
		if (package == NULL || !list.packages.AddItem(package)) {
			delete package;
			return B_NO_MEMORY;
		}
		package->name = name;
		package->file = archive.GetString("file", i, "");
		package->size = archive.GetInt64("size", i, -1);
		memcpy(package->sha256, digest, kSHA256Size);
	}
	return list.buildId.IsEmpty() ? B_BAD_DATA : B_OK;
}


status_t
active_package_file(const BString& name, BString& file, BString& error)
{
	BDaemonClient client;
	BInstallationLocationInfo info;
	status_t status = client.GetInstallationLocationInfo(
		B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, info);
	if (status != B_OK) {
		error.SetToFormat("package_daemon did not answer: %s",
			strerror(status));
		return status;
	}
	BPackageInfoSet::Iterator it
		= info.LatestActivePackageInfos().GetIterator();
	while (const BPackageInfo* candidate = it.Next()) {
		if (candidate->Name() == name && !candidate->FileName().IsEmpty()) {
			file = candidate->FileName();
			return B_OK;
		}
	}
	return B_ENTRY_NOT_FOUND;
}


/*!	The state folders, oldest first (state_<date>_<time> sorts by age). */
static status_t
list_states(BStringList& states)
{
	DIR* dir = opendir(kAdministrativeDirectory);
	if (dir == NULL)
		return errno;
	while (dirent* entry = readdir(dir)) {
		if (strncmp(entry->d_name, "state_", 6) == 0)
			states.Add(entry->d_name);
	}
	closedir(dir);
	states.Sort();
	return B_OK;
}


/*!	A package's name from its file name, as the update service names its
	files: "<name>.hpkg" or "<name>-....hpkg" (Haiku package names hold no
	"-").
*/
static BString
package_name_of_file(const char* file)
{
	BString name(file);
	if (name.EndsWith(".hpkg"))
		name.Truncate(name.Length() - 5);
	int32 dash = name.FindFirst('-');
	if (dash >= 0)
		name.Truncate(dash);
	return name;
}


status_t
get_history(BMessage& reply, BString& error)
{
	BStringList states;
	status_t status = list_states(states);
	if (status != B_OK && status != ENOENT) {
		error.SetToFormat("Cannot read %s: %s", kAdministrativeDirectory,
			strerror(status));
		return status;
	}

	for (int32 i = states.CountStrings() - 1; i >= 0; i--) {
		BPath path(kAdministrativeDirectory, states.StringAt(i).String());
		struct stat st;
		if (stat(path.Path(), &st) != 0 || !S_ISDIR(st.st_mode))
			continue;

		BStringList names;
		off_t size = 0;
		DIR* dir = opendir(path.Path());
		if (dir != NULL) {
			while (dirent* entry = readdir(dir)) {
				if (!BString(entry->d_name).EndsWith(".hpkg"))
					continue;
				BPath file(path.Path(), entry->d_name);
				struct stat fileStat;
				if (stat(file.Path(), &fileStat) == 0)
					size += fileStat.st_size;
				BString name = package_name_of_file(entry->d_name);
				if (!names.HasString(name))
					names.Add(name);
			}
			closedir(dir);
		}
		names.Sort();

		reply.AddString("state", states.StringAt(i));
		// The folder is made when the change is installed; its name is the
		// time the state before began (CommitTransactionHandler::
		// _CreateOldStateDirectory()).
		reply.AddInt64("time", (int64)st.st_crtim.tv_sec);
		reply.AddString("packages", names.Join(", "));
		reply.AddInt64("size", size);
	}

	BString running;
	if (active_state_name(running, error) == B_OK && !running.IsEmpty())
		reply.AddString("running", running);
	return B_OK;
}


static status_t
copy_package(const char* source, const char* target)
{
	int in = open(source, O_RDONLY | O_NOFOLLOW | O_CLOEXEC);
	if (in < 0)
		return errno;
	int out = open(target, O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0644);
	if (out < 0) {
		status_t status = errno;
		close(in);
		return status;
	}
	status_t status = B_OK;
	uint8 buffer[64 * 1024];
	for (;;) {
		ssize_t bytesRead = read(in, buffer, sizeof(buffer));
		if (bytesRead < 0) {
			if (errno == EINTR)
				continue;
			status = errno;
			break;
		}
		if (bytesRead == 0)
			break;
		ssize_t done = 0;
		while (status == B_OK && done < bytesRead) {
			ssize_t written = write(out, buffer + done, bytesRead - done);
			if (written < 0) {
				if (errno != EINTR)
					status = errno;
				continue;
			}
			done += written;
		}
		if (status != B_OK)
			break;
	}
	if (status == B_OK && fsync(out) != 0)
		status = errno;
	close(in);
	if (close(out) != 0 && status == B_OK)
		status = errno;
	if (status != B_OK)
		unlink(target);
	return status;
}


status_t
commit_go_back(const char* stateName, BString& oldState, int32* _count,
	BString& error)
{
	*_count = 0;
	if (stateName == NULL || strncmp(stateName, "state_", 6) != 0
		|| strchr(stateName, '/') != NULL) {
		error = "Not a package state.";
		return B_BAD_VALUE;
	}

	BStringList states;
	status_t status = list_states(states);
	int32 stateIndex = status == B_OK ? states.IndexOf(stateName) : -1;
	if (stateIndex < 0) {
		error.SetToFormat("There is no state %s.", stateName);
		return B_BAD_VALUE;
	}

	// The packages that were active in that state.
	BPath listPath(kAdministrativeDirectory, stateName);
	listPath.Append("activated-packages");
	BFile listFile(listPath.Path(), B_READ_ONLY);
	off_t listSize = 0;
	if ((status = listFile.InitCheck()) != B_OK
		|| (status = listFile.GetSize(&listSize)) != B_OK
		|| listSize > 1024 * 1024) {
		error.SetToFormat("Cannot read the package list of %s.", stateName);
		return status != B_OK ? status : B_BAD_DATA;
	}
	BString listText;
	char* buffer = listText.LockBuffer(listSize + 1);
	if (buffer == NULL)
		return B_NO_MEMORY;
	ssize_t bytesRead = listFile.ReadAt(0, buffer, listSize);
	listText.UnlockBuffer(bytesRead > 0 ? bytesRead : 0);
	BStringList files;
	listText.Split("\n", true, files);

	BDaemonClient client;
	BInstallationLocationInfo info;
	status = client.GetInstallationLocationInfo(
		B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, info);
	if (status != B_OK) {
		error.SetToFormat("package_daemon did not answer: %s",
			strerror(status));
		return status;
	}

	BActivationTransaction transaction;
	BDirectory transactionDirectory;
	BPath transactionPath;
	PackageLinksList present(100);
	PackageLinksList offered(100);
	BStringList sources;
	BStringList activeFiles;
	if ((status = add_active_packages(info, present)) != B_OK)
		return status;
	time_t now = time(NULL);
	struct tm when;
	localtime_r(&now, &when);
	char stamp[32];
	strftime(stamp, sizeof(stamp), "%Y%m%d%H%M%S", &when);

	for (int32 i = 0; i < files.CountStrings(); i++) {
		const BString& file = files.StringAt(i);
		if (file.FindFirst('/') >= 0)
			continue;
		// A list written before 24 Dec 2026 names every package twice.
		if (files.IndexOf(file) < i)
			continue;

		// The loader finds an old state's package in its own folder, then
		// in the newer ones, then in system/packages.
		BPath source;
		bool found = false;
		for (int32 s = stateIndex; s < states.CountStrings() && !found; s++) {
			source.SetTo(kAdministrativeDirectory,
				states.StringAt(s).String());
			source.Append(file.String());
			found = access(source.Path(), F_OK) == 0;
		}
		if (!found) {
			source.SetTo(kPackagesDirectory, file.String());
			found = access(source.Path(), F_OK) == 0;
		}
		if (!found) {
			error.SetToFormat("%s of %s is missing.", file.String(),
				stateName);
			status = B_ENTRY_NOT_FOUND;
			break;
		}

		BPackageInfo packageInfo;
		if (packageInfo.ReadFromPackageFile(source.Path()) != B_OK)
			continue;
		PackageLinks* links = new(std::nothrow) PackageLinks;
		if (links == NULL || !offered.AddItem(links)) {
			delete links;
			return B_NO_MEMORY;
		}
		if ((status = links->SetTo(packageInfo)) != B_OK)
			return status;

		const BPackageInfo* active = NULL;
		BPackageInfoSet::Iterator it
			= info.LatestActivePackageInfos().GetIterator();
		while (const BPackageInfo* candidate = it.Next()) {
			if (candidate->Name() == packageInfo.Name()) {
				active = candidate;
				break;
			}
		}
		// One that was removed since is put back only when another needs it.
		BString activeFile;
		if (active != NULL)
			activeFile = active->FileName();
		links->wanted = !activeFile.IsEmpty() && activeFile != file;
		if (!sources.Add(source.Path()) || !activeFiles.Add(activeFile))
			return B_NO_MEMORY;
	}
	if (status != B_OK)
		return status;

	// A requirement that cannot be met does not stop it: that state ran.
	BString missing;
	want_required_packages(present, offered, missing);

	for (int32 i = 0; i < offered.CountItems(); i++) {
		if (!offered.ItemAt(i)->wanted)
			continue;
		const BString name = offered.ItemAt(i)->name;
		const BPath source(sources.StringAt(i).String());
		const BString file = source.Leaf();
		const BString activeFile = activeFiles.StringAt(i);

		if (transactionPath.InitCheck() != B_OK) {
			status = client.CreateTransaction(
				B_PACKAGE_INSTALLATION_LOCATION_SYSTEM, transaction,
				transactionDirectory);
			BEntry transactionEntry;
			if (status == B_OK)
				status = transactionDirectory.GetEntry(&transactionEntry);
			if (status == B_OK)
				status = transactionEntry.GetPath(&transactionPath);
			if (status != B_OK) {
				error.SetToFormat("package_daemon refused a transaction: %s",
					strerror(status));
				return status;
			}
		}

		// A copy: the state folders stay as they are. Its own name, never
		// that of an active package (packagefs refuses a name in use).
		BString newFile(file);
		BPath existing(kPackagesDirectory, newFile.String());
		if (access(existing.Path(), F_OK) == 0)
			newFile.SetToFormat("%s-back%s.hpkg", name.String(), stamp);
		BPath target(transactionPath.Path(), newFile.String());
		status = copy_package(source.Path(), target.Path());
		if (status != B_OK) {
			error.SetToFormat("Cannot copy %s: %s", file.String(),
				strerror(status));
			break;
		}
		if (!transaction.AddPackageToActivate(newFile)
			|| (!activeFile.IsEmpty()
				&& !transaction.AddPackageToDeactivate(activeFile))) {
			status = B_NO_MEMORY;
			break;
		}
		(*_count)++;
	}

	if (status != B_OK || *_count == 0) {
		if (transactionPath.InitCheck() == B_OK) {
			BRemoveEngine().RemoveEntry(
				BRemoveEngine::Entry(transactionPath.Path()));
		}
		*_count = 0;
		return status;
	}

	BCommitTransactionResult result;
	status = client.CommitTransaction(transaction, result);
	if (status == B_OK && result.Error() != B_TRANSACTION_OK)
		status = B_ERROR;
	if (status != B_OK) {
		error = result.FullErrorMessage();
		if (error.IsEmpty())
			error.SetToFormat("The transaction failed: %s", strerror(status));
		BRemoveEngine().RemoveEntry(
			BRemoveEngine::Entry(transactionPath.Path()));
		*_count = 0;
		return status;
	}
	oldState = result.OldStateDirectory();
	if (rmdir(transactionPath.Path()) != 0 && errno != ENOENT) {
		syslog(LOG_ERR, "update_service: %s not removed: %s",
			transactionPath.Path(), strerror(errno));
	}
	return B_OK;
}
