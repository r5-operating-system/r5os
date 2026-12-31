/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "NtfsResize.h"

#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

#include <DiskDevice.h>
#include <DiskDeviceRoster.h>
#include <FindDirectory.h>
#include <Partition.h>
#include <Path.h>

#include <R5Storage.h>

#include <r5_devfs_defs.h>


extern char** environ;

static const off_t kMebibyte = 1024LL * 1024;
// ntfsresize's MB (NTFS_MBYTE in ntfsresize.c).
static const off_t kNtfsMegabyte = 1000LL * 1000;

// The texts ntfsresize prints; its source asks other tools to rely on them
// ("external tools grep for them"). build-ntfsresize.sh checks that each
// one is in the program.
static const char* kProgress = "percent completed";
static const char* kDryRunPassed = "The read-only test run ended successfully.";
static const char* kResized = "Successfully resized NTFS on device";
static const char* kMinimum = "Minsize (in MB):";
// Printed right before its first write.
static const char* kWriteBegins = "Schedule chkdsk for NTFS consistency check";


status_t
install_ntfs_resize_program(BString* path)
{
	BPath bin;
	status_t status = find_directory(B_SYSTEM_BIN_DIRECTORY, &bin);
	if (status != B_OK)
		return status;
	bin.Append("ntfsresize");
	struct stat st;
	if (stat(bin.Path(), &st) != 0 || !S_ISREG(st.st_mode)
		|| (st.st_mode & S_IXUSR) == 0) {
		return B_ENTRY_NOT_FOUND;
	}
	path->SetTo(bin.Path());
	return B_OK;
}


/*!	What install_ntfs_shrink() has of the partition. */
struct ntfs_hold {
	int			fd;
	const char*	path;
	bool		keep;
		// a write has failed: held as long as this program runs

	~ntfs_hold()
	{
		if (fd < 0 || keep)
			return;
		// The copy of an ntfsresize that has ended can be closed a moment
		// later than waitpid() returns. The caller goes on with the partition
		// at once, so the hold does not wait for that.
		ioctl(fd, R5_DEVFS_RELEASE_PARTITION);
		close(fd);
	}
};


