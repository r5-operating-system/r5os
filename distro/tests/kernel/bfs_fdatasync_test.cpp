/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


/*!	Checks that what fdatasync(), fsync(), and writing to a file that was opened
	with O_DSYNC or O_SYNC confirmed survives a crash.

	A BFS volume in an image file is mounted, a file on it extended and synced.
	The image is then copied as it is, while the volume is still mounted: that
	is what a computer finds on its disk after it stopped at this moment. The
	copy is mounted, too, which replays its log, and must have the whole file.

	The same is done for each call that writes, with O_DSYNC and O_SYNC.

	The last rounds do that with files that got the blocks of directories that
	were removed just before: the log still has the directories, and replaying
	it must not bring them back over the files.
*/


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <sys/uio.h>
// SPDX-SnippetEnd
#include <unistd.h>

#include <fs_volume.h>
#include <OS.h>


static const off_t kImageSize = 24 * 1024 * 1024;
static const int kRounds = 9;
static const int kReuseRounds = 5;
static const off_t kFreeForReuse = 1536 * 1024;
static const size_t kReuseFileSize = 150 * 1000;
static const int kMaxReuseFiles = 8;

static char sBase[256];
static char sImage[300];
static char sCopy[300];
static char sMountPoint[300];
static char sCopyMountPoint[300];


static void
clean_up()
{
	fs_unmount_volume(sCopyMountPoint, B_FORCE_UNMOUNT);
	fs_unmount_volume(sMountPoint, B_FORCE_UNMOUNT);
	unlink(sCopy);
	unlink(sImage);
	rmdir(sCopyMountPoint);
	rmdir(sMountPoint);
	rmdir(sBase);
}


static void
fail(const char* what, const char* reason)
{
	printf("FAILED: %s: %s\n", what, reason);
	clean_up();
	exit(1);
}


static void
copy_image()
{
	static char buffer[1024 * 1024];

	int from = open(sImage, O_RDONLY);
	int to = open(sCopy, O_CREAT | O_TRUNC | O_WRONLY, 0644);
	if (from < 0 || to < 0)
		fail("copying the image", strerror(errno));

	ssize_t bytes;
	while ((bytes = read(from, buffer, sizeof(buffer))) > 0) {
		if (write(to, buffer, bytes) != bytes)
			fail("copying the image", strerror(errno));
	}

	close(from);
	close(to);
}


static char
content_at(int round, off_t position)
{
	return (char)(position * 7 + position / 251 + round);
}


static void
mount_copy()
{
	dev_t device = fs_mount_volume(sCopyMountPoint, sCopy, "bfs", 0, NULL);
	if (device < 0)
		fail("mounting the copy", strerror(device));
}


static void
unmount_copy()
{
	// The launch_daemon looks through each new volume, and keeps it busy for a
	// moment.
	status_t status = fs_unmount_volume(sCopyMountPoint, 0);
	for (int i = 0; status == B_BUSY && i < 100; i++) {
		snooze(100000);
		status = fs_unmount_volume(sCopyMountPoint, 0);
	}
	if (status != B_OK)
		fail("unmounting the copy", strerror(status));
}


