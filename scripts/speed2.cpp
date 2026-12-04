/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Guest side of scripts/speed2-measure.py. Times boot-to-desktop helpers,
 * program start, folder walks and file copies. Every result line also goes
 * to /dev/dprintf so the host can read it on the serial port.
 */

#include <Application.h>
#include <Messenger.h>
#include <Roster.h>
#include <WindowInfo.h>

#include <fs_attr.h>
#include <fs_info.h>

#include <TypeConstants.h>

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>


static const char* kType = "text/plain";


static void
say(const char* fmt, ...)
{
	char line[768];
	va_list args;
	va_start(args, fmt);
	vsnprintf(line, sizeof(line), fmt, args);
	va_end(args);

	printf("%s\n", line);
	fflush(stdout);

	int fd = open("/dev/dprintf", O_WRONLY);
	if (fd >= 0) {
		char prefixed[800];
		int n = snprintf(prefixed, sizeof(prefixed), "speed2: %s\n", line);
		if (n > 0)
			write(fd, prefixed, (size_t)n);
		close(fd);
	}
}


static uint32
faults()
{
	system_info info;
	if (get_system_info(&info) != B_OK)
		return 0;
	return info.page_faults;
}


static bool
team_of(const char* signature, team_id* _team)
{
	app_info info;
	if (be_roster->GetAppInfo(signature, &info) != B_OK)
		return false;
	*_team = info.team;
	return true;
}


static int32
matching_windows(team_id team, const char* fragment)
{
	int32 count = 0;
	int32* tokens = get_token_list(team, &count);
	if (tokens == NULL)
		return 0;

	int32 matched = 0;
	for (int32 i = 0; i < count; i++) {
		client_window_info* info = get_window_info(tokens[i]);
		if (info == NULL)
			continue;
		if (fragment == NULL || fragment[0] == '\0'
			|| strstr(info->name, fragment) != NULL)
			matched++;
		free(info);
	}
	free(tokens);
	return matched;
}


static status_t
spawn_exec(int argc, char** argv)
{
	pid_t pid = fork();
	if (pid < 0)
		return errno;
	if (pid == 0) {
		execv(argv[0], argv);
		_exit(127);
	}
	return B_OK;
}


static int
cmd_uptime()
{
	say("uptime us=%" B_PRId64, system_time());
	system_info info;
	if (get_system_info(&info) == B_OK) {
		say("cpus=%" B_PRIu32 " pages_used=%" B_PRIu64 " pages_cached=%"
			B_PRIu64 " faults=%" B_PRIu32,
			info.cpu_count, info.used_pages, info.cached_pages,
			info.page_faults);
	}
	return 0;
}


static int
cmd_sysinfo(int count)
{
	if (count < 1)
		count = 1;
	uint32 before = faults();
	system_info info;
	bigtime_t start = system_time();
	for (int i = 0; i < count; i++)
		get_system_info(&info);
	bigtime_t took = system_time() - start;
	say("sysinfo n=%d us=%" B_PRId64 " ns_per=%" B_PRId64 " faults=%" B_PRIu32,
		count, took, count > 0 ? (took * 1000) / count : 0,
		faults() - before);
	return 0;
}


static int
cmd_getpid(int count)
{
	if (count < 1)
		count = 1;
	uint32 before = faults();
	bigtime_t start = system_time();
	for (int i = 0; i < count; i++)
		getpid();
	bigtime_t took = system_time() - start;
	say("getpid n=%d us=%" B_PRId64 " ns_per=%" B_PRId64 " faults=%" B_PRIu32,
		count, took, count > 0 ? (took * 1000) / count : 0,
		faults() - before);
	return 0;
}


static int
cmd_launch(const char* name, const char* signature, int argc, char** argv,
	bigtime_t timeoutUs, const char* fragment)
{
	if (access(argv[0], X_OK) != 0) {
		say("launch name=%s result=missing path=%s", name, argv[0]);
		return 1;
	}

	team_id existing = -1;
	bool wasRunning = team_of(signature, &existing);
	int32 windowsBefore = 0;
	if (wasRunning)
		windowsBefore = matching_windows(existing, fragment);

	uint32 before = faults();
	bigtime_t start = system_time();
	status_t status = spawn_exec(argc, argv);
	if (status != B_OK) {
		say("launch name=%s result=fork error=%s", name, strerror(status));
		return 1;
	}

	bigtime_t runningAt = 0;
	bigtime_t windowAt = 0;
	const char* result = "timeout";
	while (system_time() - start < timeoutUs) {
		team_id team;
		if (!team_of(signature, &team)) {
			snooze(2000);
			continue;
		}
		if (runningAt == 0)
			runningAt = system_time();
		if (matching_windows(team, fragment) > windowsBefore) {
			windowAt = system_time();
			result = "window";
			break;
		}
		snooze(2000);
	}

	say("launch name=%s result=%s us=%" B_PRId64 " run_us=%" B_PRId64
		" window_us=%" B_PRId64 " faults=%" B_PRIu32,
		name, result, system_time() - start,
		runningAt == 0 ? (bigtime_t)-1 : runningAt - start,
		windowAt == 0 ? (bigtime_t)-1 : windowAt - start,
		faults() - before);
	return strcmp(result, "window") == 0 ? 0 : 2;
}


