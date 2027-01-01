/*
 * Copyright 2013-2014, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold <ingo_weinhold@gmx.de>
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */


#include "CommitTransactionHandler.h"

#include <errno.h>
#include <grp.h>
#include <pwd.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <fs_attr.h>
#include <string.h>
#include <limits.h>
#include <vector>
// SPDX-SnippetEnd

#include <File.h>
#include <Path.h>
#include <SymLink.h>

#include <AutoDeleter.h>
#include <CopyEngine.h>
#include <NotOwningEntryRef.h>
#include <package/CommitTransactionResult.h>
#include <package/DaemonDefs.h>
#include <RemoveEngine.h>

#include "Constants.h"
#include "DebugSupport.h"
#include "Exception.h"
#include "PackageFileManager.h"
#include "VolumeState.h"


using namespace BPackageKit::BPrivate;

using BPackageKit::BTransactionIssue;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
extern char** environ;


/*!	Root services audit R6 (9 Dec 2026). Runs argv[0] with its arguments,
	without a shell, so nothing in a name or path is read as a command. The
	program is started directly; a script without a "#!" line or the
	execute bit goes to /bin/sh, as system() did. With \a drop the child
	first becomes \a uid and \a gid with that account's groups, home and
	name, and the program does not start when that fails. Returns the wait
	status, like system(): 127 when the program could not be started, -1
	when no child could be made.

	The account, its groups and the environment are looked up here, before
	fork(): the child of this multithreaded daemon has only the calling
	thread, and a lock another thread held (getpwuid(), malloc()) would
	never be released there. The child only calls setgroups(), setgid(),
	setuid(), chdir(), execve() and _exit().
*/
static int
run_program(const char* const* argv, bool drop, uid_t uid, gid_t gid)
{
	gid_t groups[NGROUPS_MAX + 1];
	int groupCount = NGROUPS_MAX + 1;
	BString home;
	BString homeVariable;
	BString userVariable;
	std::vector<char*> environment;
	if (drop) {
		struct passwd account;
		struct passwd* found = NULL;
		char buffer[2048];
		if (getpwuid_r(uid, &account, buffer, sizeof(buffer), &found) != 0
			|| found == NULL
			|| getgrouplist(account.pw_name, gid, groups, &groupCount) < 0) {
			return 127;
		}
		home = account.pw_dir;
		homeVariable.SetToFormat("HOME=%s", account.pw_dir);
		userVariable.SetToFormat("USER=%s", account.pw_name);
		if (home.IsEmpty() || homeVariable.IsEmpty()
			|| userVariable.IsEmpty()) {
			return 127;
		}
		try {
			for (char** variable = environ;
					variable != NULL && *variable != NULL; variable++) {
				if (strncmp(*variable, "HOME=", 5) != 0
					&& strncmp(*variable, "USER=", 5) != 0) {
					environment.push_back(*variable);
				}
			}
			environment.push_back((char*)homeVariable.String());
			environment.push_back((char*)userVariable.String());
			environment.push_back(NULL);
		} catch (...) {
			return -1;
		}
	}
	char* const* envp = drop ? &environment[0] : environ;
	const char* shell[] = { "/bin/sh", argv[0], NULL };

	pid_t child = fork();
	if (child < 0)
		return -1;

	if (child == 0) {
		if (drop) {
			if (setgroups(groupCount, groups) != 0
				|| setgid(gid) != 0 || setuid(uid) != 0
				|| getuid() != uid || geteuid() != uid
				|| getegid() != gid) {
				_exit(127);
			}
			if (chdir(home.String()) != 0)
				chdir("/");
		}
		execve(argv[0], (char* const*)argv, envp);
		if (errno == ENOEXEC || errno == EACCES)
			execve(shell[0], (char* const*)shell, envp);
		_exit(127);
	}

	int status;
	while (waitpid(child, &status, 0) < 0) {
		if (errno != EINTR)
			return -1;
	}
	return status;
}


//!	The account that owns a home volume's packages directory.
static bool
home_owner(const node_ref& packagesDirectory, uid_t& uid, gid_t& gid)
{
	BDirectory directory;
	struct stat st;
	if (directory.SetTo(&packagesDirectory) != B_OK
		|| directory.GetStat(&st) != B_OK) {
		return false;
	}
	uid = st.st_uid;
	gid = st.st_gid;
	return true;
}


/*!	Root services audit R6, the writable files of a package in a person's
	home (lead's decision, 9 Dec 2026). The package daemon is uid 0 and the
	person can change everything under the home volume, also the extracted
	copy in its administrative folder. So every part of a path is opened
	relative to the folder before it, never through a link; a missing part
	is created there (O_CREAT | O_EXCL | O_NOFOLLOW, mkdirat()) and given to
	\a uid and \a gid. An existing entry is used only when it is what it
	should be and owned by \a uid; an existing file is kept as it is.
*/
static const int kMaxWritableDepth = 32;


static int
open_directory_at(int parent, const char* name)
{
	return openat(parent, name,
		O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
}


//!	A directory the person owns (or created now for \a uid).
static status_t
owned_directory_at(int parent, const char* name, uid_t uid, gid_t gid,
	int& _fd)
{
	bool created = mkdirat(parent, name, 0755) == 0;
	if (!created && errno != EEXIST)
		return errno;
	int fd = open_directory_at(parent, name);
	if (fd < 0)
		return errno == ELOOP ? B_NOT_ALLOWED : errno;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
		close(fd);
		return B_NOT_ALLOWED;
	}
	// Through the open directory, and only one this daemon made (uid 0).
	if (created && st.st_uid == 0) {
		if (fchown(fd, uid, gid) != 0 || fstat(fd, &st) != 0) {
			status_t error = errno;
			close(fd);
			return error;
		}
	}
	if (st.st_uid != uid) {
		close(fd);
		return B_NOT_ALLOWED;
	}
	_fd = fd;
	return B_OK;
}


/*!	Opens the directory \a path below \a base, one part at a time. With
	\a create, missing parts are made for \a uid and every part must be
	owned by \a uid. "." and ".." are refused.
*/
static status_t
open_path_at(int base, const BString& path, bool create, uid_t uid,
	gid_t gid, int& _fd)
{
	int fd = dup(base);
	if (fd < 0)
		return errno;
	int32 start = 0;
	while (start < path.Length()) {
		int32 end = path.FindFirst('/', start);
		if (end < 0)
			end = path.Length();
		BString part(path.String() + start, end - start);
		start = end + 1;
		if (part.IsEmpty())
			continue;
		if (part == "." || part == "..") {
			close(fd);
			return B_NOT_ALLOWED;
		}
		int next;
		status_t error = B_OK;
		if (create)
			error = owned_directory_at(fd, part.String(), uid, gid, next);
		else {
			next = open_directory_at(fd, part.String());
			if (next < 0)
				error = errno == ELOOP ? B_NOT_ALLOWED : errno;
		}
		close(fd);
		if (error != B_OK)
			return error;
		fd = next;
	}
	_fd = fd;
	return B_OK;
}


static status_t
copy_attributes(int source, int target)
{
	DIR* attributes = fs_fopen_attr_dir(source);
	if (attributes == NULL)
		return B_OK;
	status_t error = B_OK;
	while (dirent* entry = fs_read_attr_dir(attributes)) {
		attr_info info;
		if (fs_stat_attr(source, entry->d_name, &info) != 0
			|| info.size < 0 || info.size > 1024 * 1024) {
			continue;
		}
		char* data = (char*)malloc(info.size > 0 ? info.size : 1);
		if (data == NULL) {
			error = B_NO_MEMORY;
			break;
		}
		ssize_t got = fs_read_attr(source, entry->d_name, info.type, 0,
			data, info.size);
		if (got >= 0) {
			fs_write_attr(target, entry->d_name, info.type, 0, data,
				got);
		}
		free(data);
	}
	fs_close_attr_dir(attributes);
	return error;
}


static status_t
copy_file_at(int sourceParent, const char* sourceName, int targetParent,
	const char* targetName, mode_t mode, uid_t uid, gid_t gid)
{
	int target = openat(targetParent, targetName,
		O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, mode & 0777);
	if (target < 0) {
		if (errno != EEXIST)
			return errno;
		// Already there: keep the person's file, if it is one.
		int existing = openat(targetParent, targetName,
			O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		if (existing < 0)
			return B_NOT_ALLOWED;
		struct stat st;
		bool ok = fstat(existing, &st) == 0 && S_ISREG(st.st_mode)
			&& st.st_uid == uid;
		close(existing);
		return ok ? B_OK : B_NOT_ALLOWED;
	}

	status_t error = fchown(target, uid, gid) == 0 ? B_OK : errno;
	int source = -1;
	if (error == B_OK) {
		source = openat(sourceParent, sourceName,
			O_RDONLY | O_NOFOLLOW | O_NONBLOCK | O_CLOEXEC);
		struct stat st;
		if (source < 0)
			error = errno == ELOOP ? B_NOT_ALLOWED : errno;
		else if (fstat(source, &st) != 0 || !S_ISREG(st.st_mode))
			error = B_NOT_ALLOWED;
	}
	char buffer[16 * 1024];
	while (error == B_OK) {
		ssize_t got = read(source, buffer, sizeof(buffer));
		if (got < 0) {
			if (errno == EINTR)
				continue;
			error = errno;
			break;
		}
		if (got == 0)
			break;
		for (ssize_t done = 0; error == B_OK && done < got;) {
			ssize_t written = write(target, buffer + done, got - done);
			if (written < 0 && errno != EINTR)
				error = errno;
			else if (written > 0)
				done += written;
		}
	}
	if (error == B_OK)
		error = copy_attributes(source, target);
	if (source >= 0)
		close(source);
	close(target);
	if (error != B_OK)
		unlinkat(targetParent, targetName, 0);
	return error;
}


static status_t
copy_entry_at(int sourceParent, const char* sourceName, int targetParent,
	const char* targetName, uid_t uid, gid_t gid, int depth)
{
	if (depth > kMaxWritableDepth)
		return B_NOT_ALLOWED;

	struct stat st;
	if (fstatat(sourceParent, sourceName, &st, AT_SYMLINK_NOFOLLOW) != 0)
		return errno;

	if (S_ISREG(st.st_mode)) {
		return copy_file_at(sourceParent, sourceName, targetParent,
			targetName, st.st_mode, uid, gid);
	}

	if (S_ISLNK(st.st_mode)) {
		char link[B_PATH_NAME_LENGTH];
		ssize_t length = readlinkat(sourceParent, sourceName, link,
			sizeof(link) - 1);
		if (length < 0)
			return errno;
		link[length] = '\0';
		if (symlinkat(link, targetParent, targetName) != 0)
			return errno == EEXIST ? B_OK : errno;
		// The owner is set on the link's own node, opened without
		// following it, and only on the link this daemon made (uid 0,
		// one name): the person can swap the name in between, and a
		// chown by name would then hand over whatever is there.
		int node = openat(targetParent, targetName,
			O_RDONLY | O_NOTRAVERSE | O_NONBLOCK | O_CLOEXEC);
		struct stat linkStat;
		status_t error = B_OK;
		if (node < 0)
			error = errno;
		else if (fstat(node, &linkStat) != 0
			|| !S_ISLNK(linkStat.st_mode) || linkStat.st_uid != 0
			|| linkStat.st_nlink != 1) {
			error = B_NOT_ALLOWED;
		} else if (fchown(node, uid, gid) != 0)
			error = errno;
		if (node >= 0)
			close(node);
		return error;
	}

	if (!S_ISDIR(st.st_mode))
		return B_OK;

	int target;
	status_t error = owned_directory_at(targetParent, targetName, uid, gid,
		target);
	if (error != B_OK)
		return error;
	int source = open_directory_at(sourceParent, sourceName);
	if (source < 0) {
		error = errno == ELOOP ? B_NOT_ALLOWED : errno;
		close(target);
		return error;
	}
	DIR* directory = fdopendir(source);
	if (directory == NULL) {
		error = errno;
		close(source);
		close(target);
		return error;
	}
	while (error == B_OK) {
		dirent* entry = readdir(directory);
		if (entry == NULL)
			break;
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}
		error = copy_entry_at(source, entry->d_name, target, entry->d_name,
			uid, gid, depth + 1);
	}
	closedir(directory);
	close(target);
	return error;
}