/*!	\a dataOnly: use fdatasync(). \a separateFD: sync with a second file
	descriptor, that has written nothing itself. \a openFlags: O_DSYNC or
	O_SYNC, which do not need any of that.
*/
static bool
test_round(int round, bool dataOnly, bool separateFD, int openFlags)
{
	char path[400];
	char copyPath[400];
	snprintf(path, sizeof(path), "%s/file%d", sMountPoint, round);
	snprintf(copyPath, sizeof(copyPath), "%s/file%d", sCopyMountPoint, round);

	int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | openFlags, 0644);
	if (fd < 0)
		fail("creating a file", strerror(errno));
	int syncFD = fd;
	if (separateFD) {
		syncFD = open(path, O_RDWR);
		if (syncFD < 0)
			fail("opening a file", strerror(errno));
	}

	// The file exists on the disk already, only its growth is new
	if (fsync(syncFD) != 0)
		fail("fsync", strerror(errno));

	const size_t size = 3000 + round * 40000;
	char* buffer = (char*)malloc(size);
	for (size_t i = 0; i < size; i++)
		buffer[i] = content_at(round, i);

	if (write(fd, buffer, size) != (ssize_t)size)
		fail("writing a file", strerror(errno));
	if (openFlags == 0
		&& (dataOnly ? fdatasync(syncFD) : fsync(syncFD)) != 0)
		fail("syncing a file", strerror(errno));

	copy_image();

	close(fd);
	if (separateFD)
		close(syncFD);

	mount_copy();

	bool success = false;
	off_t foundSize = -1;
	int copyFD = open(copyPath, O_RDONLY);
	if (copyFD >= 0) {
		struct stat stat;
		fstat(copyFD, &stat);
		foundSize = stat.st_size;

		char* found = (char*)calloc(1, size);
		success = foundSize == (off_t)size
			&& read(copyFD, found, size) == (ssize_t)size
			&& memcmp(found, buffer, size) == 0;
		free(found);
		close(copyFD);
	}
	free(buffer);

	unmount_copy();

	const char* method = openFlags == O_DSYNC ? "O_DSYNC"
		: openFlags == O_SYNC ? "O_SYNC" : dataOnly ? "fdatasync()" : "fsync()";
	printf("%s: %s%s: wrote %zu bytes, %lld bytes after the crash%s\n",
		success ? "ok" : "FAILED", method,
		separateFD ? " with another descriptor" : "", size,
		(long long)foundSize, success || foundSize != (off_t)size
			? "" : ", with wrong contents");
	return success;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
enum write_call {
	CALL_WRITE,
	CALL_PWRITE,
	CALL_WRITEV,
	CALL_WRITEV_POS
};

struct call_round {
	const char*	name;
	write_call	call;
	int			openFlags;
	bool		overwrite;
};

static const call_round kCallRounds[] = {
	{"write() over old data", CALL_WRITE, O_DSYNC, true},
	{"pwrite()", CALL_PWRITE, O_DSYNC, false},
	{"pwrite() over old data", CALL_PWRITE, O_SYNC, true},
	{"writev()", CALL_WRITEV, O_DSYNC, false},
	{"writev() over old data", CALL_WRITEV, O_SYNC, true},
	{"writev_pos()", CALL_WRITEV_POS, O_SYNC, false},
	{"writev_pos() over old data", CALL_WRITEV_POS, O_DSYNC, true},
	{"write() with O_APPEND", CALL_WRITE, O_DSYNC | O_APPEND, false},
	{"writev() with O_APPEND", CALL_WRITEV, O_SYNC | O_APPEND, false}
};
static const int kCallRoundCount = sizeof(kCallRounds) / sizeof(kCallRounds[0]);


/*!	Each call that writes, to a file opened with O_DSYNC or O_SYNC. The start of
	the file, or an older version of all of it, is on the disk already.
*/
static bool
test_call_round(int round)
{
	const call_round& test = kCallRounds[round];
	static const size_t kSize = 65000;
	static const size_t kStart = 5000;
	static char wanted[kSize];
	static char buffer[kSize];

	char path[400];
	snprintf(path, sizeof(path), "%s/call%d", sMountPoint, round);
	for (size_t i = 0; i < kSize; i++) {
		wanted[i] = content_at(round, i);
		buffer[i] = i < kStart ? wanted[i] : ~wanted[i];
	}

	int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0644);
	if (fd < 0)
		fail("creating a file", strerror(errno));
	const size_t oldSize = test.overwrite ? kSize : kStart;
	if (write(fd, buffer, oldSize) != (ssize_t)oldSize || fsync(fd) != 0)
		fail("writing the old data", strerror(errno));
	close(fd);

	fd = open(path, O_WRONLY | test.openFlags);
	if (fd < 0)
		fail("opening a file", strerror(errno));
	if ((test.openFlags & O_APPEND) == 0
		&& (test.call == CALL_WRITE || test.call == CALL_WRITEV)
		&& lseek(fd, kStart, SEEK_SET) != (off_t)kStart) {
		fail("lseek", strerror(errno));
	}

	const size_t length = kSize - kStart;
	iovec vecs[2];
	vecs[0].iov_base = wanted + kStart;
	vecs[0].iov_len = length / 3;
	vecs[1].iov_base = wanted + kStart + length / 3;
	vecs[1].iov_len = length - length / 3;

	ssize_t written = -1;
	switch (test.call) {
		case CALL_WRITE:
			written = write(fd, wanted + kStart, length);
			break;
		case CALL_PWRITE:
			written = pwrite(fd, wanted + kStart, length, kStart);
			break;
		case CALL_WRITEV:
			written = writev(fd, vecs, 2);
			break;
		case CALL_WRITEV_POS:
			written = writev_pos(fd, kStart, vecs, 2);
			break;
	}
	if (written != (ssize_t)length)
		fail(test.name, strerror(errno));

	copy_image();
	close(fd);
	mount_copy();

	snprintf(path, sizeof(path), "%s/call%d", sCopyMountPoint, round);
	bool success = false;
	fd = open(path, O_RDONLY);
	if (fd >= 0) {
		struct stat stat;
		memset(buffer, 0, sizeof(buffer));
		success = fstat(fd, &stat) == 0 && stat.st_size == (off_t)kSize
			&& read(fd, buffer, kSize) == (ssize_t)kSize
			&& memcmp(buffer, wanted, kSize) == 0;
		close(fd);
	}
	unmount_copy();

	printf("%s: %s, %s\n", success ? "ok" : "FAILED", test.name,
		(test.openFlags & O_SYNC) != 0 ? "O_SYNC" : "O_DSYNC");
	return success;
}