static int
cmd_quit(const char* name, const char* signature)
{
	bigtime_t start = system_time();
	BMessenger messenger(signature);
	if (!messenger.IsValid()) {
		say("quit name=%s result=not-running us=0", name);
		return 0;
	}
	messenger.SendMessage(B_QUIT_REQUESTED);
	while (system_time() - start < 15000000) {
		team_id team;
		if (!team_of(signature, &team)) {
			say("quit name=%s result=gone us=%" B_PRId64, name,
				system_time() - start);
			return 0;
		}
		snooze(10000);
	}
	say("quit name=%s result=timeout us=%" B_PRId64, name,
		system_time() - start);
	return 2;
}


static int
cmd_mkfiles(const char* dir, int count, int bytes)
{
	if (count < 1 || bytes < 0)
		return 1;
	if (mkdir(dir, 0755) != 0 && errno != EEXIST) {
		say("mkfiles result=mkdir error=%s path=%s", strerror(errno), dir);
		return 1;
	}

	char* payload = (char*)malloc(bytes > 0 ? (size_t)bytes : 1);
	if (payload == NULL)
		return 1;
	memset(payload, 'x', bytes > 0 ? (size_t)bytes : 1);

	uint32 before = faults();
	bigtime_t start = system_time();
	int made = 0;
	for (int i = 0; i < count; i++) {
		char path[B_PATH_NAME_LENGTH];
		snprintf(path, sizeof(path), "%s/f%04d", dir, i);
		int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (fd < 0)
			break;
		if (bytes > 0) {
			ssize_t wrote = write(fd, payload, (size_t)bytes);
			if (wrote != bytes) {
				close(fd);
				break;
			}
		}
		fs_write_attr(fd, "BEOS:TYPE", B_MIME_STRING_TYPE, 0, kType,
			strlen(kType) + 1);
		close(fd);
		made++;
	}
	bigtime_t created = system_time() - start;

	int dfd = open(dir, O_RDONLY);
	bigtime_t syncStart = system_time();
	if (dfd >= 0) {
		fsync(dfd);
		close(dfd);
	}
	bigtime_t synced = system_time() - syncStart;
	free(payload);

	say("mkfiles path=%s count=%d bytes=%d us=%" B_PRId64 " fsync_us=%"
		B_PRId64 " faults=%" B_PRIu32,
		dir, made, bytes, created, synced, faults() - before);
	return made == count ? 0 : 1;
}


static int
cmd_walk(const char* dir)
{
	DIR* folder = opendir(dir);
	if (folder == NULL) {
		say("walk result=open error=%s path=%s", strerror(errno), dir);
		return 1;
	}

	uint32 before = faults();
	bigtime_t start = system_time();
	int count = 0;
	int typed = 0;
	struct dirent* ent;
	while ((ent = readdir(folder)) != NULL) {
		if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
			continue;
		char path[B_PATH_NAME_LENGTH];
		snprintf(path, sizeof(path), "%s/%s", dir, ent->d_name);
		struct stat st;
		if (stat(path, &st) != 0)
			continue;
		count++;
		int fd = open(path, O_RDONLY);
		if (fd < 0)
			continue;
		char type[64];
		ssize_t n = fs_read_attr(fd, "BEOS:TYPE", B_MIME_STRING_TYPE, 0,
			type, sizeof(type) - 1);
		if (n > 0)
			typed++;
		close(fd);
	}
	closedir(folder);
	say("walk path=%s count=%d typed=%d us=%" B_PRId64 " faults=%" B_PRIu32,
		dir, count, typed, system_time() - start, faults() - before);
	return 0;
}


static status_t
copy_range(int in, int out, off_t bytes, size_t bufferSize, off_t* _copied)
{
	uint8* buffer = (uint8*)malloc(bufferSize);
	if (buffer == NULL)
		return B_NO_MEMORY;

	off_t copied = 0;
	status_t status = B_OK;
	while (copied < bytes) {
		size_t chunk = bufferSize;
		if ((off_t)chunk > bytes - copied)
			chunk = (size_t)(bytes - copied);
		ssize_t got = read(in, buffer, chunk);
		if (got < 0) {
			status = errno;
			break;
		}
		if (got == 0)
			break;
		ssize_t wrote = 0;
		while (wrote < got) {
			ssize_t n = write(out, buffer + wrote, (size_t)(got - wrote));
			if (n < 0) {
				status = errno;
				break;
			}
			wrote += n;
		}
		if (status != B_OK)
			break;
		copied += got;
	}
	free(buffer);
	*_copied = copied;
	return status;
}