//!	Copies the writable file \a path from \a extracted into \a root.
static status_t
add_home_writable_file(BDirectory& extracted, BDirectory& root,
	const BString& path, uid_t uid, gid_t gid)
{
	BString parentPath;
	BString leaf(path);
	int32 slash = path.FindLast('/');
	if (slash >= 0) {
		parentPath.SetTo(path.String(), slash);
		leaf.SetTo(path.String() + slash + 1);
	}
	if (leaf.IsEmpty() || leaf == "." || leaf == "..")
		return B_NOT_ALLOWED;

	int extractedFd = extracted.Dup();
	int rootFd = root.Dup();
	int sourceParent = -1;
	int targetParent = -1;
	status_t error = extractedFd >= 0 && rootFd >= 0 ? B_OK : B_NO_INIT;
	if (error == B_OK) {
		error = open_path_at(extractedFd, parentPath, false, uid, gid,
			sourceParent);
	}
	if (error == B_OK) {
		error = open_path_at(rootFd, parentPath, true, uid, gid,
			targetParent);
	}
	if (error == B_OK) {
		error = copy_entry_at(sourceParent, leaf.String(), targetParent,
			leaf.String(), uid, gid, 0);
	}
	if (sourceParent >= 0)
		close(sourceParent);
	if (targetParent >= 0)
		close(targetParent);
	if (extractedFd >= 0)
		close(extractedFd);
	if (rootFd >= 0)
		close(rootFd);
	return error;
}
// SPDX-SnippetEnd


// #pragma mark - TransactionIssueBuilder


struct CommitTransactionHandler::TransactionIssueBuilder {
	TransactionIssueBuilder(BTransactionIssue::BType type,
		Package* package = NULL)
		:
		fType(type),
		fPackageName(package != NULL ? package->FileName() : BString()),
		fPath1(),
		fPath2(),
		fSystemError(B_OK),
		fExitCode(0)
	{
	}

	TransactionIssueBuilder& SetPath1(const BString& path)
	{
		fPath1 = path;
		return *this;
	}

	TransactionIssueBuilder& SetPath1(const FSUtils::Entry& entry)
	{
		return SetPath1(entry.Path());
	}

	TransactionIssueBuilder& SetPath2(const BString& path)
	{
		fPath2 = path;
		return *this;
	}

	TransactionIssueBuilder& SetPath2(const FSUtils::Entry& entry)
	{
		return SetPath2(entry.Path());
	}

	TransactionIssueBuilder& SetSystemError(status_t error)
	{
		fSystemError = error;
		return *this;
	}

	TransactionIssueBuilder& SetExitCode(int exitCode)
	{
		fExitCode = exitCode;
		return *this;
	}

	BTransactionIssue BuildIssue(Package* package) const
	{
		BString packageName(fPackageName);
		if (packageName.IsEmpty() && package != NULL)
			packageName = package->FileName();

		return BTransactionIssue(fType, packageName, fPath1, fPath2,
			fSystemError, fExitCode);
	}

private:
	BTransactionIssue::BType	fType;
	BString						fPackageName;
	BString						fPath1;
	BString						fPath2;
	status_t					fSystemError;
	int							fExitCode;
};


// #pragma mark - CommitTransactionHandler


CommitTransactionHandler::CommitTransactionHandler(Volume* volume,
	PackageFileManager* packageFileManager, BCommitTransactionResult& result)
	:
	fVolume(volume),
	fPackageFileManager(packageFileManager),
	fVolumeState(NULL),
	fVolumeStateIsActive(false),
	fPackagesToActivate(),
	fPackagesToDeactivate(),
	fAddedPackages(),
	fRemovedPackages(),
	fPackagesAlreadyAdded(),
	fPackagesAlreadyRemoved(),
	fOldStateDirectory(),
	fOldStateDirectoryRef(),
	fOldStateDirectoryName(),
	fTransactionDirectoryRef(),
	fFirstBootProcessing(false),
	fWritableFilesDirectory(),
	fAddedGroups(),
	fAddedUsers(),
	fFSTransaction(),
	fResult(result),
	fCurrentPackage(NULL)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
	// SPDX-License-Identifier: MIT
	fOldStateDirectoryOperation = -1;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fFirstBootError = B_TRANSACTION_OK;
	// SPDX-SnippetEnd
}


CommitTransactionHandler::~CommitTransactionHandler()
{
	// Delete Package objects we created in case of error (on success
	// fPackagesToActivate will be empty).
	if (!fFirstBootProcessing) {
		int32 count = fPackagesToActivate.CountItems();
		for (int32 i = 0; i < count; i++) {
			Package* package = fPackagesToActivate.ItemAt(i);
			if (fPackagesAlreadyAdded.find(package)
					== fPackagesAlreadyAdded.end()) {
				delete package;
			}
		}
	}
	delete fVolumeState;
}


void
CommitTransactionHandler::Init(VolumeState* volumeState,
	bool isActiveVolumeState, const PackageSet& packagesAlreadyAdded,
	const PackageSet& packagesAlreadyRemoved)
{
	fVolumeState = volumeState->Clone();
	if (fVolumeState == NULL)
		throw std::bad_alloc();

	fVolumeStateIsActive = isActiveVolumeState;

	for (PackageSet::const_iterator it = packagesAlreadyAdded.begin();
			it != packagesAlreadyAdded.end(); ++it) {
		Package* package = fVolumeState->FindPackage((*it)->FileName());
		fPackagesAlreadyAdded.insert(package);
	}

	for (PackageSet::const_iterator it = packagesAlreadyRemoved.begin();
			it != packagesAlreadyRemoved.end(); ++it) {
		Package* package = fVolumeState->FindPackage((*it)->FileName());
		fPackagesAlreadyRemoved.insert(package);
	}
}


void
CommitTransactionHandler::HandleRequest(BMessage* request)
{
	status_t error;

	BActivationTransaction transaction(request, &error);
	if (error == B_OK)
		error = transaction.InitCheck();
	if (error != B_OK) {
		if (error == B_NO_MEMORY)
			throw Exception(B_TRANSACTION_NO_MEMORY);
		throw Exception(B_TRANSACTION_BAD_REQUEST);
	}

	HandleRequest(transaction);
}


void
CommitTransactionHandler::HandleRequest(
	const BActivationTransaction& transaction)
{
	// check the change count
	if (transaction.ChangeCount() != fVolume->ChangeCount())
		throw Exception(B_TRANSACTION_CHANGE_COUNT_MISMATCH);

	fFirstBootProcessing = transaction.FirstBootProcessing();

	// collect the packages to deactivate
	_GetPackagesToDeactivate(transaction);

	// read the packages to activate
	_ReadPackagesToActivate(transaction);

	// anything to do at all?
	if (fPackagesToActivate.IsEmpty() && fPackagesToDeactivate.empty()) {
		WARN("Bad package activation request: no packages to activate or"
			" deactivate\n");
		throw Exception(B_TRANSACTION_BAD_REQUEST);
	}

	_ApplyChanges();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Always remove the now-empty transaction directory as uid 0 so non-root
	// administrator clients (HaikuDepot, SoftwareUpdater, pkgman) do not fail
	// removing it from 0755 administrative/.
	{
		RelativePath directoryPath(kAdminDirectoryName,
			transaction.TransactionDirectoryName().String());
		BDirectory transactionDir;
		status_t error = _OpenPackagesSubDirectory(directoryPath, false,
			transactionDir);
		if (error == B_OK) {
			BEntry transactionDirEntry;
			error = transactionDir.GetEntry(&transactionDirEntry);
			if (error == B_OK)
				error = transactionDirEntry.Remove();
		}
		// A client that is not uid 0 cannot remove it, and warns when it is
		// still there: say why here.
		if (error != B_OK) {
			ERROR("Failed to remove transaction directory \"%s\": %s\n",
				transaction.TransactionDirectoryName().String(), strerror(error));
		}
	}
	// SPDX-SnippetEnd
}


void
CommitTransactionHandler::HandleRequest()
{
	for (PackageSet::const_iterator it = fPackagesAlreadyAdded.begin();
		it != fPackagesAlreadyAdded.end(); ++it) {
		if (!fPackagesToActivate.AddItem(*it))
			throw std::bad_alloc();
	}

	fPackagesToDeactivate = fPackagesAlreadyRemoved;

	_ApplyChanges();
}


void
CommitTransactionHandler::Revert()
{
	// move packages to activate back to transaction directory
	_RevertAddPackagesToActivate();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
	// SPDX-License-Identifier: MIT
	// revert user and group changes
	_RevertUserGroupChanges();

	// Revert all other FS operations: the writable files changes, moving the
	// packages to deactivate back to the packages directory and the creation
	// of the old state directory. The latter is kept, if a package couldn't
	// be moved back.
	fFSTransaction.RollBack();

	_RevertRemovePackagesToDeactivate();
	// SPDX-SnippetEnd
}


VolumeState*
CommitTransactionHandler::DetachVolumeState()
{
	VolumeState* result = fVolumeState;
	fVolumeState = NULL;
	return result;
}


void
CommitTransactionHandler::_GetPackagesToDeactivate(
	const BActivationTransaction& transaction)
{
	// get the number of packages to deactivate
	const BStringList& packagesToDeactivate
		= transaction.PackagesToDeactivate();
	int32 packagesToDeactivateCount = packagesToDeactivate.CountStrings();
	if (packagesToDeactivateCount == 0)
		return;

	for (int32 i = 0; i < packagesToDeactivateCount; i++) {
		BString packageName = packagesToDeactivate.StringAt(i);
		Package* package = fVolumeState->FindPackage(packageName);
		if (package == NULL) {
			throw Exception(B_TRANSACTION_NO_SUCH_PACKAGE)
				.SetPackageName(packageName);
		}

		fPackagesToDeactivate.insert(package);
	}
}