/*!	A write far behind the end. What is between has to be zeros after the crash,
	not what a removed file left there.
*/
static bool
test_gap_round()
{
	static const size_t kStart = 5000;
	static const size_t kLength = 4000;
	static const size_t kSize = 3 * 1024 * 1024;
	static char buffer[kSize];

	char path[400];
	snprintf(path, sizeof(path), "%s/gap", sMountPoint);
	int fd = open(path, O_CREAT | O_EXCL | O_WRONLY | O_DSYNC, 0644);
	if (fd < 0)
		fail("creating a file", strerror(errno));
	memset(buffer, 'a', kStart);
	if (write(fd, buffer, kStart) != (ssize_t)kStart
		|| pwrite(fd, buffer, kLength, kSize - kLength) != (ssize_t)kLength) {
		fail("writing a file", strerror(errno));
	}

	copy_image();
	close(fd);
	mount_copy();

	snprintf(path, sizeof(path), "%s/gap", sCopyMountPoint);
	bool success = false;
	fd = open(path, O_RDONLY);
	if (fd >= 0) {
		struct stat stat;
		success = fstat(fd, &stat) == 0 && stat.st_size == (off_t)kSize
			&& read(fd, buffer, kSize) == (ssize_t)kSize;
		for (size_t i = 0; success && i < kSize; i++) {
			const bool written = i < kStart || i >= kSize - kLength;
			success = buffer[i] == (written ? 'a' : 0);
		}
		close(fd);
	}
	unmount_copy();

	snprintf(path, sizeof(path), "%s/gap", sMountPoint);
	unlink(path);

	printf("%s: pwrite() far behind the end, O_DSYNC\n",
		success ? "ok" : "FAILED");
	return success;
}


struct shared_record {
	int32	writer;
	int32	number;
	char	filler[56];
};

struct shared_writer {
	int		fd;
	int32	writer;
	bool	failed;
};

static const int32 kSharedRecords = 50;


static status_t
write_shared_records(void* data)
{
	shared_writer* writer = (shared_writer*)data;
	for (int32 i = 0; i < kSharedRecords; i++) {
		shared_record record;
		memset(&record, 0, sizeof(record));
		record.writer = writer->writer;
		record.number = i;
		if (write(writer->fd, &record, sizeof(record)) != sizeof(record))
			writer->failed = true;
	}
	return B_OK;
}


