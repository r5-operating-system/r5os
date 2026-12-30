/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "StartTrail.h"

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include <KernelExport.h>
#include <OS.h>

#include <condition_variable.h>
#include <interrupts.h>

#include <r5_layer_haiku.h>


static const char* const kFolder = "/boot/system/var/log/r5-gpu";
static const char* const kFile = "/boot/system/var/log/r5-gpu/start.txt";
static const char* const kBefore
	= "/boot/system/var/log/r5-gpu/start-before.txt";

// The file always has this length, with empty lines at the end. A line then changes
// only blocks that the file already has, and fsync() is enough to keep it.
static const size_t kFileSize = 256 * 1024;
static const size_t kWaiting = 32 * 1024;
static const bigtime_t kPause = 100000;
// the start goes on without its line when the disk takes longer
static const bigtime_t kPatience = 500000;
// how long after the start the first screens and programs are followed
static const bigtime_t kLength = 60000000;

static int sFile = -1;
static off_t sWritten;
static char* sText;
static char* sCopy;
static size_t sLength;
static bigtime_t sStart;
static thread_id sWriter = -1;
static sem_id sWork = -1;
static bool sEnds;
// nothing is written any more; under the lock of the text
static bool sHasEnded;
static ConditionVariable sKept;
static int32 sLines;
static int32 sLinesKept;
static spinlock sTextLock = B_SPINLOCK_INITIALIZER;


/*!	"last": nobody adds a line after these. Both in one step, so that each line is
	either written here or never waited for.
*/
static void
write_lines(bool last)
{
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTextLock);
	size_t length = sLength;
	int32 lines = sLines;
	memcpy(sCopy, sText, length);
	sLength = 0;
	sHasEnded = last;
	release_spinlock(&sTextLock);
	restore_interrupts(state);

	if (length != 0 && sWritten + length <= kFileSize
		&& pwrite(sFile, sCopy, length, sWritten) == (ssize_t)length) {
		sWritten += length;
		fsync(sFile);
	}
	atomic_set(&sLinesKept, lines);
	sKept.NotifyAll();
}


/*!	This thread does all the work with the disk. The start of a card is deep in the
	stack of its thread, and a file system would need the rest of it.
*/
static status_t
write_trail(void* /*data*/)
{
	while (!sEnds && system_time() - sStart < kLength) {
		acquire_sem_etc(sWork, 1, B_RELATIVE_TIMEOUT, kPause);
		write_lines(false);
	}
	lx_layer_log_also(NULL);
	write_lines(true);
	return B_OK;
}


/*!	The file of the last start goes to another one, and is then written over where
	it is. A new file can be gone after the power went off.
*/
static status_t
make_file()
{
	mkdir(kFolder, 0755);
	sFile = open(kFile, O_RDWR | O_CREAT | O_CLOEXEC, 0644);
	if (sFile < 0)
		return errno;
	int before = open(kBefore, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0644);

	for (size_t at = 0; at < kFileSize; at += kWaiting) {
		ssize_t length = pread(sFile, sCopy, kWaiting, at);
		if (before >= 0 && length > 0)
			write(before, sCopy, length);
		memset(sCopy, '\n', kWaiting);
		if (pwrite(sFile, sCopy, kWaiting, at) != (ssize_t)kWaiting)
			return B_DEVICE_FULL;
	}
	fsync(sFile);
	if (before >= 0) {
		fsync(before);
		close(before);
	}
	// their names and lengths too
	sync();
	return B_OK;
}


void
start_trail_begin(const char* driver)
{
	sStart = system_time();
	sWritten = 0;
	sLength = 0;
	sText = (char*)malloc(kWaiting);
	sCopy = (char*)malloc(kWaiting);
	sLines = sLinesKept = 0;
	sEnds = false;
	sHasEnded = false;
	sKept.Init(&sLines, "gpu start trail");
	sWork = create_sem(0, "gpu start trail");
	status_t status = sText != NULL && sCopy != NULL && sWork >= 0
		? make_file() : B_NO_MEMORY;
	if (status == B_OK) {
		sWriter = spawn_kernel_thread(write_trail, "gpu start trail",
			B_URGENT_DISPLAY_PRIORITY, NULL);
		if (sWriter < 0)
			status = sWriter;
	}
	if (status != B_OK) {
		dprintf("%s: no trail of this start: %s\n", driver, strerror(status));
		start_trail_end();
		return;
	}
	resume_thread(sWriter);
	lx_layer_log_also(start_trail_add);
}


void
start_trail_add(const char* line)
{
	if (sText == NULL)
		return;

	char time[24];
	bigtime_t now = system_time();
	size_t timeLength = snprintf(time, sizeof(time), "%3d.%06d ",
		(int)(now / 1000000), (int)(now % 1000000));
	size_t length = strlen(line);

	bool mayWait = are_interrupts_enabled();
	cpu_status state = disable_interrupts();
	acquire_spinlock(&sTextLock);
	if (sHasEnded) {
		release_spinlock(&sTextLock);
		restore_interrupts(state);
		return;
	}
	if (sLength + timeLength + length <= kWaiting) {
		memcpy(sText + sLength, time, timeLength);
		memcpy(sText + sLength + timeLength, line, length);
		sLength += timeLength + length;
	}
	int32 mine = ++sLines;
	release_spinlock(&sTextLock);
	restore_interrupts(state);

	if (!mayWait || find_thread(NULL) == sWriter)
		return;
	ConditionVariableEntry entry;
	sKept.Add(&entry);
	release_sem_etc(sWork, 1, B_DO_NOT_RESCHEDULE);
	if (atomic_get(&sLinesKept) - mine < 0)
		entry.Wait(B_RELATIVE_TIMEOUT, kPatience);
}


void
start_trail_end()
{
	// After this nobody is in start_trail_add() any more.
	lx_layer_log_also(NULL);
	if (sWriter >= 0) {
		sEnds = true;
		release_sem(sWork);
		status_t status;
		while (wait_for_thread(sWriter, &status) == B_INTERRUPTED)
			;
		sWriter = -1;
	}
	if (sFile >= 0)
		close(sFile);
	if (sWork >= 0)
		delete_sem(sWork);
	sFile = -1;
	sWork = -1;
	free(sText);
	free(sCopy);
	sText = sCopy = NULL;
}
