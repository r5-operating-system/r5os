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

#include "SystemCheck.h"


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


/*!	Starts ntfsresize with  arguments (NULL-terminated, without the program
	name), writes  input to its standard input, and hands each line it
	prints to  hook and  log. ntfsresize sends its errors to the same
	stream itself. A progress line ends with '\r'. The exit code is put in
	exitCode.
*/
static status_t
run_ntfsresize(const char* const* arguments, const char* input,
	install_ntfs_hook hook, void* cookie, BString* log, int* exitCode)
{
	BString program;
	status_t status = install_ntfs_resize_program(&program);
	if (status != B_OK)
		return status;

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

	int output[2];
	int inputPipe[2];
	if (pipe(output) != 0)
		return errno;
	if (pipe(inputPipe) != 0) {
		status = errno;
		close(output[0]);
		close(output[1]);
		return status;
	}

	pid_t child = fork();
	if (child < 0) {
		status = errno;
		close(output[0]);
		close(output[1]);
		close(inputPipe[0]);
		close(inputPipe[1]);
		return status;
	}
	if (child == 0) {
		dup2(inputPipe[0], STDIN_FILENO);
		dup2(output[1], STDOUT_FILENO);
		dup2(output[1], STDERR_FILENO);
		close(inputPipe[0]);
		close(inputPipe[1]);
		close(output[0]);
		close(output[1]);
		// The numbers and texts as the source prints them.
		setenv("LC_ALL", "C", 1);
		execv(argv[0], (char* const*)argv);
		_exit(127);
	}

	close(inputPipe[0]);
	close(output[1]);
	if (input != NULL) {
		size_t length = strlen(input);
		if (write(inputPipe[1], input, length) != (ssize_t)length) {
			// ntfsresize may have stopped before it asked; its exit code
			// says why.
		}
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
	while (waitpid(child, &waitStatus, 0) < 0) {
		if (errno != EINTR)
			return errno;
	}
	*exitCode = WIFEXITED(waitStatus) ? WEXITSTATUS(waitStatus) : -1;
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
	install_ntfs_hook hook, void* cookie, BString* log, BString* output,
	int* exitCode)
{
	collect_cookie collect = { hook, cookie, output };
	return run_ntfsresize(arguments, input, collect_hook, &collect, log,
		exitCode);
}


status_t
install_ntfs_minimum_size(const char* devicePath, off_t* minimum,
	BString* log)
{
	const char* arguments[] = { "--info-mb-only", "--no-progress-bar",
		devicePath, NULL };
	BString output;
	int exitCode = -1;
	status_t status = run_and_collect(arguments, NULL, NULL, NULL, log,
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


static status_t
dry_run(const char* devicePath, const char* size, install_ntfs_hook hook,
	void* cookie, BString* log)
{
	const char* arguments[] = { "--no-action", "--size", size, devicePath,
		NULL };
	BString output;
	int exitCode = -1;
	status_t status = run_and_collect(arguments, NULL, hook, cookie, log,
		&output, &exitCode);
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
	return dry_run(devicePath, size.String(), hook, cookie, log);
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
	if (newSize <= 0 || newSize % kMebibyte != 0
		|| newSize >= partition->Size()) {
		return B_BAD_VALUE;
	}
	BPath path;
	status = partition->GetPath(&path);
	if (status != B_OK)
		return status;

	// 2. The checks again, right before writing: nothing on this disk
	// may be encrypted, hibernated or left open by Windows.
	SystemCheck check(device.ID());
	if (check.InitCheck() != B_OK)
		return check.InitCheck();
	const uint32 kRefuse = SYSTEM_CHECK_BITLOCKER | SYSTEM_CHECK_HIBERNATED
		| SYSTEM_CHECK_CACHED_METADATA | SYSTEM_CHECK_JOURNAL_NOT_CLEAN
		| SYSTEM_CHECK_READ_ERROR | SYSTEM_CHECK_READ_ONLY;
	for (int32 i = 0; i < check.CountPartitions(); i++) {
		if ((check.PartitionAt(i)->flags & kRefuse) != 0) {
			if (log != NULL) {
				*log << "refused: partition " << check.PartitionAt(i)->id
					<< " flags " << check.PartitionAt(i)->flags << "\n";
			}
			return B_NOT_ALLOWED;
		}
	}
	if (check.Health().mediaStatus != B_OK)
		return B_DEV_NOT_READY;
	// The check may have mounted and unmounted it; it must be unmounted.
	if (roster.GetPartitionWithID(partitionID, &device, &partition) != B_OK
		|| partition->IsMounted()) {
		return B_BUSY;
	}

	// 3. ntfsresize's own minimum.
	off_t minimum = 0;
	status = install_ntfs_minimum_size(path.Path(), &minimum, log);
	if (status != B_OK)
		return status;
	if (newSize < minimum)
		return B_BAD_VALUE;

	// 4. The dry run with the same size.
	BString size;
	size << newSize;
	status = dry_run(path.Path(), size.String(), hook, cookie, log);
	if (status != B_OK)
		return status;

	// 5. The real resize. No --force: a volume Windows marked for chkdsk
	// is refused, and so is a disk with bad sectors (no --bad-sectors).
	// The one question is answered with "y".
	const char* arguments[] = { "--size", size.String(), path.Path(), NULL };
	BString output;
	int exitCode = -1;
	status = run_and_collect(arguments, "y\n", hook, cookie, log, &output,
		&exitCode);
	if (status != B_OK)
		return status;
	return exitCode == 0 && output.FindFirst(kResized) >= 0 ? B_OK : B_ERROR;
}