/*!	Two threads write to one descriptor. This only tells how many records were
	lost, to compare two builds: nothing locks the position of a descriptor
	(#6156), so some can get lost at any time.
*/
static void
count_lost_records()
{
	char path[400];
	snprintf(path, sizeof(path), "%s/shared", sMountPoint);
	int fd = open(path, O_CREAT | O_EXCL | O_RDWR | O_SYNC, 0644);
	if (fd < 0)
		fail("creating a file", strerror(errno));

	shared_writer writers[2];
	thread_id threads[2];
	for (int32 i = 0; i < 2; i++) {
		writers[i].fd = fd;
		writers[i].writer = i + 1;
		writers[i].failed = false;
		threads[i] = spawn_thread(&write_shared_records, "writer",
			B_NORMAL_PRIORITY, &writers[i]);
		if (threads[i] < 0)
			fail("starting a thread", strerror(threads[i]));
	}
	for (int32 i = 0; i < 2; i++)
		resume_thread(threads[i]);
	for (int32 i = 0; i < 2; i++) {
		status_t result;
		wait_for_thread(threads[i], &result);
	}
	if (writers[0].failed || writers[1].failed)
		fail("writing with two threads", "a write failed");

	int32 found = 0;
	shared_record record;
	for (off_t position = 0;
			pread(fd, &record, sizeof(record), position) == sizeof(record);
			position += sizeof(record)) {
		if (record.writer == 1 || record.writer == 2)
			found++;
	}
	close(fd);
	unlink(path);

	printf("note: two threads on one descriptor: %d of %d records lost\n",
		(int)(2 * kSharedRecords - found), (int)(2 * kSharedRecords));
}
// SPDX-SnippetEnd


static off_t
free_space()
{
	struct statvfs info;
	if (statvfs(sMountPoint, &info) != 0)
		fail("statvfs", strerror(errno));
	return (off_t)info.f_bfree * info.f_frsize;
}


//!	Leaves so little space that what is freed will be used again right away.
static void
fill_volume()
{
	char path[400];
	snprintf(path, sizeof(path), "%s/fill", sMountPoint);
	int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0644);
	if (fd < 0)
		fail("creating a file", strerror(errno));

	static char buffer[64 * 1024];
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	memset(buffer, 0xaa, sizeof(buffer));
		// to be seen when it turns up in another file
	// SPDX-SnippetEnd
	while (free_space() > kFreeForReuse) {
		if (write(fd, buffer, sizeof(buffer)) != (ssize_t)sizeof(buffer))
			fail("filling the volume", strerror(errno));
	}
	fsync(fd);
	close(fd);
	sync();
}


static bool
test_reuse_round(int round)
{
	const bigtime_t start = system_time();
	char path[400];
	char entry[500];

	// Several blocks of directory, that are in the log
	for (int i = 0; i < 4; i++) {
		snprintf(path, sizeof(path), "%s/directory%d", sMountPoint, i);
		if (mkdir(path, 0755) != 0)
			fail("creating a directory", strerror(errno));
		for (int j = 0; j < 80; j++) {
			snprintf(entry, sizeof(entry), "%s/quite-a-long-name-of-an-entry-%d",
				path, j);
			if (symlink("nowhere", entry) != 0)
				fail("creating a link", strerror(errno));
		}
		int fd = open(path, O_RDONLY);
		if (fd < 0 || fsync(fd) != 0)
			fail("syncing a directory", strerror(errno));
		close(fd);
	}
	for (int i = 0; i < 4; i++) {
		snprintf(path, sizeof(path), "%s/directory%d", sMountPoint, i);
		for (int j = 0; j < 80; j++) {
			snprintf(entry, sizeof(entry), "%s/quite-a-long-name-of-an-entry-%d",
				path, j);
			unlink(entry);
		}
		if (rmdir(path) != 0)
			fail("removing a directory", strerror(errno));
	}

	static char buffer[kReuseFileSize];
	int files = 0;
	while (files < kMaxReuseFiles
		&& free_space() > (off_t)kReuseFileSize + 100 * 1024) {
		snprintf(path, sizeof(path), "%s/reuse%d", sMountPoint, files);
		for (size_t i = 0; i < sizeof(buffer); i++)
			buffer[i] = content_at(round * 10 + files, i);

		int fd = open(path, O_CREAT | O_EXCL | O_WRONLY, 0644);
		if (fd < 0)
			fail("creating a file", strerror(errno));
		if (write(fd, buffer, sizeof(buffer)) != (ssize_t)sizeof(buffer))
			fail("writing a file", strerror(errno));
		if (fsync(fd) != 0)
			fail("syncing a file", strerror(errno));
		close(fd);
		files++;
	}

	copy_image();
	mount_copy();

	int wrong = 0;
	static char found[kReuseFileSize];
	for (int file = 0; file < files; file++) {
		snprintf(path, sizeof(path), "%s/reuse%d", sCopyMountPoint, file);
		memset(found, 0, sizeof(found));
		int fd = open(path, O_RDONLY);
		bool same = fd >= 0
			&& read(fd, found, sizeof(found)) == (ssize_t)sizeof(found);
		for (size_t i = 0; same && i < sizeof(found); i++)
			same = found[i] == content_at(round * 10 + file, i);
		if (!same)
			wrong++;
		if (fd >= 0)
			close(fd);
	}

	unmount_copy();

	for (int file = 0; file < files; file++) {
		snprintf(path, sizeof(path), "%s/reuse%d", sMountPoint, file);
		unlink(path);
	}

	printf("%s: %d files in the space of removed directories, %d wrong after "
		"the crash (%lld ms)\n", wrong == 0 && files > 0 ? "ok" : "FAILED", files,
		wrong, (long long)(system_time() - start) / 1000);
	return wrong == 0 && files > 0;
}