static int
cmd_copydir(const char* from, const char* to)
{
	if (mkdir(to, 0755) != 0 && errno != EEXIST) {
		say("copydir result=mkdir error=%s path=%s", strerror(errno), to);
		return 1;
	}
	DIR* folder = opendir(from);
	if (folder == NULL) {
		say("copydir result=open error=%s path=%s", strerror(errno), from);
		return 1;
	}

	uint32 before = faults();
	bigtime_t start = system_time();
	int count = 0;
	off_t bytes = 0;
	const size_t kBuffer = 64 * 1024;
	struct dirent* ent;
	status_t status = B_OK;
	while ((ent = readdir(folder)) != NULL) {
		if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0)
			continue;
		char src[B_PATH_NAME_LENGTH];
		char dst[B_PATH_NAME_LENGTH];
		snprintf(src, sizeof(src), "%s/%s", from, ent->d_name);
		snprintf(dst, sizeof(dst), "%s/%s", to, ent->d_name);
		int in = open(src, O_RDONLY);
		if (in < 0) {
			status = errno;
			break;
		}
		int out = open(dst, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		if (out < 0) {
			status = errno;
			close(in);
			break;
		}
		struct stat st;
		if (fstat(in, &st) != 0) {
			status = errno;
			close(in);
			close(out);
			break;
		}
		off_t copied = 0;
		status = copy_range(in, out, st.st_size, kBuffer, &copied);
		close(in);
		close(out);
		if (status != B_OK)
			break;
		count++;
		bytes += copied;
	}
	closedir(folder);
	bigtime_t copiedAt = system_time() - start;

	int dfd = open(to, O_RDONLY);
	bigtime_t syncStart = system_time();
	if (dfd >= 0) {
		fsync(dfd);
		close(dfd);
	}
	say("copydir from=%s to=%s files=%d bytes=%" B_PRIdOFF " us=%" B_PRId64
		" fsync_us=%" B_PRId64 " faults=%" B_PRIu32 " error=%s buf=65536",
		from, to, count, bytes, copiedAt, system_time() - syncStart,
		faults() - before, status == B_OK ? "ok" : strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
cmd_mkbig(const char* path, off_t bytes)
{
	struct statvfs st;
	if (bytes <= 0) {
		if (statvfs("/boot/home", &st) != 0) {
			say("mkbig result=statvfs error=%s", strerror(errno));
			return 1;
		}
		off_t avail = (off_t)st.f_bavail * (off_t)st.f_frsize;
		// Source and the copy both have to fit, plus a little free space.
		off_t room = avail / 2 - 64 * 1024 * 1024;
		if (room > 1024LL * 1024 * 1024)
			room = 1024LL * 1024 * 1024;
		bytes = room;
	}
	if (bytes < 1024 * 1024) {
		say("mkbig result=nospace bytes=%" B_PRIdOFF, bytes);
		return 1;
	}

	int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0) {
		say("mkbig result=open error=%s path=%s", strerror(errno), path);
		return 1;
	}

	const size_t kBuffer = 1024 * 1024;
	uint8* buffer = (uint8*)malloc(kBuffer);
	if (buffer == NULL) {
		close(fd);
		return 1;
	}
	memset(buffer, 0x5a, kBuffer);

	uint32 before = faults();
	bigtime_t start = system_time();
	off_t left = bytes;
	status_t status = B_OK;
	while (left > 0) {
		size_t chunk = kBuffer;
		if ((off_t)chunk > left)
			chunk = (size_t)left;
		ssize_t n = write(fd, buffer, chunk);
		if (n < 0) {
			status = errno;
			break;
		}
		left -= n;
	}
	bigtime_t wrote = system_time() - start;
	bigtime_t syncStart = system_time();
	if (fsync(fd) != 0 && status == B_OK)
		status = errno;
	close(fd);
	free(buffer);
	say("mkbig path=%s bytes=%" B_PRIdOFF " us=%" B_PRId64 " fsync_us=%"
		B_PRId64 " faults=%" B_PRIu32 " error=%s",
		path, bytes - left, wrote, system_time() - syncStart,
		faults() - before, status == B_OK ? "ok" : strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
cmd_copyfile(const char* from, const char* to, size_t bufferSize)
{
	int in = open(from, O_RDONLY);
	if (in < 0) {
		say("copyfile result=open error=%s path=%s", strerror(errno), from);
		return 1;
	}
	struct stat st;
	if (fstat(in, &st) != 0) {
		close(in);
		say("copyfile result=stat error=%s", strerror(errno));
		return 1;
	}
	int out = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (out < 0) {
		close(in);
		say("copyfile result=create error=%s path=%s", strerror(errno), to);
		return 1;
	}
	if (bufferSize < 4096)
		bufferSize = 4096;

	uint32 before = faults();
	bigtime_t start = system_time();
	off_t copied = 0;
	status_t status = copy_range(in, out, st.st_size, bufferSize, &copied);
	bigtime_t took = system_time() - start;
	bigtime_t syncStart = system_time();
	if (fsync(out) != 0 && status == B_OK)
		status = errno;
	close(in);
	close(out);
	say("copyfile from=%s to=%s bytes=%" B_PRIdOFF " buf=%" B_PRIuSIZE
		" us=%" B_PRId64 " fsync_us=%" B_PRId64 " faults=%" B_PRIu32
		" error=%s",
		from, to, copied, bufferSize, took, system_time() - syncStart,
		faults() - before, status == B_OK ? "ok" : strerror(status));
	return status == B_OK ? 0 : 1;
}


static int
cmd_space(const char* path)
{
	struct statvfs st;
	if (statvfs(path, &st) != 0) {
		say("space path=%s error=%s", path, strerror(errno));
		return 1;
	}
	off_t avail = (off_t)st.f_bavail * (off_t)st.f_frsize;
	say("space path=%s avail=%" B_PRIdOFF, path, avail);
	return 0;
}


static int
cmd_volumes()
{
	int32 cookie = 0;
	dev_t dev;
	while ((dev = next_dev(&cookie)) >= 0) {
		fs_info info;
		if (fs_stat_dev(dev, &info) != B_OK)
			continue;
		say("volume name=%s dev=%s fs=%s free_blocks=%" B_PRIdOFF,
			info.volume_name, info.device_name, info.fsh_name,
			info.free_blocks);
	}
	return 0;
}


static void
usage()
{
	fprintf(stderr,
		"usage: speed2 uptime\n"
		"       speed2 getpid <count>\n"
		"       speed2 sysinfo <count>\n"
		"       speed2 launch <name> <signature> <timeout-ms> <fragment>"
		" <exe> [args...]\n"
		"       speed2 quit <name> <signature>\n"
		"       speed2 mkfiles <dir> <count> <bytes>\n"
		"       speed2 walk <dir>\n"
		"       speed2 copydir <from> <to>\n"
		"       speed2 mkbig <path> <bytes>\n"
		"       speed2 copyfile <from> <to> <buf>\n"
		"       speed2 space <path>\n"
		"       speed2 volumes\n");
}


int
main(int argc, char** argv)
{
	BApplication app("application/x-vnd.R5OS-speed2");
	if (argc < 2) {
		usage();
		return 1;
	}
	const char* cmd = argv[1];
	if (strcmp(cmd, "uptime") == 0)
		return cmd_uptime();
	if (strcmp(cmd, "getpid") == 0)
		return cmd_getpid(argc > 2 ? atoi(argv[2]) : 100000);
	if (strcmp(cmd, "sysinfo") == 0)
		return cmd_sysinfo(argc > 2 ? atoi(argv[2]) : 100000);
	if (strcmp(cmd, "launch") == 0) {
		if (argc < 7) {
			usage();
			return 1;
		}
		bigtime_t timeout = atoll(argv[4]) * 1000;
		return cmd_launch(argv[2], argv[3], argc - 6, argv + 6, timeout,
			argv[5]);
	}
	if (strcmp(cmd, "quit") == 0) {
		if (argc < 4) {
			usage();
			return 1;
		}
		return cmd_quit(argv[2], argv[3]);
	}
	if (strcmp(cmd, "mkfiles") == 0) {
		if (argc < 5) {
			usage();
			return 1;
		}
		return cmd_mkfiles(argv[2], atoi(argv[3]), atoi(argv[4]));
	}
	if (strcmp(cmd, "walk") == 0 && argc >= 3)
		return cmd_walk(argv[2]);
	if (strcmp(cmd, "copydir") == 0 && argc >= 4)
		return cmd_copydir(argv[2], argv[3]);
	if (strcmp(cmd, "mkbig") == 0 && argc >= 4)
		return cmd_mkbig(argv[2], atoll(argv[3]));
	if (strcmp(cmd, "copyfile") == 0 && argc >= 5)
		return cmd_copyfile(argv[2], argv[3], (size_t)atoll(argv[4]));
	if (strcmp(cmd, "space") == 0 && argc >= 3)
		return cmd_space(argv[2]);
	if (strcmp(cmd, "volumes") == 0)
		return cmd_volumes();
	usage();
	return 1;
}