void
CommitTransactionHandler::_ReadPackagesToActivate(
	const BActivationTransaction& transaction)
{
	// get the number of packages to activate
	const BStringList& packagesToActivate
		= transaction.PackagesToActivate();
	int32 packagesToActivateCount = packagesToActivate.CountStrings();
	if (packagesToActivateCount == 0)
		return;

	// check the transaction directory name -- we only allow a simple
	// subdirectory of the admin directory
	const BString& transactionDirectoryName
		= transaction.TransactionDirectoryName();
	if (transactionDirectoryName.IsEmpty()
		|| transactionDirectoryName.FindFirst('/') >= 0
		|| transactionDirectoryName == "."
		|| transactionDirectoryName == "..") {
		WARN("Bad package activation request: malformed transaction"
			" directory name: \"%s\"\n", transactionDirectoryName.String());
		throw Exception(B_TRANSACTION_BAD_REQUEST);
	}

	// open the directory
	RelativePath directoryPath(kAdminDirectoryName,
		transactionDirectoryName);
	BDirectory directory;
	status_t error = _OpenPackagesSubDirectory(directoryPath, false, directory);
	if (error == B_OK) {
		error = directory.GetNodeRef(&fTransactionDirectoryRef);
		if (error != B_OK) {
			ERROR("Failed to get transaction directory node ref: %s\n",
				strerror(error));
		}
	} else
		ERROR("Failed to open transaction directory: %s\n", strerror(error));

	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(fVolume->PackagesDirectoryRef(),
					directoryPath.ToString()),
				directoryPath.ToString()))
			.SetSystemError(error);
	}

	// read the packages
	for (int32 i = 0; i < packagesToActivateCount; i++) {
		BString packageName = packagesToActivate.StringAt(i);
		// make sure it doesn't clash with an already existing package,
		// except in first boot mode where it should always clash.
		Package* package = fVolumeState->FindPackage(packageName);
		if (fFirstBootProcessing) {
			if (package == NULL) {
				throw Exception(B_TRANSACTION_NO_SUCH_PACKAGE)
					.SetPackageName(packageName);
			}
			if (!fPackagesToActivate.AddItem(package))
				throw Exception(B_TRANSACTION_NO_MEMORY);
			continue;
		} else {
			if (package != NULL) {
				if (fPackagesAlreadyAdded.find(package)
						!= fPackagesAlreadyAdded.end()) {
					if (!fPackagesToActivate.AddItem(package))
						throw Exception(B_TRANSACTION_NO_MEMORY);
					continue;
				}

				if (fPackagesToDeactivate.find(package)
						== fPackagesToDeactivate.end()) {
					throw Exception(B_TRANSACTION_PACKAGE_ALREADY_EXISTS)
						.SetPackageName(packageName);
				}
			}
		}

		// read the package
		error = fPackageFileManager->CreatePackage(
			NotOwningEntryRef(fTransactionDirectoryRef, packageName),
			package);
		if (error != B_OK) {
			if (error == B_NO_MEMORY)
				throw Exception(B_TRANSACTION_NO_MEMORY);
			throw Exception(B_TRANSACTION_FAILED_TO_READ_PACKAGE_FILE)
				.SetPackageName(packageName)
				.SetPath1(_GetPath(
					FSUtils::Entry(
						NotOwningEntryRef(fTransactionDirectoryRef,
							packageName)),
					packageName))
				.SetSystemError(error);
		}

		if (!fPackagesToActivate.AddItem(package)) {
			delete package;
			throw Exception(B_TRANSACTION_NO_MEMORY);
		}
	}
}


void
CommitTransactionHandler::_ApplyChanges()
{
	if (!fFirstBootProcessing)
	{
		// create an old state directory
		_CreateOldStateDirectory();

		// move packages to deactivate to old state directory
		_RemovePackagesToDeactivate();

		// move packages to activate to packages directory
		_AddPackagesToActivate();

		// run pre-uninstall scripts, before their packages vanish.
		_RunPreUninstallScripts();

		// activate/deactivate packages and create users, groups, settings files.
		_ChangePackageActivation(fAddedPackages, fRemovedPackages);
	} else // FirstBootProcessing, skip several steps and just do package setup.
		_PrepareFirstBootPackages();

	// run post-install scripts now that the new packages are visible in the
	// package file system.
	if (fVolumeStateIsActive || fFirstBootProcessing) {
		_RunPostInstallScripts();
	} else {
		// Do post-install scripts later after a reboot, for Haiku OS packages.
		_QueuePostInstallScripts();
	}

	// removed packages have been deleted, new packages shall not be deleted
	fAddedPackages.clear();
	fRemovedPackages.clear();
	fPackagesToActivate.MakeEmpty(false);
	fPackagesToDeactivate.clear();
}


void
CommitTransactionHandler::_CreateOldStateDirectory()
{
	time_t stateTime = 0;
	{
		// use the modification time of the old activations file, if possible
		BFile oldActivationFile;
		BEntry oldActivationEntry;
		if (_OpenPackagesFile(RelativePath(kAdminDirectoryName), kActivationFileName,
				B_READ_ONLY, oldActivationFile, &oldActivationEntry) != B_OK
					|| oldActivationEntry.GetModificationTime(&stateTime) != B_OK) {
			stateTime = time(NULL);
		}
	}

	// construct a nice name from the date and time
	struct tm now;
	BString baseName;
	if (localtime_r(&stateTime, &now) != NULL) {
		baseName.SetToFormat("state_%d-%02d-%02d_%02d:%02d:%02d",
			1900 + now.tm_year, now.tm_mon + 1, now.tm_mday, now.tm_hour,
			now.tm_min, now.tm_sec);
	} else
		baseName = "state";

	if (baseName.IsEmpty())
		throw Exception(B_TRANSACTION_NO_MEMORY);

	// make sure the directory doesn't exist yet
	BDirectory adminDirectory;
	status_t error = _OpenPackagesSubDirectory(
		RelativePath(kAdminDirectoryName), true, adminDirectory);
	if (error != B_OK) {
		ERROR("Failed to open administrative directory: %s\n", strerror(error));
		throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(fVolume->PackagesDirectoryRef(),
					kAdminDirectoryName),
				kAdminDirectoryName))
			.SetSystemError(error);
	}

	int uniqueId = 1;
	BString directoryName = baseName;
	while (BEntry(&adminDirectory, directoryName).Exists()) {
		directoryName.SetToFormat("%s-%d", baseName.String(), uniqueId++);
		if (directoryName.IsEmpty())
			throw Exception(B_TRANSACTION_NO_MEMORY);
	}

	// create the directory
	FSTransaction::CreateOperation createOldStateDirectoryOperation(
		&fFSTransaction, FSUtils::Entry(adminDirectory, directoryName));

	error = adminDirectory.CreateDirectory(directoryName,
		&fOldStateDirectory);
	if (error == B_OK) {
		createOldStateDirectoryOperation.Finished();
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
		// SPDX-License-Identifier: MIT
		fOldStateDirectoryOperation = createOldStateDirectoryOperation.Index();
		// SPDX-SnippetEnd

		fOldStateDirectoryName = directoryName;

		error = fOldStateDirectory.GetNodeRef(&fOldStateDirectoryRef);
		if (error != B_OK)
			ERROR("Failed get old state directory ref: %s\n", strerror(error));
	} else
		ERROR("Failed to create old state directory: %s\n", strerror(error));

	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_CREATE_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(adminDirectory, directoryName),
				directoryName))
			.SetSystemError(error);
	}

	// write the old activation file
	BEntry activationFile;
	_WriteActivationFile(RelativePath(kAdminDirectoryName, directoryName),
		kActivationFileName, PackageSet(), PackageSet(), activationFile);

	fResult.SetOldStateDirectory(fOldStateDirectoryName);
}


