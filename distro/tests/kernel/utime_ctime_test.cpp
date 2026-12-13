// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// Setting a file's times marks its status change time (POSIX utime(),
// utimes(), utimensat(), futimens(); GitHub #3375, Haiku ticket #19045).
// Works on a file in the folder given as the first argument (default
// /tmp, which is on BFS). Prints one PASS or FAIL line per check; the exit
// status is the number of failures.

#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include <utime.h>

#include <fs_info.h>


static int sFailures = 0;


static void
check(bool ok, const char* name, const char* detail = "")
{
	printf("%s %s%s%s\n", ok ? "PASS" : "FAIL", name, detail[0] ? ": " : "",
		detail);
	if (!ok)
		sFailures++;
}


//! Checks a call's result; errno only matters when it failed.
static void
check_call(int result, const char* name)
{
	check(result == 0, name, result == 0 ? "" : strerror(errno));
}


static long double
seconds(const struct timespec& time)
{
	return time.tv_sec + time.tv_nsec / 1e9L;
}


static bool
stat_file(const char* path, struct stat& st)
{
	if (stat(path, &st) == 0)
		return true;
	printf("FAIL stat %s: %s\n", path, strerror(errno));
	sFailures++;
	return false;
}


// Waits long enough that a new status change time is later than the old.
static void
tick()
{
	usleep(1100000);
}


//! Checks that ctime moved past before (and is not in the future).
static void
check_ctime_bumped(const char* name, const char* path,
	const struct stat& before)
{
	struct stat after;
	if (!stat_file(path, after))
		return;
	char detail[160];
	snprintf(detail, sizeof(detail), "ctime %.3Lf -> %.3Lf, now %ld",
		seconds(before.st_ctim), seconds(after.st_ctim), (long)time(NULL));
	check(seconds(after.st_ctim) > seconds(before.st_ctim)
		&& after.st_ctim.tv_sec <= time(NULL) + 1, name, detail);
}


int
main(int argc, char** argv)
{
	const char* folder = argc > 1 ? argv[1] : "/tmp";
	char path[512];
	snprintf(path, sizeof(path), "%s/utime-ctime-%d", folder, (int)getpid());
	int fd = open(path, O_CREAT | O_TRUNC | O_RDWR, 0644);
	if (fd < 0) {
		printf("FAIL create %s: %s\n", path, strerror(errno));
		return 1;
	}

	fs_info info;
	if (fs_stat_dev(dev_for_path(folder), &info) == 0)
		printf("note: %s is on %s\n", folder, info.fsh_name);

	struct stat st;

	// 1. utime(path, NULL): both times now.
	if (stat_file(path, st)) {
		tick();
		check_call(utime(path, NULL), "utime(NULL) succeeds");
		check_ctime_bumped("utime(NULL) marks the status change time", path,
			st);
	}

	// 2. utime with explicit times in the past: mtime is set as asked, ctime
	// is now.
	if (stat_file(path, st)) {
		tick();
		struct utimbuf times = { 1000000, 2000000 };
		check_call(utime(path, &times), "utime(times) succeeds");
		check_ctime_bumped("utime(times) marks the status change time", path,
			st);
		struct stat after;
		if (stat_file(path, after)) {
			check(after.st_mtim.tv_sec == 2000000,
				"utime(times) sets the modification time");
		}
	}

	// 3. utimensat with only the access time.
	if (stat_file(path, st)) {
		tick();
		struct timespec times[2] = { { 0, UTIME_NOW }, { 0, UTIME_OMIT } };
		check_call(utimensat(AT_FDCWD, path, times, 0), "utimensat(atime only) succeeds");
		check_ctime_bumped("utimensat(atime only) marks the status change "
			"time", path, st);
		struct stat after;
		if (stat_file(path, after)) {
			check(after.st_mtim.tv_sec == st.st_mtim.tv_sec,
				"utimensat(atime only) keeps the modification time");
		}
	}

	// 4. Both UTIME_OMIT changes nothing.
	if (stat_file(path, st)) {
		tick();
		struct timespec times[2] = { { 0, UTIME_OMIT }, { 0, UTIME_OMIT } };
		check_call(utimensat(AT_FDCWD, path, times, 0), "utimensat(omit, omit) succeeds");
		struct stat after;
		if (stat_file(path, after)) {
			check(seconds(after.st_ctim) == seconds(st.st_ctim),
				"utimensat(omit, omit) keeps the status change time");
		}
	}

	// 5. futimens on the open file.
	if (stat_file(path, st)) {
		tick();
		check_call(futimens(fd, NULL), "futimens(NULL) succeeds");
		check_ctime_bumped("futimens marks the status change time", path, st);
	}

	// 6. utimes (microseconds).
	if (stat_file(path, st)) {
		tick();
		check_call(utimes(path, NULL), "utimes(NULL) succeeds");
		check_ctime_bumped("utimes marks the status change time", path, st);
	}

	// 7. chmod still marks it (as before).
	if (stat_file(path, st)) {
		tick();
		check_call(chmod(path, 0600), "chmod succeeds");
		check_ctime_bumped("chmod marks the status change time", path, st);
	}

	close(fd);
	unlink(path);
	printf("utime_ctime_test: %d failure(s)\n", sFailures);
	return sFailures;
}