/*!	Starts ntfsresize with  arguments (NULL-terminated, without the program
	name), writes  input to its standard input, and hands each line it
	prints to  hook and  log. ntfsresize sends its errors to the same
	stream itself. A progress line ends with '\r'. The exit code is put in
	exitCode, -1 when a signal ended it.  hold can be NULL. ntfsresize gets its
	descriptor as well, so the hold lasts as long as it writes, also when the
	Installer ends before it. It must also reach its end then: it does not look
	at SIGPIPE, and prints while it writes, so without a reader the signal would
	stop it halfway.
*/
static status_t
run_ntfsresize(const char* const* arguments, const char* input,
	ntfs_hold* hold, install_ntfs_hook hook, void* cookie, BString* log,
	int* exitCode)
{
	BString program;
	status_t status = install_ntfs_resize_program(&program);
	if (status != B_OK)
		return status;

	const int holdDescriptor = hold != NULL ? hold->fd : -1;
	if (hold != NULL) {
		// A disk that was pulled out leaves its name to the next one.
		struct stat held;
		struct stat named;
		if (fstat(hold->fd, &held) != 0 || stat(hold->path, &named) != 0)
			return errno;
		if (held.st_dev != named.st_dev || held.st_ino != named.st_ino)
			return B_BUSY;
	}

	const char* argv[16];
	int argc = 0;
	argv[argc++] = program.String();
	for (int i = 0; arguments[i] != NULL && argc < 15; i++)
		argv[argc++] = arguments[i];
	argv[argc] = NULL;

	if (log != NULL) {
		*log << "$";
		for (int i = 0; i < argc; i++)
			*log << " " << argv[i];
		*log << "\n";
	}

	// The environment for the child, built before fork(): the Installer
	// has several threads, and after fork() the child may only call
	// async-signal-safe functions (no malloc, so no setenv()). LC_ALL=C
	// gives the numbers and texts as the source prints them.
	int environCount = 0;
	while (environ != NULL && environ[environCount] != NULL)
		environCount++;
	char** envp = (char**)malloc((environCount + 2) * sizeof(char*));
	if (envp == NULL)
		return B_NO_MEMORY;
	int envc = 0;
	for (int i = 0; i < environCount; i++) {
		if (strncmp(environ[i], "LC_ALL=", 7) != 0)
			envp[envc++] = environ[i];
	}
	envp[envc++] = (char*)"LC_ALL=C";
	envp[envc] = NULL;

	// Every descriptor above 2 is closed in the child, so ntfsresize does
	// not keep the Installer's devices or log open. Only the hold stays.
	int maxDescriptor = getdtablesize();

	int output[2];
	int inputPipe[2];
	if (pipe(output) != 0) {
		status = errno;
		free(envp);
		return status;
	}
	if (pipe(inputPipe) != 0) {
		status = errno;
		close(output[0]);
		close(output[1]);
		free(envp);
		return status;
	}

	// SIG_IGN stays over execve(): a write to a pipe without a reader is then
	// only an error, which ntfsresize does not look at.
	struct sigaction ignore;
	memset(&ignore, 0, sizeof(ignore));
	ignore.sa_handler = SIG_IGN;
	sigemptyset(&ignore.sa_mask);

	pid_t child = fork();
	if (child < 0) {
		status = errno;
		close(output[0]);
		close(output[1]);
		close(inputPipe[0]);
		close(inputPipe[1]);
		free(envp);
		return status;
	}
	if (child == 0) {
		// Only sigaction(), dup2(), close(), fcntl(), execve() and _exit()
		// here.
		if (sigaction(SIGPIPE, &ignore, NULL) != 0)
			_exit(127);
		if (dup2(inputPipe[0], STDIN_FILENO) < 0
			|| dup2(output[1], STDOUT_FILENO) < 0
			|| dup2(output[1], STDERR_FILENO) < 0) {
			_exit(127);
		}
		for (int fd = STDERR_FILENO + 1; fd < maxDescriptor; fd++) {
			if (fd != holdDescriptor)
				close(fd);
		}
		if (holdDescriptor >= 0 && fcntl(holdDescriptor, F_SETFD, 0) != 0)
			_exit(127);
		execve(argv[0], (char* const*)argv, envp);
		_exit(127);
	}
	free(envp);

	close(inputPipe[0]);
	close(output[1]);
	if (input != NULL) {
		// If ntfsresize has already stopped (it refused, or execve()
		// failed), the pipe has no reader: ignore SIGPIPE so the write
		// returns EPIPE instead of ending the Installer. The exit code
		// says why it stopped.
		struct sigaction previous;
		bool restore = sigaction(SIGPIPE, &ignore, &previous) == 0;
		size_t length = strlen(input);
		ssize_t written;
		do {
			written = write(inputPipe[1], input, length);
		} while (written < 0 && errno == EINTR);
		if (restore)
			sigaction(SIGPIPE, &previous, NULL);
	}
	close(inputPipe[1]);

	BString line;
	char buffer[512];
	while (true) {
		ssize_t bytesRead = read(output[0], buffer, sizeof(buffer));
		if (bytesRead < 0 && errno == EINTR)
			continue;
		if (bytesRead <= 0)
			break;
		for (ssize_t i = 0; i < bytesRead; i++) {
			char c = buffer[i];
			if (c != '\n' && c != '\r') {
				line.Append(c, 1);
				continue;
			}
			if (line.Length() == 0)
				continue;
			float percent = -1;
			if (line.FindFirst(kProgress) >= 0)
				percent = strtof(line.String(), NULL);
			if (hook != NULL)
				hook(percent, line.String(), cookie);
			// Progress lines go to the log only at whole tens.
			if (log != NULL && (percent < 0
					|| (int)percent % 10 == 0)) {
				*log << line << "\n";
			}
			line.Truncate(0);
		}
	}
	if (line.Length() > 0) {
		if (hook != NULL)
			hook(-1, line.String(), cookie);
		if (log != NULL)
			*log << line << "\n";
	}
	close(output[0]);

	int waitStatus = 0;
	pid_t ended;
	do {
		ended = waitpid(child, &waitStatus, 0);
	} while (ended < 0 && errno == EINTR);
	// An error means that there is no such child any more: it has ended, and
	// nobody knows how.
	*exitCode = ended == child && WIFEXITED(waitStatus)
		? WEXITSTATUS(waitStatus) : -1;
	if (log != NULL)
		*log << "exit " << *exitCode << "\n";
	return B_OK;
}