void
CommitTransactionHandler::_RemovePackagesToDeactivate()
{
	if (fPackagesToDeactivate.empty())
		return;

	for (PackageSet::const_iterator it = fPackagesToDeactivate.begin();
		it != fPackagesToDeactivate.end(); ++it) {
		Package* package = *it;

		// When deactivating (or updating) a system package, don't do that live.
		if (_IsSystemPackage(package))
			fVolumeStateIsActive = false;

		if (fPackagesAlreadyRemoved.find(package)
				!= fPackagesAlreadyRemoved.end()) {
			fRemovedPackages.insert(package);
			continue;
		}

		// get a BEntry for the package
		NotOwningEntryRef entryRef(package->EntryRef());

		BEntry entry;
		status_t error = entry.SetTo(&entryRef);
		if (error != B_OK) {
			ERROR("Failed to get package entry for %s: %s\n",
				package->FileName().String(), strerror(error));
			throw Exception(B_TRANSACTION_FAILED_TO_GET_ENTRY_PATH)
				.SetPath1(package->FileName())
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
		// SPDX-License-Identifier: MIT
		// move entry; rolling it back undoes the move, and if that fails,
		// keeps the old state directory, which then holds the only copy
		FSTransaction::MoveOperation moveOperation(&fFSTransaction,
			FSUtils::Entry(entryRef),
			FSUtils::Entry(fOldStateDirectory, package->FileName().String()),
			fOldStateDirectoryOperation);

		fRemovedPackages.insert(package);
		// SPDX-SnippetEnd

		error = entry.MoveTo(&fOldStateDirectory);
		if (error != B_OK) {
			fRemovedPackages.erase(package);
			ERROR("Failed to move old package %s from packages directory: %s\n",
				package->FileName().String(), strerror(error));
			throw Exception(B_TRANSACTION_FAILED_TO_MOVE_FILE)
				.SetPath1(
					_GetPath(FSUtils::Entry(entryRef), package->FileName()))
				.SetPath2(_GetPath(
					FSUtils::Entry(fOldStateDirectory),
					fOldStateDirectoryName))
				.SetSystemError(error);
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
		// SPDX-License-Identifier: MIT
		moveOperation.Finished();
		// SPDX-SnippetEnd

		fPackageFileManager->PackageFileMoved(package->File(),
			fOldStateDirectoryRef);
		package->File()->IncrementEntryRemovedIgnoreLevel();
	}
}


void
CommitTransactionHandler::_AddPackagesToActivate()
{
	if (fPackagesToActivate.IsEmpty())
		return;

	// open packages directory
	BDirectory packagesDirectory;
	status_t error
		= packagesDirectory.SetTo(&fVolume->PackagesDirectoryRef());
	if (error != B_OK) {
		ERROR("Failed to open packages directory: %s\n", strerror(error));
		throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
			.SetPath1("<packages>")
			.SetSystemError(error);
	}

	int32 count = fPackagesToActivate.CountItems();
	for (int32 i = 0; i < count; i++) {
		Package* package = fPackagesToActivate.ItemAt(i);
		if (fPackagesAlreadyAdded.find(package)
				!= fPackagesAlreadyAdded.end()) {
			fAddedPackages.insert(package);
			_PreparePackageToActivate(package);
			continue;
		}

		// get a BEntry for the package
		NotOwningEntryRef entryRef(fTransactionDirectoryRef,
			package->FileName());
		BEntry entry;
		error = entry.SetTo(&entryRef);
		if (error != B_OK) {
			ERROR("Failed to get package entry for %s: %s\n",
				package->FileName().String(), strerror(error));
			throw Exception(B_TRANSACTION_FAILED_TO_GET_ENTRY_PATH)
				.SetPath1(package->FileName())
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}

		// move entry
		fAddedPackages.insert(package);

		error = entry.MoveTo(&packagesDirectory);
		if (error == B_FILE_EXISTS) {
			error = _AssertEntriesAreEqual(entry, &packagesDirectory);
			if (error == B_OK) {
				// Packages are identical, no need to move.
				// If the entry is not removed however, it will prevent
				// the transaction directory from being removed later.
				// We ignore failure to Remove() here, though.
				entry.Remove();
			} else if (error != B_FILE_EXISTS) {
				ERROR("Failed to compare new package %s to existing file in "
					"packages directory: %s\n", package->FileName().String(),
					strerror(error));
				// Restore original error to avoid confusion
				error = B_FILE_EXISTS;
			}
		}
		if (error != B_OK) {
			fAddedPackages.erase(package);
			ERROR("Failed to move new package %s to packages directory: %s\n",
				package->FileName().String(), strerror(error));
			throw Exception(B_TRANSACTION_FAILED_TO_MOVE_FILE)
				.SetPath1(
					_GetPath(FSUtils::Entry(entryRef), package->FileName()))
				.SetPath2(_GetPath(
					FSUtils::Entry(packagesDirectory),
					"packages"))
				.SetSystemError(error);
		}

		fPackageFileManager->PackageFileMoved(package->File(),
			fVolume->PackagesDirectoryRef());
		package->File()->IncrementEntryCreatedIgnoreLevel();

		// also add the package to the volume
		fVolumeState->AddPackage(package);

		_PreparePackageToActivate(package);
	}
}


void
CommitTransactionHandler::_PrepareFirstBootPackages()
{
	int32 count = fPackagesToActivate.CountItems();

	BDirectory transactionDir(&fTransactionDirectoryRef);
	BEntry transactionEntry;
	BPath transactionPath;
	if (transactionDir.InitCheck() == B_OK &&
			transactionDir.GetEntry(&transactionEntry) == B_OK &&
			transactionEntry.GetPath(&transactionPath) == B_OK) {
		INFORM("Starting First Boot Processing for %" B_PRId32 " packages in %s.\n",
			count, transactionPath.Path());
	}

	int32 failedCount = 0;
	BTransactionError error = B_TRANSACTION_INTERNAL_ERROR;
	for (int32 i = 0; i < count; i++) {
		Package* package = fPackagesToActivate.ItemAt(i);
		fAddedPackages.insert(package);
		if (package->Info().Groups().IsEmpty() && package->Info().Users().IsEmpty()
			&& package->Info().GlobalWritableFileInfos().IsEmpty()) {
			continue;
		}
		INFORM("Doing first boot processing for package %s.\n", package->FileName().String());
		try {
			_PreparePackageToActivate(package);
		} catch (Exception& exception) {
			failedCount++;
			error = exception.Error();
			exception.SetOnResult(fResult);
			if (fResult.ErrorPackage().IsEmpty()
				&& fCurrentPackage != NULL) {
				fResult.SetErrorPackage(package->FileName());
			}
			ERROR("Failed first boot processing for package %s (%s), skipping.\n",
				package->FileName().String(), fResult.FullErrorMessage().String());
		}
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (failedCount > 0) {
		// Volume::_CommitTransaction() sets this in the result.
		fFirstBootError = error;
		ERROR("Failed to prepare %" B_PRId32 " first boot packages.\n", failedCount);
	}
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// Write administrative/activated-packages on writable volumes so subsequent
	// boots do not fall back to scanning the entire packages directory.
	if (failedCount == 0 && !fAddedPackages.empty()) {
		try {
			BFile existing;
			if (_OpenPackagesFile(RelativePath(kAdminDirectoryName),
					kActivationFileName, B_READ_ONLY, existing) != B_OK) {
				BEntry activationFileEntry;
				_WriteActivationFile(RelativePath(kAdminDirectoryName),
					kTemporaryActivationFileName, fAddedPackages, PackageSet(),
					activationFileEntry);
				status_t renameError = activationFileEntry.Rename(
					kActivationFileName, true);
				if (renameError == B_OK) {
					INFORM("Wrote initial %s for %zu packages.\n",
						kActivationFileName, fAddedPackages.size());
				} else {
					ERROR("Failed to rename initial %s: %s\n",
						kActivationFileName, strerror(renameError));
					activationFileEntry.Remove();
				}
			}
		} catch (Exception& exception) {
			// Non-fatal on read-only media.
			ERROR("Skipping initial %s write: %s\n", kActivationFileName,
				strerror(exception.SystemError()));
		}
	}
	// SPDX-SnippetEnd
}


void
CommitTransactionHandler::_PreparePackageToActivate(Package* package)
{
	fCurrentPackage = package;

	// add groups
	const BStringList& groups = package->Info().Groups();
	int32 count = groups.CountStrings();
	for (int32 i = 0; i < count; i++)
		_AddGroup(package, groups.StringAt(i));

	// add users
	const BObjectList<BUser, true>& users = package->Info().Users();
	for (int32 i = 0; const BUser* user = users.ItemAt(i); i++)
		_AddUser(package, *user);

	// handle global writable files
	_AddGlobalWritableFiles(package);

	fCurrentPackage = NULL;
}


void
CommitTransactionHandler::_AddGroup(Package* package, const BString& groupName)
{
	// Check whether the group already exists.
	char buffer[256];
	struct group groupBuffer;
	struct group* groupFound;
	int error = getgrnam_r(groupName, &groupBuffer, buffer, sizeof(buffer),
		&groupFound);
	if ((error == 0 && groupFound != NULL) || error == ERANGE)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R6, owner's decision (9 Dec 2026): a package in
	// a person's home does not make groups for the whole system.
	if (fVolume->MountType() == PACKAGE_FS_MOUNT_TYPE_HOME) {
		ERROR("Refused group \"%s\" of home package %s.\n",
			groupName.String(), package->FileName().String());
		throw Exception(B_TRANSACTION_FAILED_TO_ADD_GROUP)
			.SetPackageName(package->FileName())
			.SetString1(groupName);
	}

// SPDX-SnippetEnd
	// add it
	fAddedGroups.insert(groupName.String());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const char* groupaddArgs[] = { "/bin/groupadd", groupName.String(),
		NULL };
	if (run_program(groupaddArgs, false, 0, 0) != 0) {
// SPDX-SnippetEnd
		fAddedGroups.erase(groupName.String());
		ERROR("Failed to add group \"%s\".\n", groupName.String());
		throw Exception(B_TRANSACTION_FAILED_TO_ADD_GROUP)
			.SetPackageName(package->FileName())
			.SetString1(groupName);
	}
}


void
CommitTransactionHandler::_AddUser(Package* package, const BUser& user)
{
	// Check whether the user already exists.
	char buffer[256];
	struct passwd passwdBuffer;
	struct passwd* passwdFound;
	int error = getpwnam_r(user.Name(), &passwdBuffer, buffer,
		sizeof(buffer), &passwdFound);
	if ((error == 0 && passwdFound != NULL) || error == ERANGE)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R6, owner's decision: nor accounts.
	if (fVolume->MountType() == PACKAGE_FS_MOUNT_TYPE_HOME) {
		ERROR("Refused user \"%s\" of home package %s.\n",
			user.Name().String(), package->FileName().String());
		throw Exception(B_TRANSACTION_FAILED_TO_ADD_USER)
			.SetPackageName(package->FileName())
			.SetString1(user.Name());
	}

// SPDX-SnippetEnd
	// add it
	fAddedUsers.insert(user.Name().String());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	const char* useraddArgs[12];
	int32 argCount = 0;
	useraddArgs[argCount++] = "/bin/useradd";
	if (!user.RealName().IsEmpty()) {
		useraddArgs[argCount++] = "-n";
		useraddArgs[argCount++] = user.RealName().String();
	}
	if (!user.Home().IsEmpty()) {
		useraddArgs[argCount++] = "-d";
		useraddArgs[argCount++] = user.Home().String();
	}
	if (!user.Shell().IsEmpty()) {
		useraddArgs[argCount++] = "-s";
		useraddArgs[argCount++] = user.Shell().String();
	}
	if (!user.Groups().IsEmpty()) {
		useraddArgs[argCount++] = "-g";
		useraddArgs[argCount++] = user.Groups().First().String();
	}
	useraddArgs[argCount++] = user.Name().String();
	useraddArgs[argCount] = NULL;

	if (run_program(useraddArgs, false, 0, 0) != 0) {
// SPDX-SnippetEnd
		fAddedUsers.erase(user.Name().String());
		ERROR("Failed to add user \"%s\".\n", user.Name().String());
		throw Exception(B_TRANSACTION_FAILED_TO_ADD_USER)
			.SetPackageName(package->FileName())
			.SetString1(user.Name());

	}

	// add the supplementary groups
	int32 groupCount = user.Groups().CountStrings();
	for (int32 i = 1; i < groupCount; i++) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		const char* groupmodArgs[] = { "/bin/groupmod", "-A",
			user.Name().String(), user.Groups().StringAt(i).String(), NULL };
		if (run_program(groupmodArgs, false, 0, 0) != 0) {
// SPDX-SnippetEnd
			fAddedUsers.erase(user.Name().String());
			ERROR("Failed to add user \"%s\" to group \"%s\".\n",
				user.Name().String(), user.Groups().StringAt(i).String());
			throw Exception(B_TRANSACTION_FAILED_TO_ADD_USER_TO_GROUP)
				.SetPackageName(package->FileName())
				.SetString1(user.Name())
				.SetString2(user.Groups().StringAt(i));
		}
	}
}


void
CommitTransactionHandler::_AddGlobalWritableFiles(Package* package)
{
	// get the list of included files
	const BObjectList<BGlobalWritableFileInfo, true>& files
		= package->Info().GlobalWritableFileInfos();
	BStringList contentPaths;
	for (int32 i = 0; const BGlobalWritableFileInfo* file = files.ItemAt(i);
		i++) {
		if (file->IsIncluded() && !contentPaths.Add(file->Path()))
			throw std::bad_alloc();
	}

	if (contentPaths.IsEmpty())
		return;

	// Open the root directory of the installation location where we will
	// extract the files -- that's the volume's root directory.
	BDirectory rootDirectory;
	status_t error = rootDirectory.SetTo(&fVolume->RootDirectoryRef());
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(fVolume->RootDirectoryRef()),
				"<packagefs root>"))
			.SetSystemError(error);
	}

	// Open writable-files directory in the administrative directory.
	if (fWritableFilesDirectory.InitCheck() != B_OK) {
		RelativePath directoryPath(kAdminDirectoryName,
			kWritableFilesDirectoryName);
		error = _OpenPackagesSubDirectory(directoryPath, true,
			fWritableFilesDirectory);

		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(fVolume->PackagesDirectoryRef(),
						directoryPath.ToString()),
					directoryPath.ToString()))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
	}

	// extract files into a subdir of the writable-files directory
	BDirectory extractedFilesDirectory;
	_ExtractPackageContent(package, contentPaths,
		fWritableFilesDirectory, extractedFilesDirectory);

	for (int32 i = 0; const BGlobalWritableFileInfo* file = files.ItemAt(i);
		i++) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// A file that the package names but does not hold is a fault of the
		// package. Only that file is left out: with a failure here the setup of
		// the first start never counts as done, and runs at every start (#4007).
		if (file->IsIncluded()
			&& !BEntry(&extractedFilesDirectory, file->Path()).Exists()) {
			ERROR("Package %s has no \"%s\", which it names as a writable "
				"file.\n", package->FileName().String(),
				file->Path().String());
			continue;
		}
		// SPDX-SnippetEnd
		if (file->IsIncluded()) {
			_AddGlobalWritableFile(package, *file, rootDirectory,
				extractedFilesDirectory);
		}
	}
}


