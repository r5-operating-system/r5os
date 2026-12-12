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
#include <unistd.h>

#include <Directory.h>
#include <Entry.h>
#include <File.h>
#include <Path.h>
#include <Roster.h>

#include <package/CommitTransactionResult.h>
#include <package/InstallationLocationInfo.h>
#include <package/PackageInfo.h>
#include <package/PackageInfoSet.h>

#include <package/ActivationTransaction.h>
#include <package/DaemonClient.h>
#include <RemoveEngine.h>
#include <RosterPrivate.h>
#include <SHA256.h>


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

	for (int32 i = 0; i < list.packages.CountItems(); i++) {
		ChannelPackage* package = list.packages.ItemAt(i);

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
			// Only R5 packages this computer has are updated; the list
			// names every package the build made.
			plan.notInstalled++;
			continue;
		}

		BPath path(kPackagesDirectory, active->FileName());
		uint8 digest[kSHA256Size];
		off_t size;
		if (sha256_file(path.Path(), digest, &size) == B_OK
			&& size == package->size
			&& memcmp(digest, package->sha256, kSHA256Size) == 0) {
			plan.unchanged++;
			continue;
		}

		if (!plan.packages.AddItem(package)
			|| !plan.replaces.Add(active->FileName())) {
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
		if (newFile == installedFile) {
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

		if (!transaction.AddPackageToActivate(newFile)
			|| !transaction.AddPackageToDeactivate(installedFile)) {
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