/*!	Runs ntfsresize and keeps its whole output in  output as well, to look
	for a text in it.
*/
struct collect_cookie {
	install_ntfs_hook	hook;
	void*				cookie;
	BString*			output;
};


static void
collect_hook(float percent, const char* line, void* cookie)
{
	collect_cookie* collect = (collect_cookie*)cookie;
	if (percent < 0)
		*collect->output << line << "\n";
	if (collect->hook != NULL)
		collect->hook(percent, line, collect->cookie);
}


static status_t
run_and_collect(const char* const* arguments, const char* input,
	ntfs_hold* hold, install_ntfs_hook hook, void* cookie, BString* log,
	BString* output, int* exitCode)
{
	collect_cookie collect = { hook, cookie, output };
	return run_ntfsresize(arguments, input, hold, collect_hook, &collect, log,
		exitCode);
}


int
install_ntfs_hold(const char* devicePath)
{
	int fd = open(devicePath, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return errno;
	if (ioctl(fd, R5_DEVFS_HOLD_PARTITION) != 0) {
		status_t status = errno;
		close(fd);
		return status;
	}
	return fd;
}


static status_t
minimum_size(const char* devicePath, ntfs_hold* hold, off_t* minimum,
	BString* log)
{
	const char* arguments[] = { "--info-mb-only", "--no-progress-bar",
		devicePath, NULL };
	BString output;
	int exitCode = -1;
	status_t status = run_and_collect(arguments, NULL, hold, NULL, NULL, log,
		&output, &exitCode);
	if (status != B_OK)
		return status;
	int32 at = output.FindFirst(kMinimum);
	if (exitCode != 0 || at < 0)
		return B_ERROR;
	long long megabytes = strtoll(output.String() + at + strlen(kMinimum),
		NULL, 10);
	if (megabytes <= 0)
		return B_ERROR;
	*minimum = (off_t)megabytes * kNtfsMegabyte;
	return B_OK;
}


status_t
install_ntfs_minimum_size(const char* devicePath, off_t* minimum,
	BString* log)
{
	return minimum_size(devicePath, NULL, minimum, log);
}


static status_t
dry_run(const char* devicePath, const char* size, ntfs_hold* hold,
	install_ntfs_hook hook, void* cookie, BString* log)
{
	const char* arguments[] = { "--no-action", "--size", size, devicePath,
		NULL };
	BString output;
	int exitCode = -1;
	status_t status = run_and_collect(arguments, NULL, hold, hook, cookie,
		log, &output, &exitCode);
	if (status != B_OK)
		return status;
	return exitCode == 0 && output.FindFirst(kDryRunPassed) >= 0
		? B_OK : B_ERROR;
}


status_t
install_ntfs_resize_dry_run(const char* devicePath, off_t newSize,
	install_ntfs_hook hook, void* cookie, BString* log)
{
	if (newSize <= 0)
		return B_BAD_VALUE;
	BString size;
	size << newSize;
	return dry_run(devicePath, size.String(), NULL, hook, cookie, log);
}


status_t
install_ntfs_shrink(partition_id partitionID, off_t newSize,
	install_ntfs_hook hook, void* cookie, BString* log)
{
	// 1. The partition as it is now.
	BDiskDeviceRoster roster;
	BDiskDevice device;
	BPartition* partition = NULL;
	status_t status = roster.GetPartitionWithID(partitionID, &device,
		&partition);
	if (status != B_OK)
		return status;
	if (partition->ContentType() == NULL
		|| strcmp(partition->ContentType(), "NT File System") != 0) {
		return B_BAD_TYPE;
	}
	if (partition->IsMounted())
		return B_BUSY;
			// ntfsresize cannot see Haiku's mounts (no mtab)
	if (partition->IsReadOnly() || device.IsReadOnly())
		return B_READ_ONLY_DEVICE;
	// The kernel does not look for another card in the reader while a part of
	// the disk is held.
	if (device.IsRemovableMedia())
		return B_NOT_SUPPORTED;
	if (newSize <= 0 || newSize % kMebibyte != 0
		|| newSize >= partition->Size()) {
		return B_BAD_VALUE;
	}
	BPath path;
	status = partition->GetPath(&path);
	if (status != B_OK)
		return status;
	const off_t offset = partition->Offset();
	const off_t oldSize = partition->Size();

	// 2. The checks again, right before writing: nothing on this disk
	// may be encrypted, hibernated or left open by Windows.
	BStorageKit::BSystemCheck check(device.ID());
	if (check.InitCheck() != B_OK)
		return check.InitCheck();
	const uint32 kRefuse = BStorageKit::B_SYSTEM_CHECK_BITLOCKER
		| BStorageKit::B_SYSTEM_CHECK_HIBERNATED
		| BStorageKit::B_SYSTEM_CHECK_CACHED_METADATA
		| BStorageKit::B_SYSTEM_CHECK_JOURNAL_NOT_CLEAN
		| BStorageKit::B_SYSTEM_CHECK_READ_ERROR
		| BStorageKit::B_SYSTEM_CHECK_READ_ONLY
		| BStorageKit::B_SYSTEM_CHECK_NOT_INSPECTED;
	for (int32 i = 0; i < check.CountPartitions(); i++) {
		if ((check.PartitionAt(i)->flags & kRefuse) != 0) {
			if (log != NULL) {
				*log << "refused: partition " << check.PartitionAt(i)->id
					<< " flags " << check.PartitionAt(i)->flags << "\n";
			}
			return B_NOT_ALLOWED;
		}
	}
	if (check.Health().media_status != B_OK)
		return B_DEV_NOT_READY;

	// 3. From here to the end of ntfsresize nobody can mount the partition.
	// ntfsresize cannot see a mount of R5 (no mtab), and the next steps can
	// take minutes. The check may have mounted it, and unmounted it again.
	ntfs_hold hold = { install_ntfs_hold(path.Path()), path.Path(), false };
	if (hold.fd < 0) {
		if (log != NULL)
			*log << "refused: no hold, " << strerror(hold.fd) << "\n";
		return hold.fd;
	}
	// It is still the partition that was checked. While that is held, the
	// kernel does not let the disk's other partitions change, so it stays so.
	BPath heldPath;
	if (roster.GetPartitionWithID(partitionID, &device, &partition) != B_OK
		|| partition->GetPath(&heldPath) != B_OK || heldPath != path
		|| partition->ContentType() == NULL
		|| strcmp(partition->ContentType(), "NT File System") != 0
		|| partition->Offset() != offset || partition->Size() != oldSize) {
		if (log != NULL)
			*log << "refused: the partition has changed\n";
		return B_BUSY;
	}

	// 4. ntfsresize's own minimum.
	off_t minimum = 0;
	status = minimum_size(path.Path(), &hold, &minimum, log);
	if (status != B_OK)
		return status;
	if (newSize < minimum)
		return B_BAD_VALUE;

	// 5. The dry run with the same size.
	BString size;
	size << newSize;
	status = dry_run(path.Path(), size.String(), &hold, hook, cookie, log);
	if (status != B_OK)
		return status;

	// 6. The real resize. No --force: a volume Windows marked for chkdsk
	// is refused, and so is a disk with bad sectors (no --bad-sectors).
	// The one question is answered with "y". A shutdown waits until it ends.
	const char* arguments[] = { "--size", size.String(), path.Path(), NULL };
	BString output;
	int exitCode = -1;
	if (ioctl(hold.fd, R5_DEVFS_BEGIN_WRITE) != 0)
		return errno;
	status = run_and_collect(arguments, "y\n", &hold, hook, cookie, log,
		&output, &exitCode);
	ioctl(hold.fd, R5_DEVFS_END_WRITE);
	if (status != B_OK)
		return status;
			// it was not started
	if (exitCode == 0 && output.FindFirst(kResized) >= 0)
		return B_OK;

	// It prints all it has to say when it ends by itself, so without the text
	// nothing was written. After a signal nobody knows.
	if (exitCode >= 0 && output.FindFirst(kWriteBegins) < 0)
		return B_ERROR;
	hold.keep = true;
	if (log != NULL)
		*log << "the write failed: the partition stays held\n";
	return kInstallNtfsWriteFailed;
}