void
CommitTransactionHandler::_AddGlobalWritableFile(Package* package,
	const BGlobalWritableFileInfo& file, const BDirectory& rootDirectory,
	const BDirectory& extractedFilesDirectory)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R6: a home volume is the person's. Copied
	// without following a link, as the person (add_home_writable_file()).
	// An existing file is kept; Haiku's compare and replace below works by
	// path and is not used there.
	if (fVolume->MountType() == PACKAGE_FS_MOUNT_TYPE_HOME) {
		uid_t uid;
		gid_t gid;
		status_t error = home_owner(fVolume->PackagesDirectoryRef(), uid,
			gid) ? B_OK : B_NOT_ALLOWED;
		if (error == B_OK) {
			error = add_home_writable_file(
				const_cast<BDirectory&>(extractedFilesDirectory),
				const_cast<BDirectory&>(rootDirectory), file.Path(), uid,
				gid);
		}
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_COPY_FILE)
				.SetPath1(file.Path())
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
		return;
	}
// SPDX-SnippetEnd

	// open parent directory of the source entry
	const char* lastSlash = strrchr(file.Path(), '/');
	const BDirectory* sourceDirectory;
	BDirectory stackSourceDirectory;
	if (lastSlash != NULL) {
		sourceDirectory = &stackSourceDirectory;
		BString sourceParentPath(file.Path(),
			lastSlash - file.Path().String());
		if (sourceParentPath.Length() == 0)
			throw std::bad_alloc();

		status_t error = stackSourceDirectory.SetTo(
			&extractedFilesDirectory, sourceParentPath);
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(extractedFilesDirectory, sourceParentPath),
					sourceParentPath))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
	} else {
		sourceDirectory = &extractedFilesDirectory;
	}

	// open parent directory of the target entry -- create, if necessary
	BString targetPath(file.Path());
	FSUtils::Path relativeSourcePath(file.Path());
	lastSlash = strrchr(targetPath, '/');
	if (lastSlash != NULL) {
		BString targetParentPath(targetPath,
			lastSlash - targetPath.String());
		if (targetParentPath.Length() == 0)
			throw std::bad_alloc();

		BDirectory targetDirectory;
		status_t error = FSUtils::OpenSubDirectory(rootDirectory,
			RelativePath(targetParentPath), true, targetDirectory);
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(rootDirectory, targetParentPath),
					targetParentPath))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
		_AddGlobalWritableFileRecurse(package, *sourceDirectory,
			relativeSourcePath, targetDirectory, lastSlash + 1,
			file.UpdateType());
	} else {
		_AddGlobalWritableFileRecurse(package, *sourceDirectory,
			relativeSourcePath, rootDirectory, targetPath,
			file.UpdateType());
	}
}


void
CommitTransactionHandler::_AddGlobalWritableFileRecurse(Package* package,
	const BDirectory& sourceDirectory, FSUtils::Path& relativeSourcePath,
	const BDirectory& targetDirectory, const char* targetName,
	BWritableFileUpdateType updateType)
{
	// * If the file doesn't exist, just copy the extracted one.
	// * If the file does exist, compare with the previous original version:
	//   * If unchanged, just overwrite it.
	//   * If changed, leave it to the user for now. When we support merging
	//     first back the file up, then try the merge.

	// Check whether the target location exists and what type the entry at
	// both locations are.
	struct stat targetStat;
	if (targetDirectory.GetStatFor(targetName, &targetStat) != B_OK) {
		// target doesn't exist -- just copy
		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"couldn't get stat for writable file \"%s\", copying...\n",
			targetName);
		FSTransaction::CreateOperation copyOperation(&fFSTransaction,
			FSUtils::Entry(targetDirectory, targetName));
		status_t error = BCopyEngine(BCopyEngine::COPY_RECURSIVELY)
			.CopyEntry(
				FSUtils::Entry(sourceDirectory, relativeSourcePath.Leaf()),
				FSUtils::Entry(targetDirectory, targetName));
		if (error != B_OK) {
			if (targetDirectory.GetStatFor(targetName, &targetStat) == B_OK)
				copyOperation.Finished();

			throw Exception(B_TRANSACTION_FAILED_TO_COPY_FILE)
				.SetPath1(_GetPath(
					FSUtils::Entry(sourceDirectory,
						relativeSourcePath.Leaf()),
					relativeSourcePath))
				.SetPath2(_GetPath(
					FSUtils::Entry(targetDirectory, targetName),
					targetName))
				.SetSystemError(error);
		}
		copyOperation.Finished();
		return;
	}

	struct stat sourceStat;
	status_t error = sourceDirectory.GetStatFor(relativeSourcePath.Leaf(),
		&sourceStat);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_ACCESS_ENTRY)
			.SetPath1(_GetPath(
				FSUtils::Entry(sourceDirectory,
					relativeSourcePath.Leaf()),
				relativeSourcePath))
			.SetSystemError(error);
	}

	if ((sourceStat.st_mode & S_IFMT) != (targetStat.st_mode & S_IFMT)
		|| (!S_ISDIR(sourceStat.st_mode) && !S_ISREG(sourceStat.st_mode)
			&& !S_ISLNK(sourceStat.st_mode))) {
		// Source and target entry types don't match or this is an entry
		// we cannot handle. The user must handle this manually.
		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"writable file \"%s\" exists, but type doesn't match previous "
			"type\n", targetName);
		_AddIssue(TransactionIssueBuilder(
				BTransactionIssue::B_WRITABLE_FILE_TYPE_MISMATCH)
			.SetPath1(FSUtils::Entry(targetDirectory, targetName))
			.SetPath2(FSUtils::Entry(sourceDirectory,
				relativeSourcePath.Leaf())));
		return;
	}

	if (S_ISDIR(sourceStat.st_mode)) {
		// entry is a directory -- recurse
		BDirectory sourceSubDirectory;
		error = sourceSubDirectory.SetTo(&sourceDirectory,
			relativeSourcePath.Leaf());
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(sourceDirectory,
						relativeSourcePath.Leaf()),
					relativeSourcePath))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}

		BDirectory targetSubDirectory;
		error = targetSubDirectory.SetTo(&targetDirectory, targetName);
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(targetDirectory, targetName),
					targetName))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}

		entry_ref entry;
		while (sourceSubDirectory.GetNextRef(&entry) == B_OK) {
			relativeSourcePath.AppendComponent(entry.name);
			_AddGlobalWritableFileRecurse(package, sourceSubDirectory,
				relativeSourcePath, targetSubDirectory, entry.name,
				updateType);
			relativeSourcePath.RemoveLastComponent();
		}

		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"writable directory, recursion done\n");
		return;
	}

	// get the package the target file originated from
	BString originalPackage;
	if (BNode(&targetDirectory, targetName).ReadAttrString(
			kPackageFileAttribute, &originalPackage) != B_OK) {
		// Can't determine the original package. The user must handle this
		// manually.
		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"failed to get SYS:PACKAGE attribute for \"%s\", can't tell if "
			"file needs to be updated\n",
			targetName);
		if (updateType != B_WRITABLE_FILE_UPDATE_TYPE_KEEP_OLD) {
			_AddIssue(TransactionIssueBuilder(
					BTransactionIssue::B_WRITABLE_FILE_NO_PACKAGE_ATTRIBUTE)
				.SetPath1(FSUtils::Entry(targetDirectory, targetName)));
		}
		return;
	}

	// If that's our package, we're happy.
	if (originalPackage == package->RevisionedNameThrows()) {
		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"file \"%s\" tagged with same package version we're activating\n",
			targetName);
		return;
	}

	// Check, whether the writable-files directory for the original package
	// exists.
	BString originalRelativeSourcePath = BString().SetToFormat("%s/%s",
		originalPackage.String(), relativeSourcePath.ToCString());
	if (originalRelativeSourcePath.IsEmpty())
		throw std::bad_alloc();

	struct stat originalPackageStat;
	error = fWritableFilesDirectory.GetStatFor(originalRelativeSourcePath,
		&originalPackageStat);
	if (error != B_OK
		|| (sourceStat.st_mode & S_IFMT)
			!= (originalPackageStat.st_mode & S_IFMT)) {
		// Original entry doesn't exist (either we don't have the data from
		// the original package or the entry really didn't exist) or its
		// type differs from the expected one. The user must handle this
		// manually.
		PRINT("Volume::CommitTransactionHandler::_AddGlobalWritableFile(): "
			"original \"%s\" doesn't exist or has other type\n",
			_GetPath(FSUtils::Entry(fWritableFilesDirectory,
					originalRelativeSourcePath),
				originalRelativeSourcePath).String());
		if (error != B_OK) {
			_AddIssue(TransactionIssueBuilder(
					BTransactionIssue
						::B_WRITABLE_FILE_OLD_ORIGINAL_FILE_MISSING)
				.SetPath1(FSUtils::Entry(targetDirectory, targetName))
				.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
					originalRelativeSourcePath)));
		} else {
			_AddIssue(TransactionIssueBuilder(
					BTransactionIssue
						::B_WRITABLE_FILE_OLD_ORIGINAL_FILE_TYPE_MISMATCH)
				.SetPath1(FSUtils::Entry(targetDirectory, targetName))
				.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
					originalRelativeSourcePath)));
		}
		return;
	}

	if (S_ISREG(sourceStat.st_mode)) {
		// compare file content
		bool equal;
		error = FSUtils::CompareFileContent(
			FSUtils::Entry(fWritableFilesDirectory,
				originalRelativeSourcePath),
			FSUtils::Entry(targetDirectory, targetName),
			equal);
		// TODO: Merge support!
		if (error != B_OK || !equal) {
			// The comparison failed or the files differ. The user must
			// handle this manually.
			PRINT("Volume::CommitTransactionHandler::"
				"_AddGlobalWritableFile(): "
				"file comparison \"%s\" failed (%s) or files aren't equal\n",
				targetName, strerror(error));
			if (updateType != B_WRITABLE_FILE_UPDATE_TYPE_KEEP_OLD) {
				if (error != B_OK) {
					_AddIssue(TransactionIssueBuilder(
							BTransactionIssue
								::B_WRITABLE_FILE_COMPARISON_FAILED)
						.SetPath1(FSUtils::Entry(targetDirectory, targetName))
						.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
							originalRelativeSourcePath))
						.SetSystemError(error));
				} else {
					_AddIssue(TransactionIssueBuilder(
							BTransactionIssue
								::B_WRITABLE_FILE_NOT_EQUAL)
						.SetPath1(FSUtils::Entry(targetDirectory, targetName))
						.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
							originalRelativeSourcePath)));
				}
			}
			return;
		}
	} else {
		// compare symlinks
		bool equal;
		error = FSUtils::CompareSymLinks(
			FSUtils::Entry(fWritableFilesDirectory,
				originalRelativeSourcePath),
			FSUtils::Entry(targetDirectory, targetName),
			equal);
		if (error != B_OK || !equal) {
			// The comparison failed or the symlinks differ. The user must
			// handle this manually.
			PRINT("Volume::CommitTransactionHandler::"
				"_AddGlobalWritableFile(): "
				"symlink comparison \"%s\" failed (%s) or symlinks aren't "
				"equal\n", targetName, strerror(error));
			if (updateType != B_WRITABLE_FILE_UPDATE_TYPE_KEEP_OLD) {
				if (error != B_OK) {
					_AddIssue(TransactionIssueBuilder(
							BTransactionIssue
								::B_WRITABLE_SYMLINK_COMPARISON_FAILED)
						.SetPath1(FSUtils::Entry(targetDirectory, targetName))
						.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
							originalRelativeSourcePath))
						.SetSystemError(error));
				} else {
					_AddIssue(TransactionIssueBuilder(
							BTransactionIssue
								::B_WRITABLE_SYMLINK_NOT_EQUAL)
						.SetPath1(FSUtils::Entry(targetDirectory, targetName))
						.SetPath2(FSUtils::Entry(fWritableFilesDirectory,
							originalRelativeSourcePath)));
				}
			}
			return;
		}
	}

	// Replace the existing file/symlink. We do that in two steps: First
	// copy the new file to a neighoring location, then move-replace the
	// old file.
	BString tempTargetName;
	tempTargetName.SetToFormat("%s.%s", targetName,
		package->RevisionedNameThrows().String());
	if (tempTargetName.IsEmpty())
		throw std::bad_alloc();

	// copy
	FSTransaction::CreateOperation copyOperation(&fFSTransaction,
		FSUtils::Entry(targetDirectory, tempTargetName));

	error = BCopyEngine(BCopyEngine::UNLINK_DESTINATION).CopyEntry(
		FSUtils::Entry(sourceDirectory, relativeSourcePath.Leaf()),
		FSUtils::Entry(targetDirectory, tempTargetName));
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_COPY_FILE)
			.SetPath1(_GetPath(
				FSUtils::Entry(sourceDirectory,
					relativeSourcePath.Leaf()),
				relativeSourcePath))
			.SetPath2(_GetPath(
				FSUtils::Entry(targetDirectory, tempTargetName),
				tempTargetName))
			.SetSystemError(error);
	}

	copyOperation.Finished();

	// rename
	FSTransaction::RemoveOperation renameOperation(&fFSTransaction,
		FSUtils::Entry(targetDirectory, targetName),
		FSUtils::Entry(fWritableFilesDirectory,
			originalRelativeSourcePath));

	BEntry targetEntry;
	error = targetEntry.SetTo(&targetDirectory, tempTargetName);
	if (error == B_OK)
		error = targetEntry.Rename(targetName, true);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_MOVE_FILE)
			.SetPath1(_GetPath(
				FSUtils::Entry(targetDirectory, tempTargetName),
				tempTargetName))
			.SetPath2(targetName)
			.SetSystemError(error);
	}

	renameOperation.Finished();
	copyOperation.Unregister();
}