int
main()
{
	alarm(600);
		// This takes some seconds, but a busy disk can need long for each
		// fsync(), and there are some 300 of them.
	setvbuf(stdout, NULL, _IOLBF, 0);
		// if that is not enough, show how far it came

	const char* directory = getenv("TMPDIR");
	snprintf(sBase, sizeof(sBase), "%s/bfs_fdatasync_test-%d",
		directory != NULL ? directory : "/tmp", (int)getpid());
	snprintf(sImage, sizeof(sImage), "%s/image", sBase);
	snprintf(sCopy, sizeof(sCopy), "%s/copy", sBase);
	snprintf(sMountPoint, sizeof(sMountPoint), "%s/mounted", sBase);
	snprintf(sCopyMountPoint, sizeof(sCopyMountPoint), "%s/mounted-copy",
		sBase);

	if (mkdir(sBase, 0755) != 0 || mkdir(sMountPoint, 0755) != 0
		|| mkdir(sCopyMountPoint, 0755) != 0)
		fail("creating the directories", strerror(errno));

	int fd = open(sImage, O_CREAT | O_EXCL | O_WRONLY, 0644);
	if (fd < 0 || ftruncate(fd, kImageSize) != 0)
		fail("creating the image", strerror(errno));
	close(fd);

	char command[400];
	snprintf(command, sizeof(command), "mkfs -q -t bfs \"%s\" test >/dev/null",
		sImage);
	if (system(command) != 0)
		fail("mkfs", "did not work");

	dev_t device = fs_mount_volume(sMountPoint, sImage, "bfs", 0, NULL);
	if (device < 0)
		fail("mounting the image", strerror(device));

	int failed = 0;
	for (int round = 0; round < kRounds; round++) {
		const int openFlags = round < 6 ? 0 : round % 2 == 0 ? O_DSYNC : O_SYNC;
		if (!test_round(round, round % 3 != 2, round % 3 == 1, openFlags))
			failed++;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	for (int round = 0; round < kCallRoundCount; round++) {
		if (!test_call_round(round))
			failed++;
	}
	count_lost_records();

	// Free blocks that are not all zeros, for the gap
	fill_volume();
	char fillPath[400];
	snprintf(fillPath, sizeof(fillPath), "%s/fill", sMountPoint);
	if (unlink(fillPath) != 0)
		fail("removing a file", strerror(errno));
	sync();
	if (!test_gap_round())
		failed++;
	// SPDX-SnippetEnd

	fill_volume();
	for (int round = 0; round < kReuseRounds; round++) {
		if (!test_reuse_round(round))
			failed++;
	}

	clean_up();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const int count = kRounds + kCallRoundCount + 1 + kReuseRounds;
	if (failed > 0) {
		printf("FAILED: %d of %d\n", failed, count);
		return 1;
	}
	printf("all %d passed\n", count);
	// SPDX-SnippetEnd
	return 0;
}