void
CommitTransactionHandler::_RevertAddPackagesToActivate()
{
	if (fAddedPackages.empty() || fFirstBootProcessing)
		return;

	// open transaction directory
	BDirectory transactionDirectory;
	status_t error = transactionDirectory.SetTo(&fTransactionDirectoryRef);
	if (error != B_OK) {
		ERROR("failed to open transaction directory: %s\n",
			strerror(error));
	}

	for (PackageSet::iterator it = fAddedPackages.begin();
		it != fAddedPackages.end(); ++it) {
		// remove package from the volume
		Package* package = *it;

		if (fPackagesAlreadyAdded.find(package)
				!= fPackagesAlreadyAdded.end()) {
			continue;
		}

		fVolumeState->RemovePackage(package);

		if (transactionDirectory.InitCheck() != B_OK)
			continue;

		// get BEntry for the package
		NotOwningEntryRef entryRef(package->EntryRef());
		BEntry entry;
		error = entry.SetTo(&entryRef);
		if (error != B_OK) {
			ERROR("failed to get entry for package \"%s\": %s\n",
				package->FileName().String(), strerror(error));
			continue;
		}

		// move entry
		error = entry.MoveTo(&transactionDirectory);
		if (error != B_OK) {
			ERROR("failed to move new package \"%s\" back to transaction "
				"directory: %s\n", package->FileName().String(),
				strerror(error));
			continue;
		}

		fPackageFileManager->PackageFileMoved(package->File(),
			fTransactionDirectoryRef);
		package->File()->IncrementEntryRemovedIgnoreLevel();
	}
}


void
CommitTransactionHandler::_RevertRemovePackagesToDeactivate()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
	// SPDX-License-Identifier: MIT
	// The FSTransaction roll back has moved the packages back already.
	if (fRemovedPackages.empty() || fFirstBootProcessing)
		return;
	// SPDX-SnippetEnd

	for (PackageSet::iterator it = fRemovedPackages.begin();
		it != fRemovedPackages.end(); ++it) {
		Package* package = *it;
		if (fPackagesAlreadyRemoved.find(package)
				!= fPackagesAlreadyRemoved.end()) {
			continue;
		}

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 Ian Dumych (RenkuOS)
		// SPDX-License-Identifier: MIT
		if (BEntry(&fOldStateDirectory, package->FileName()).Exists()) {
			ERROR("failed to move old package \"%s\" back to packages "
				"directory, it is left in \"%s\"\n",
				package->FileName().String(), fOldStateDirectoryName.String());
			continue;
		}
		// SPDX-SnippetEnd

		fPackageFileManager->PackageFileMoved(package->File(),
			fVolume->PackagesDirectoryRef());
		package->File()->IncrementEntryCreatedIgnoreLevel();
	}
}


void
CommitTransactionHandler::_RevertUserGroupChanges()
{
	// delete users
	for (StringSet::const_iterator it = fAddedUsers.begin();
		it != fAddedUsers.end(); ++it) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		const char* userdelArgs[] = { "/bin/userdel", it->c_str(), NULL };
		if (run_program(userdelArgs, false, 0, 0) != 0)
// SPDX-SnippetEnd
			ERROR("failed to remove user \"%s\"\n", it->c_str());
	}

	// delete groups
	for (StringSet::const_iterator it = fAddedGroups.begin();
		it != fAddedGroups.end(); ++it) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		const char* groupdelArgs[] = { "/bin/groupdel", it->c_str(), NULL };
		if (run_program(groupdelArgs, false, 0, 0) != 0)
// SPDX-SnippetEnd
			ERROR("failed to remove group \"%s\"\n", it->c_str());
	}
}


void
CommitTransactionHandler::_RunPostInstallScripts()
{
	for (PackageSet::iterator it = fAddedPackages.begin();
		it != fAddedPackages.end(); ++it) {
		Package* package = *it;
		fCurrentPackage = package;
		const BStringList& scripts = package->Info().PostInstallScripts();
		int32 count = scripts.CountStrings();
		for (int32 i = 0; i < count; i++)
			_RunPostOrPreScript(package, scripts.StringAt(i), true);
	}

	fCurrentPackage = NULL;
}


void
CommitTransactionHandler::_RunPreUninstallScripts()
{
	// Note this runs in the correct order, so dependents get uninstalled before
	// the packages they depend on.  No need for a reversed loop.
	for (PackageSet::iterator it = fPackagesToDeactivate.begin();
		it != fPackagesToDeactivate.end(); ++it) {
		Package* package = *it;
		fCurrentPackage = package;
		const BStringList& scripts = package->Info().PreUninstallScripts();
		int32 count = scripts.CountStrings();
		for (int32 i = 0; i < count; i++)
			_RunPostOrPreScript(package, scripts.StringAt(i), false);
	}

	fCurrentPackage = NULL;
}


void
CommitTransactionHandler::_RunPostOrPreScript(Package* package,
	const BString& script, bool postNotPre)
{
	const char *postOrPreInstallWording = postNotPre
		? "post-installation" : "pre-uninstall";
	BDirectory rootDir(&fVolume->RootDirectoryRef());
	BPath scriptPath(&rootDir, script);
	status_t error = scriptPath.InitCheck();
	if (error != B_OK) {
		ERROR("Volume::CommitTransactionHandler::_RunPostOrPreScript(): "
			"failed get path of %s script \"%s\" of package "
			"%s: %s\n",
			postOrPreInstallWording, script.String(),
			package->FileName().String(), strerror(error));
		_AddIssue(TransactionIssueBuilder(postNotPre
				? BTransactionIssue::B_POST_INSTALL_SCRIPT_NOT_FOUND
				: BTransactionIssue::B_PRE_UNINSTALL_SCRIPT_NOT_FOUND)
			.SetPath1(script)
			.SetSystemError(error));
		return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	INFORM("%s script starting: %s, package %s\n",
		postOrPreInstallWording, script.String(),
		package->FileName().String());
// SPDX-SnippetEnd
	errno = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R6, owner's decision (9 Dec 2026): the script of
	// a package in a person's home runs as the owner of that home's
	// packages directory, not as root. No shell reads the path.
	bool drop = false;
	uid_t ownerUid = 0;
	gid_t ownerGid = 0;
	if (fVolume->MountType() == PACKAGE_FS_MOUNT_TYPE_HOME) {
		if (!home_owner(fVolume->PackagesDirectoryRef(), ownerUid,
				ownerGid)) {
			ERROR("No owner for the home packages; %s script \"%s\" not "
				"run.\n", postOrPreInstallWording, script.String());
			_AddIssue(TransactionIssueBuilder(postNotPre
					? BTransactionIssue::B_STARTING_POST_INSTALL_SCRIPT_FAILED
					: BTransactionIssue::B_STARTING_PRE_UNINSTALL_SCRIPT_FAILED)
				.SetPath1(BString(scriptPath.Path()))
				.SetSystemError(B_NOT_ALLOWED));
			return;
		}
		drop = ownerUid != 0;
	}
	const char* scriptArgs[] = { scriptPath.Path(), NULL };
	int result = run_program(scriptArgs, drop, ownerUid, ownerGid);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	INFORM("%s script finished: %s, package %s, result %d\n",
		postOrPreInstallWording, script.String(),
		package->FileName().String(), result);
// SPDX-SnippetEnd
	if (result != 0) {
		ERROR("Volume::CommitTransactionHandler::_RunPostOrPreScript(): "
			"running %s script \"%s\" of package %s "
			"failed: %d (errno: %s)\n",
			postOrPreInstallWording, script.String(),
			package->FileName().String(), result, strerror(errno));
		if (result < 0 || result == 127) { // bash shell returns 127 on failure.
			_AddIssue(TransactionIssueBuilder(postNotPre
					? BTransactionIssue::B_STARTING_POST_INSTALL_SCRIPT_FAILED
					: BTransactionIssue::B_STARTING_PRE_UNINSTALL_SCRIPT_FAILED)
				.SetPath1(BString(scriptPath.Path()))
				.SetSystemError(errno));
		} else { // positive is an exit code from the script itself.
			_AddIssue(TransactionIssueBuilder(postNotPre
					? BTransactionIssue::B_POST_INSTALL_SCRIPT_FAILED
					: BTransactionIssue::B_PRE_UNINSTALL_SCRIPT_FAILED)
				.SetPath1(BString(scriptPath.Path()))
				.SetExitCode(result));
		}
	}
}


void
CommitTransactionHandler::_QueuePostInstallScripts()
{
	BDirectory adminDirectory;
	status_t error = _OpenPackagesSubDirectory(
		RelativePath(kAdminDirectoryName), true, adminDirectory);
	if (error != B_OK) {
		ERROR("Failed to open administrative directory: %s\n", strerror(error));
		return;
	}

	BDirectory scriptsDirectory;
	error = scriptsDirectory.SetTo(&adminDirectory, kQueuedScriptsDirectoryName);
	if (error == B_ENTRY_NOT_FOUND)
		error = adminDirectory.CreateDirectory(kQueuedScriptsDirectoryName, &scriptsDirectory);
	if (error != B_OK) {
		ERROR("Failed to open queued scripts directory: %s\n", strerror(error));
		return;
	}

	BDirectory rootDir(&fVolume->RootDirectoryRef());
	for (PackageSet::iterator it = fAddedPackages.begin();
		it != fAddedPackages.end(); ++it) {
		Package* package = *it;
		const BStringList& scripts = package->Info().PostInstallScripts();
		for (int32 i = 0; i < scripts.CountStrings(); ++i) {
			BPath scriptPath(&rootDir, scripts.StringAt(i));
			status_t error = scriptPath.InitCheck();
			if (error != B_OK) {
				ERROR("Can't find script: %s\n", scripts.StringAt(i).String());
				continue;
			}

			// symlink to the script
			BSymLink scriptLink;
			scriptsDirectory.CreateSymLink(scriptPath.Leaf(),
				scriptPath.Path(), &scriptLink);
			if (scriptLink.InitCheck() != B_OK) {
				ERROR("Creating symlink failed: %s\n", strerror(scriptLink.InitCheck()));
				continue;
			}
		}
	}
}


void
CommitTransactionHandler::_ExtractPackageContent(Package* package,
	const BStringList& contentPaths, BDirectory& targetDirectory,
	BDirectory& _extractedFilesDirectory)
{
	// check whether the subdirectory already exists
	BString targetName(package->RevisionedNameThrows());

	BEntry targetEntry;
	status_t error = targetEntry.SetTo(&targetDirectory, targetName);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_ACCESS_ENTRY)
			.SetPath1(_GetPath(
				FSUtils::Entry(targetDirectory, targetName),
				targetName))
			.SetPackageName(package->FileName())
			.SetSystemError(error);
	}
	if (targetEntry.Exists()) {
		// nothing to do -- the very same version of the package has already
		// been extracted
		error = _extractedFilesDirectory.SetTo(&targetDirectory,
			targetName);
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(targetDirectory, targetName),
					targetName))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
		return;
	}

	// create the subdirectory with a temporary name (remove, if it already
	// exists)
	BString temporaryTargetName = BString().SetToFormat("%s.tmp",
		targetName.String());
	if (temporaryTargetName.IsEmpty())
		throw std::bad_alloc();

	error = targetEntry.SetTo(&targetDirectory, temporaryTargetName);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_ACCESS_ENTRY)
			.SetPath1(_GetPath(
				FSUtils::Entry(targetDirectory, temporaryTargetName),
				temporaryTargetName))
			.SetPackageName(package->FileName())
			.SetSystemError(error);
	}

	if (targetEntry.Exists()) {
		// remove pre-existing
		error = BRemoveEngine().RemoveEntry(FSUtils::Entry(targetEntry));
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_REMOVE_DIRECTORY)
				.SetPath1(_GetPath(
					FSUtils::Entry(targetDirectory, temporaryTargetName),
					temporaryTargetName))
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
	}

	BDirectory& subDirectory = _extractedFilesDirectory;
	FSTransaction::CreateOperation createSubDirectoryOperation(
		&fFSTransaction,
		FSUtils::Entry(targetDirectory, temporaryTargetName));
	error = targetDirectory.CreateDirectory(temporaryTargetName,
		&subDirectory);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_CREATE_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(targetDirectory, temporaryTargetName),
				temporaryTargetName))
			.SetPackageName(package->FileName())
			.SetSystemError(error);
	}

	createSubDirectoryOperation.Finished();

	// extract
	NotOwningEntryRef packageRef(package->EntryRef());

	int32 contentPathCount = contentPaths.CountStrings();
	for (int32 i = 0; i < contentPathCount; i++) {
		const char* contentPath = contentPaths.StringAt(i);

		error = FSUtils::ExtractPackageContent(FSUtils::Entry(packageRef),
			contentPath, FSUtils::Entry(subDirectory));
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_EXTRACT_PACKAGE_FILE)
				.SetPath1(contentPath)
				.SetPackageName(package->FileName())
				.SetSystemError(error);
		}
	}

	// tag all entries with the package attribute
	_TagPackageEntriesRecursively(subDirectory, targetName, true);

	// rename the subdirectory
	error = targetEntry.Rename(targetName);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_MOVE_FILE)
			.SetPath1(_GetPath(
				FSUtils::Entry(targetDirectory, temporaryTargetName),
				temporaryTargetName))
			.SetPath2(targetName)
			.SetPackageName(package->FileName())
			.SetSystemError(error);
	}

	// keep the directory, regardless of whether the transaction is rolled
	// back
	createSubDirectoryOperation.Unregister();
}


status_t
CommitTransactionHandler::_OpenPackagesSubDirectory(const RelativePath& path,
	bool create, BDirectory& _directory)
{
	// open the packages directory
	BDirectory directory;
	status_t error = directory.SetTo(&fVolume->PackagesDirectoryRef());
	if (error != B_OK) {
		ERROR("CommitTransactionHandler::_OpenPackagesSubDirectory(): failed "
			"to open packages directory: %s\n", strerror(error));
		RETURN_ERROR(error);
	}

	return FSUtils::OpenSubDirectory(directory, path, create, _directory);
}


status_t
CommitTransactionHandler::_OpenPackagesFile(
	const RelativePath& subDirectoryPath, const char* fileName, uint32 openMode,
	BFile& _file, BEntry* _entry)
{
	BDirectory directory;
	if (!subDirectoryPath.IsEmpty()) {
		status_t error = _OpenPackagesSubDirectory(subDirectoryPath,
			(openMode & B_CREATE_FILE) != 0, directory);
		if (error != B_OK) {
			ERROR("CommitTransactionHandler::_OpenPackagesFile(): failed to "
				"open packages subdirectory \"%s\": %s\n",
				subDirectoryPath.ToString().String(), strerror(error));
			RETURN_ERROR(error);
		}
	} else {
		status_t error = directory.SetTo(&fVolume->PackagesDirectoryRef());
		if (error != B_OK) {
			ERROR("CommitTransactionHandler::_OpenPackagesFile(): failed to "
				"open packages directory: %s\n", strerror(error));
			RETURN_ERROR(error);
		}
	}

	BEntry stackEntry;
	BEntry& entry = _entry != NULL ? *_entry : stackEntry;
	status_t error = entry.SetTo(&directory, fileName);
	if (error != B_OK) {
		ERROR("CommitTransactionHandler::_OpenPackagesFile(): failed to get "
			"entry for file: %s", strerror(error));
		RETURN_ERROR(error);
	}

	return _file.SetTo(&entry, openMode);
}


void
CommitTransactionHandler::_WriteActivationFile(
	const RelativePath& directoryPath, const char* fileName,
	const PackageSet& toActivate, const PackageSet& toDeactivate,
	BEntry& _entry)
{
	// create the content
	BString activationFileContent;
	_CreateActivationFileContent(toActivate, toDeactivate,
		activationFileContent);

	// write the file
	status_t error = _WriteTextFile(directoryPath, fileName,
		activationFileContent, _entry);
	if (error != B_OK) {
		BString filePath = directoryPath.ToString() << '/' << fileName;
		throw Exception(B_TRANSACTION_FAILED_TO_WRITE_ACTIVATION_FILE)
			.SetPath1(_GetPath(
				FSUtils::Entry(fVolume->PackagesDirectoryRef(), filePath),
				filePath))
			.SetSystemError(error);
	}
}


void
CommitTransactionHandler::_CreateActivationFileContent(
	const PackageSet& toActivate, const PackageSet& toDeactivate,
	BString& _content)
{
	BString activationFileContent;
	for (PackageFileNameHashTable::Iterator it
			= fVolumeState->ByFileNameIterator();
		Package* package = it.Next();) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// At the first boot packagefs has activated every package already,
		// and toActivate holds them all: each was written twice.
		if (toActivate.find(package) != toActivate.end())
			continue;
		// SPDX-SnippetEnd
		if (package->IsActive()
			&& toDeactivate.find(package) == toDeactivate.end()) {
			int32 length = activationFileContent.Length();
			activationFileContent << package->FileName() << '\n';
			if (activationFileContent.Length()
					< length + package->FileName().Length() + 1) {
				throw Exception(B_TRANSACTION_NO_MEMORY);
			}
		}
	}

	for (PackageSet::const_iterator it = toActivate.begin();
		it != toActivate.end(); ++it) {
		Package* package = *it;
		int32 length = activationFileContent.Length();
		activationFileContent << package->FileName() << '\n';
		if (activationFileContent.Length()
				< length + package->FileName().Length() + 1) {
			throw Exception(B_TRANSACTION_NO_MEMORY);
		}
	}

	_content = activationFileContent;
}


status_t
CommitTransactionHandler::_WriteTextFile(const RelativePath& directoryPath,
	const char* fileName, const BString& content, BEntry& _entry)
{
	BFile file;
	status_t error = _OpenPackagesFile(directoryPath,
		fileName, B_READ_WRITE | B_CREATE_FILE | B_ERASE_FILE, file, &_entry);
	if (error != B_OK) {
		ERROR("CommitTransactionHandler::_WriteTextFile(): failed to create "
			"file \"%s/%s\": %s\n", directoryPath.ToString().String(), fileName,
			strerror(error));
		return error;
	}

	ssize_t bytesWritten = file.Write(content.String(),
		content.Length());
	if (bytesWritten < 0) {
		ERROR("CommitTransactionHandler::_WriteTextFile(): failed to write "
			"file \"%s/%s\": %s\n", directoryPath.ToString().String(), fileName,
			strerror(bytesWritten));
		return bytesWritten;
	}

	return B_OK;
}


void
CommitTransactionHandler::_ChangePackageActivation(
	const PackageSet& packagesToActivate,
	const PackageSet& packagesToDeactivate)
{
	INFORM("CommitTransactionHandler::_ChangePackageActivation(): activating "
		"%zu, deactivating %zu packages\n", packagesToActivate.size(),
		packagesToDeactivate.size());

	// write the temporary package activation file
	BEntry activationFileEntry;
	_WriteActivationFile(RelativePath(kAdminDirectoryName),
		kTemporaryActivationFileName, packagesToActivate, packagesToDeactivate,
		activationFileEntry);

	// notify packagefs
	if (fVolumeStateIsActive) {
		_ChangePackageActivationIOCtl(packagesToActivate, packagesToDeactivate);
	} else {
		// TODO: Notify packagefs that active packages have been moved or do
		// node monitoring in packagefs!
	}

	// rename the temporary activation file to the final file
	status_t error = activationFileEntry.Rename(kActivationFileName, true);
	if (error != B_OK) {
		throw Exception(B_TRANSACTION_FAILED_TO_MOVE_FILE)
			.SetPath1(_GetPath(
				FSUtils::Entry(activationFileEntry),
				activationFileEntry.Name()))
			.SetPath2(kActivationFileName)
			.SetSystemError(error);

// TODO: We should probably try to revert the activation changes, though that
// will fail, if this method has been called in response to node monitoring
// events. Alternatively moving the package activation file could be made part
// of the ioctl(), since packagefs should be able to undo package changes until
// the very end, unless running out of memory. In the end the situation would be
// bad anyway, though, since the activation file may refer to removed packages
// and things would be in an inconsistent state after rebooting.
	}

	// Update our state, i.e. remove deactivated packages and mark activated
	// packages accordingly.
	fVolumeState->ActivationChanged(packagesToActivate, packagesToDeactivate);
}


void
CommitTransactionHandler::_ChangePackageActivationIOCtl(
	const PackageSet& packagesToActivate,
	const PackageSet& packagesToDeactivate)
{
	// compute the size of the allocation we need for the activation change
	// request
	int32 itemCount = packagesToActivate.size() + packagesToDeactivate.size();
	size_t requestSize = sizeof(PackageFSActivationChangeRequest)
		+ itemCount * sizeof(PackageFSActivationChangeItem);

	for (PackageSet::iterator it = packagesToActivate.begin();
		 it != packagesToActivate.end(); ++it) {
		requestSize += (*it)->FileName().Length() + 1;
	}

	for (PackageSet::iterator it = packagesToDeactivate.begin();
		 it != packagesToDeactivate.end(); ++it) {
		requestSize += (*it)->FileName().Length() + 1;
	}

	// allocate and prepare the request
	PackageFSActivationChangeRequest* request
		= (PackageFSActivationChangeRequest*)malloc(requestSize);
	if (request == NULL)
		throw Exception(B_TRANSACTION_NO_MEMORY);
	MemoryDeleter requestDeleter(request);

	request->itemCount = itemCount;

	PackageFSActivationChangeItem* item = &request->items[0];
	char* nameBuffer = (char*)(item + itemCount);

	for (PackageSet::iterator it = packagesToActivate.begin();
		it != packagesToActivate.end(); ++it, item++) {
		_FillInActivationChangeItem(item, PACKAGE_FS_ACTIVATE_PACKAGE, *it,
			nameBuffer);
	}

	for (PackageSet::iterator it = packagesToDeactivate.begin();
		it != packagesToDeactivate.end(); ++it, item++) {
		_FillInActivationChangeItem(item, PACKAGE_FS_DEACTIVATE_PACKAGE, *it,
			nameBuffer);
	}

	// issue the request
	FileDescriptorCloser fd(fVolume->OpenRootDirectory());
	if (!fd.IsSet()) {
		throw Exception(B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY)
			.SetPath1(_GetPath(
				FSUtils::Entry(fVolume->RootDirectoryRef()),
				"<packagefs root>"))
			.SetSystemError(fd.Get());
	}

	if (ioctl(fd.Get(), PACKAGE_FS_OPERATION_CHANGE_ACTIVATION, request,
		requestSize) != 0) {
// TODO: We need more error information and error handling!
		throw Exception(B_TRANSACTION_FAILED_TO_CHANGE_PACKAGE_ACTIVATION)
			.SetSystemError(errno);
	}
}


void
CommitTransactionHandler::_FillInActivationChangeItem(
	PackageFSActivationChangeItem* item, PackageFSActivationChangeType type,
	Package* package, char*& nameBuffer)
{
	item->type = type;
	item->packageDeviceID = package->NodeRef().device;
	item->packageNodeID = package->NodeRef().node;
	item->nameLength = package->FileName().Length();
	item->parentDeviceID = fVolume->PackagesDeviceID();
	item->parentDirectoryID = fVolume->PackagesDirectoryID();
	item->name = nameBuffer;
	strcpy(nameBuffer, package->FileName());
	nameBuffer += package->FileName().Length() + 1;
}


bool
CommitTransactionHandler::_IsSystemPackage(Package* package)
{
	// package name should be "haiku[_<arch>]"
	const BString& name = package->Info().Name();
	if (!name.StartsWith("haiku"))
		return false;
	if (name.Length() == 5)
		return true;
	if (name[5] != '_')
		return false;

	BPackageArchitecture architecture;
	return BPackageInfo::GetArchitectureByName(name.String() + 6, architecture)
		== B_OK;
}


void
CommitTransactionHandler::_AddIssue(const TransactionIssueBuilder& builder)
{
	fResult.AddIssue(builder.BuildIssue(fCurrentPackage));
}


/*static*/ BString
CommitTransactionHandler::_GetPath(const FSUtils::Entry& entry,
	const BString& fallback)
{
	BString path = entry.Path();
	return path.IsEmpty() ? fallback : path;
}


/*static*/ void
CommitTransactionHandler::_TagPackageEntriesRecursively(BDirectory& directory,
	const BString& value, bool nonDirectoriesOnly)
{
	char buffer[offsetof(struct dirent, d_name) + B_FILE_NAME_LENGTH];
	dirent *entry = (dirent*)buffer;
	while (directory.GetNextDirents(entry, sizeof(buffer), 1) == 1) {
		if (strcmp(entry->d_name, ".") == 0
			|| strcmp(entry->d_name, "..") == 0) {
			continue;
		}

		// determine type
		struct stat st;
		status_t error = directory.GetStatFor(entry->d_name, &st);
		if (error != B_OK) {
			throw Exception(B_TRANSACTION_FAILED_TO_ACCESS_ENTRY)
				.SetPath1(_GetPath(
					FSUtils::Entry(directory, entry->d_name),
					entry->d_name))
				.SetSystemError(error);
		}
		bool isDirectory = S_ISDIR(st.st_mode);

		// open the node and set the attribute
		BNode stackNode;
		BDirectory stackDirectory;
		BNode* node;
		if (isDirectory) {
			node = &stackDirectory;
			error = stackDirectory.SetTo(&directory, entry->d_name);
		} else {
			node = &stackNode;
			error = stackNode.SetTo(&directory, entry->d_name);
		}

		if (error != B_OK) {
			throw Exception(isDirectory
					? B_TRANSACTION_FAILED_TO_OPEN_DIRECTORY
					: B_TRANSACTION_FAILED_TO_OPEN_FILE)
				.SetPath1(_GetPath(
					FSUtils::Entry(directory, entry->d_name),
					entry->d_name))
				.SetSystemError(error);
		}

		if (!isDirectory || !nonDirectoriesOnly) {
			error = node->WriteAttrString(kPackageFileAttribute, &value);
			if (error != B_OK) {
				throw Exception(B_TRANSACTION_FAILED_TO_WRITE_FILE_ATTRIBUTE)
					.SetPath1(_GetPath(
						FSUtils::Entry(directory, entry->d_name),
						entry->d_name))
					.SetSystemError(error);
			}
		}

		// recurse
		if (isDirectory) {
			_TagPackageEntriesRecursively(stackDirectory, value,
				nonDirectoriesOnly);
		}
	}
}


/*static*/ status_t
CommitTransactionHandler::_AssertEntriesAreEqual(const BEntry& entry,
	const BDirectory* directory)
{
	BFile a;
	status_t status = a.SetTo(&entry, B_READ_ONLY);
	if (status != B_OK)
		return status;

	BFile b;
	status = b.SetTo(directory, entry.Name(), B_READ_ONLY);
	if (status != B_OK)
		return status;

	off_t aSize;
	status = a.GetSize(&aSize);
	if (status != B_OK)
		return status;

	off_t bSize;
	status = b.GetSize(&bSize);
	if (status != B_OK)
		return status;

	if (aSize != bSize)
		return B_FILE_EXISTS;

	const size_t bufferSize = 4096;
	uint8 aBuffer[bufferSize];
	uint8 bBuffer[bufferSize];

	while (aSize > 0) {
		ssize_t aRead = a.Read(aBuffer, bufferSize);
		ssize_t bRead = b.Read(bBuffer, bufferSize);
		if (aRead < 0 || aRead != bRead)
			return B_FILE_EXISTS;
		if (memcmp(aBuffer, bBuffer, aRead) != 0)
			return B_FILE_EXISTS;
		aSize -= aRead;
	}

	INFORM("CommitTransactionHandler::_AssertEntriesAreEqual(): "
		"Package file '%s' already exists in target folder "
		"with equal contents\n", entry.Name());
	return B_OK;
}
