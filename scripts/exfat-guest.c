/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Guest steps for the exFAT mount test. The shell mounts the card, this
 * program does the file operations, and each line goes to /dev/dprintf
 * so the host can read it on the serial port.
 */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include <OS.h>


static void
say(const char* text)
{
	int fd = open("/dev/dprintf", O_WRONLY);
	if (fd < 0)
		return;
	write(fd, text, strlen(text));
	write(fd, "\n", 1);
	close(fd);
}


static void
step(const char* name, int ok)
{
	char line[128];
	if (ok)
		snprintf(line, sizeof(line), "exfat: %s ok", name);
	else
		snprintf(line, sizeof(line), "exfat: %s fail %d", name, errno);
	say(line);
}


static int
write_all(int fd, const void* buffer, size_t length)
{
	const char* bytes = (const char*)buffer;
	size_t done = 0;
	while (done < length) {
		ssize_t wrote = write(fd, bytes + done, length - done);
		if (wrote < 0)
			return -1;
		if (wrote == 0)
			return -1;
		done += (size_t)wrote;
	}
	return 0;
}


/* Steps that count only after an unmount and a new mount: "prepare" runs
   before that, "verify" after it, and removes the files again. */

enum {
	kMapSize	= 1024 * 1024,
	kMapAt		= 100000,
	kWriteAt	= 700000,
	kGapEnd		= 1024 * 1024 + 5,
	kNoCache	= 200000,
	kRaceSize	= 256 * 1024,
	kRaceRounds	= 60,
	kPartSize	= 12 * 1024 * 1024,
	kPartSync	= 8 * 1024 * 1024,
	kPartRounds	= 4
};


static char
pattern(size_t at)
{
	return (char)('a' + (at * 7 + at / 4096) % 26);
}


/* 0 when name has size bytes: want at from, zeros before and after it. A NULL
   want is pattern(). */
static int
compare(const char* name, size_t size, size_t from, const char* want,
	size_t length)
{
	char* bytes = (char*)malloc(size + 1);
	int fd = open(name, O_RDONLY);
	int result = -1;
	size_t at = 0;
	if (bytes != NULL && fd >= 0) {
		ssize_t got;
		while (at <= size && (got = read(fd, bytes + at, size + 1 - at)) > 0)
			at += (size_t)got;
	}
	if (bytes != NULL && fd >= 0 && at == size) {
		result = 0;
		for (size_t i = 0; i < size; i++) {
			char expected = 0;
			if (i >= from && i < from + length)
				expected = want != NULL ? want[i - from] : pattern(i);
			if (bytes[i] != expected)
				result = -1;
		}
	}
	if (fd >= 0)
		close(fd);
	free(bytes);
	return result;
}


/* One thread cuts a file and writes it again, another one syncs it all the
   time: a page that was on its way to the card when the file was cut must not
   go over what was written after that. Old data is in capitals. */

static volatile int sRaceDone;


static void*
race_sync(void* data)
{
	int fd = *(int*)data;
	long failed = 0;
	for (int i = 0; !sRaceDone; i++) {
		if (fsync(fd) != 0)
			failed++;
		if (i % 16 == 15)
			sync();
	}
	return (void*)failed;
}


static int
race(void)
{
	char* before = (char*)malloc(kRaceSize);
	char* after = (char*)malloc(kRaceSize);
	int fd = open("race.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	int grown = open("racegrown.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	int ok = before != NULL && after != NULL && fd >= 0 && grown >= 0;
	pthread_t threads[2];
	int started = 0;
	if (ok) {
		for (size_t i = 0; i < kRaceSize; i++) {
			after[i] = pattern(i);
			before[i] = (char)(after[i] - 'a' + 'A');
		}
		sRaceDone = 0;
		if (pthread_create(&threads[0], NULL, race_sync, &fd) == 0)
			started++;
		if (started == 1
			&& pthread_create(&threads[1], NULL, race_sync, &grown) == 0)
			started++;
		ok = started == 2;
	}
	for (int i = 0; ok && i < kRaceRounds; i++) {
		ok = pwrite(fd, before, kRaceSize, 0) == kRaceSize
			&& pwrite(grown, before, kRaceSize, 0) == kRaceSize;
		usleep((i % 7) * 3000);
		ok = ok && ftruncate(fd, 0) == 0 && ftruncate(grown, 0) == 0
			&& pwrite(fd, after, kRaceSize, 0) == kRaceSize
			&& ftruncate(grown, kRaceSize) == 0;
	}
	sRaceDone = 1;
	for (int i = 0; i < started; i++) {
		void* failed;
		ok = pthread_join(threads[i], &failed) == 0 && failed == NULL && ok;
	}
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	if (grown >= 0)
		ok = close(grown) == 0 && ok;
	free(before);
	free(after);
	return ok;
}


/* One page near the end of an empty file, written through mmap(): the gap
   before it is zeroed 1 MiB at a time, by the page writer or by whoever waits
   for the page. What is tested is what happens to the page between two parts:
   the page writer has to sleep after that, and whoever waits has to end. */

static bigtime_t
page_writer_time(void)
{
	bigtime_t time = 0;
	int32 cookie = 0;
	thread_info info;
	while (get_next_thread_info(B_SYSTEM_TEAM, &cookie, &info) == B_OK) {
		if (strncmp(info.name, "page writer", 11) == 0)
			time += info.kernel_time;
	}
	return time;
}


/* 1 when the page writers do nothing for a second. */
static int
page_writers_rest(const char* name)
{
	char line[128];
	usleep(200000);
	bigtime_t before = page_writer_time();
	usleep(1000000);
	bigtime_t used = page_writer_time() - before;
	snprintf(line, sizeof(line), "exfat: %s page writers used %d us", name,
		(int)used);
	say(line);
	return before > 0 && used < 200000;
}


/* The new file with its page, and the page writer awake when wake is set. */
static int
open_part(const char* name, size_t size, int wake)
{
	int fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0644);
	int ok = fd >= 0 && ftruncate(fd, size) == 0;
	off_t at = size - 2 * B_PAGE_SIZE;
	for (int i = 0; ok && i < 1 + wake; i++) {
		char* map = (char*)mmap(NULL, B_PAGE_SIZE, PROT_READ | PROT_WRITE,
			MAP_SHARED, fd, at);
		ok = map != (char*)MAP_FAILED;
		if (!ok)
			break;
		/* The page is in the queue of the page writer after the munmap(). */
		if (i == 0) {
			for (int j = 0; j < B_PAGE_SIZE; j++)
				map[j] = pattern(at + j);
		} else
			ok = msync(map, B_PAGE_SIZE, MS_ASYNC) == 0;
		ok = munmap(map, B_PAGE_SIZE) == 0 && ok;
	}
	if (!ok && fd >= 0) {
		close(fd);
		fd = -1;
	}
	return fd;
}


enum { kPartFsync, kPartCut, kPartUnlink };


static int
part(const char* name, int what)
{
	int ok = 1;
	for (int i = 0; ok && i < kPartRounds; i++) {
		int fd = open_part("part.bin", kPartSize, 1);
		if (fd < 0)
			return 0;
		/* at another place in the work of the page writer each time */
		usleep(i * 4000);
		if (what == kPartCut)
			ok = ftruncate(fd, 0) == 0;
		else if (what == kPartUnlink)
			ok = unlink("part.bin") == 0;
		ok = fsync(fd) == 0 && ok;
		ok = close(fd) == 0 && ok;
		if (what == kPartFsync) {
			ok = ok && compare("part.bin", kPartSize,
				kPartSize - 2 * B_PAGE_SIZE, NULL, B_PAGE_SIZE) == 0;
		}
		ok = page_writers_rest(name) && ok;
		if (what != kPartUnlink)
			ok = unlink("part.bin") == 0 && ok;
	}
	return ok;
}


static int
part_close(void)
{
	char line[128];
	int fd = open_part("part.bin", kPartSize, 1);
	if (fd < 0)
		return 0;
	bigtime_t started = system_time();
	int ok = close(fd) == 0;
	bigtime_t used = system_time() - started;
	snprintf(line, sizeof(line), "exfat: part-close took %d us", (int)used);
	say(line);
	sync();
	ok = ok && used < 5000000 && compare("part.bin", kPartSize,
		kPartSize - 2 * B_PAGE_SIZE, NULL, B_PAGE_SIZE) == 0;
	ok = page_writers_rest("part-close") && ok;
	return unlink("part.bin") == 0 && ok;
}


/* The page writer has the page when msync() is called; the last file stays for
   the check after the remount. */
static int
part_msync(void)
{
	int ok = 1;
	for (int i = 0; ok && i < kPartRounds; i++) {
		int fd = open_part("partsync.bin", kPartSync, 1);
		if (fd < 0)
			return 0;
		usleep(i * 2000);
		void* map = mmap(NULL, B_PAGE_SIZE, PROT_READ | PROT_WRITE,
			MAP_SHARED, fd, kPartSync - 2 * B_PAGE_SIZE);
		ok = map != MAP_FAILED;
		if (ok) {
			ok = msync(map, B_PAGE_SIZE, MS_SYNC) == 0;
			munmap(map, B_PAGE_SIZE);
		}
		ok = close(fd) == 0 && ok;
	}
	return ok;
}


static int
prepare(void)
{
	/* A fresh card has zeros everywhere, and then a part that was never
	   cleared looks right. So the free clusters get other data first. */
	int ok = 0;
	int random = open("/dev/urandom", O_RDONLY);
	int fd = open("noise.bin", O_WRONLY | O_CREAT | O_TRUNC, 0644);
	char* block = (char*)malloc(65536);
	int blocks = 0;
	if (random >= 0 && fd >= 0 && block != NULL) {
		while (read(random, block, 65536) == 65536
			&& write_all(fd, block, 65536) == 0)
			blocks++;
		ok = blocks >= 64 && errno == ENOSPC;
	}
	free(block);
	if (random >= 0)
		close(random);
	if (fd >= 0)
		ok = fsync(fd) == 0 && close(fd) == 0 && ok;
	ok = unlink("noise.bin") == 0 && ok;
	sync();
	step("noise", ok);

	fd = open("gap.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && pwrite(fd, "Z", 1, kGapEnd) == 1;
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	step("gap-write", ok);

	fd = open("map.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && ftruncate(fd, kMapSize) == 0;
	char* map = ok ? (char*)mmap(NULL, kMapSize, PROT_READ | PROT_WRITE,
		MAP_SHARED, fd, 0) : (char*)MAP_FAILED;
	ok = map != (char*)MAP_FAILED;
	if (ok) {
		for (size_t i = 0; i < kMapSize; i++)
			map[i] = pattern(i);
		ok = msync(map, kMapSize, MS_SYNC) == 0;
		munmap(map, kMapSize);
	}
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	step("mmap", ok);

	fd = open("mapwrite.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && ftruncate(fd, kMapSize) == 0;
	map = ok ? (char*)mmap(NULL, kMapSize, PROT_READ | PROT_WRITE, MAP_SHARED,
		fd, 0) : (char*)MAP_FAILED;
	ok = map != (char*)MAP_FAILED;
	if (ok) {
		memcpy(map + kMapAt, "mapped", 6);
		ok = pwrite(fd, "written", 7, kWriteAt) == 7
			&& memcmp(map + kMapAt, "mapped", 6) == 0
			&& memcmp(map + kWriteAt, "written", 7) == 0;
		munmap(map, kMapSize);
	}
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	step("mmap-write", ok);

	/* Goes around the file cache, straight from this memory, and from an
	   address and to a length that are not whole sectors. */
	char* bytes = (char*)malloc(kNoCache + 1);
	char* back = (char*)malloc(kNoCache + 1);
	fd = open("nocache.bin", O_RDWR | O_CREAT | O_TRUNC | O_NOCACHE, 0644);
	ok = fd >= 0 && bytes != NULL && back != NULL;
	if (ok) {
		for (size_t i = 0; i < kNoCache; i++)
			bytes[i + 1] = pattern(i);
		ok = pwrite(fd, bytes + 1, 777, 0) == 777
			&& pwrite(fd, bytes + 1 + 777, kNoCache - 777, 777)
				== kNoCache - 777
			&& pread(fd, back + 1, kNoCache, 0) == kNoCache
			&& memcmp(back + 1, bytes + 1, kNoCache) == 0;
	}
	free(bytes);
	free(back);
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	step("nocache", ok);

	/* Someone who does not own the card, and is not an administrator. */
	fd = open("rights.txt", O_WRONLY | O_CREAT | O_TRUNC, 0444);
	ok = fd >= 0 && write_all(fd, "rights", 6) == 0;
	if (fd >= 0)
		ok = close(fd) == 0 && ok;
	step("rights-create", ok);
	pid_t child = fork();
	if (child == 0) {
		if (setgid(12345) != 0 || setuid(12345) != 0)
			_exit(1);
		if (truncate("rights.txt", 0) == 0)
			_exit(2);
		if (chmod("rights.txt", 0644) == 0)
			_exit(3);
		if (open("rights.txt", O_WRONLY) >= 0)
			_exit(4);
		fd = open("person.txt", O_WRONLY | O_CREAT | O_TRUNC, 0444);
		if (fd < 0 || write_all(fd, "person", 6) != 0 || close(fd) != 0)
			_exit(5);
		_exit(0);
	}
	int status = 0;
	ok = child > 0 && waitpid(child, &status, 0) == child;
	errno = WIFEXITED(status) ? WEXITSTATUS(status) : 99;
	step("rights", ok && status == 0);

	step("race", race());

	step("part-msync", part_msync());
	step("part-fsync", part("part-fsync", kPartFsync));
	step("part-cut", part("part-cut", kPartCut));
	step("part-unlink", part("part-unlink", kPartUnlink));
	step("part-close", part_close());
	return 0;
}


static int sSwapFailed = 0;
static volatile int sSwapDone = 0;


static void*
swap_write(void* data)
{
	int fd = *(int*)data;
	char block[40000];
	memset(block, 'R', sizeof(block));
	while (!sSwapDone && !sSwapFailed) {
		if (ftruncate(fd, 100) != 0
			|| pwrite(fd, block, sizeof(block), 0) != (ssize_t)sizeof(block)
			|| fsync(fd) != 0) {
			sSwapFailed = errno != 0 ? errno : -1;
		}
	}
	return NULL;
}


//!	Another thread writes to a file, and cuts it, while it gets other names.
static int
rename_race(void)
{
	int fd = open("swap.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (fd < 0)
		return 0;
	pthread_t thread;
	int ok = pthread_create(&thread, NULL, swap_write, &fd) == 0;
	const int started = ok;
	for (int i = 0; ok && i < 500; i++) {
		ok = rename("swap.bin", "SWAP.BIN") == 0
			&& rename("SWAP.BIN", "swapped.bin") == 0
			&& rename("swapped.bin", "swap.bin") == 0;
	}
	sSwapDone = 1;
	if (started)
		pthread_join(thread, NULL);
	if (sSwapFailed != 0)
		errno = sSwapFailed;
	ok = ok && sSwapFailed == 0;
	char back[40000];
	ok = ok && pread(fd, back, sizeof(back), 0) == (ssize_t)sizeof(back);
	for (size_t i = 0; ok && i < sizeof(back); i++)
		ok = back[i] == 'R';
	close(fd);
	return ok;
}


//!	Files go one folder up, more than fit into one cluster there.
static int
move_up(void)
{
	const int kFiles = 1500;
	char from[64];
	char to[64];
	int ok = mkdir("Up", 0755) == 0 && mkdir("Up/Down", 0755) == 0;
	for (int i = 0; ok && i < kFiles; i++) {
		snprintf(from, sizeof(from), "Up/Down/file%d", i);
		int fd = open(from, O_WRONLY | O_CREAT | O_TRUNC, 0644);
		ok = fd >= 0;
		if (fd >= 0)
			close(fd);
	}
	for (int i = 0; ok && i < kFiles; i++) {
		snprintf(from, sizeof(from), "Up/Down/file%d", i);
		snprintf(to, sizeof(to), "Up/file%d", i);
		ok = rename(from, to) == 0;
	}
	struct stat stat;
	for (int i = 0; ok && i < kFiles; i++) {
		snprintf(to, sizeof(to), "Up/file%d", i);
		ok = lstat(to, &stat) == 0;
	}
	return ok;
}


static void*
move_back(void* data)
{
	(void)data;
	for (long i = 0; i < 500; i++) {
		if (rename("Two/y/b", "Two/x/b") != 0
			|| rename("Two/x/b", "Two/y/b") != 0)
			return (void*)1;
	}
	return NULL;
}


//!	Two threads move folders between the same two folders. The host gives up
//!	when they wait for each other.
static int
two_renames(void)
{
	int ok = mkdir("Two", 0755) == 0 && mkdir("Two/x", 0755) == 0
		&& mkdir("Two/y", 0755) == 0 && mkdir("Two/x/a", 0755) == 0
		&& mkdir("Two/y/b", 0755) == 0;
	pthread_t thread;
	if (!ok || pthread_create(&thread, NULL, move_back, NULL) != 0)
		return 0;
	for (int i = 0; ok && i < 500; i++) {
		ok = rename("Two/x/a", "Two/y/a") == 0
			&& rename("Two/y/a", "Two/x/a") == 0;
	}
	void* failed = NULL;
	pthread_join(thread, &failed);
	return ok && failed == NULL && access("Two/x/a", F_OK) == 0
		&& access("Two/y/b", F_OK) == 0;
}


static int
verify(void)
{
	step("gap-remount", compare("gap.bin", kGapEnd + 1, kGapEnd, "Z", 1) == 0);
	step("mmap-remount", compare("map.bin", kMapSize, 0, NULL, kMapSize) == 0);

	int ok = 0;
	char* bytes = (char*)calloc(1, kMapSize);
	if (bytes != NULL) {
		memcpy(bytes + kMapAt, "mapped", 6);
		memcpy(bytes + kWriteAt, "written", 7);
		ok = compare("mapwrite.bin", kMapSize, 0, bytes, kMapSize) == 0;
		free(bytes);
	}
	step("mmap-write-remount", ok);
	step("nocache-remount",
		compare("nocache.bin", kNoCache, 0, NULL, kNoCache) == 0);
	step("rights-remount", compare("rights.txt", 6, 0, "rights", 6) == 0
		&& compare("person.txt", 6, 0, "person", 6) == 0);

	step("race-remount", compare("race.bin", kRaceSize, 0, NULL, kRaceSize)
		== 0);
	step("race-grown-remount", compare("racegrown.bin", kRaceSize, 0, NULL, 0)
		== 0);

	step("part-msync-remount", compare("partsync.bin", kPartSync,
		kPartSync - 2 * B_PAGE_SIZE, NULL, B_PAGE_SIZE) == 0);

	const char* const kFiles[] = { "gap.bin", "map.bin", "mapwrite.bin",
		"nocache.bin", "rights.txt", "person.txt",
		"race.bin", "racegrown.bin", "partsync.bin" };
	for (size_t i = 0; i < sizeof(kFiles) / sizeof(kFiles[0]); i++)
		unlink(kFiles[i]);
	return 0;
}


int
main(int argc, char** argv)
{
	if (argc < 2) {
		say("exfat: usage fail");
		return 1;
	}
	if (chdir(argv[1]) != 0) {
		step("chdir", 0);
		return 1;
	}
	if (argc > 2)
		return strcmp(argv[2], "prepare") == 0 ? prepare() : verify();

	char hello[32];
	memset(hello, 0, sizeof(hello));
	struct stat helloStat;
	int fd = open("hello.txt", O_RDONLY);
	ssize_t got = fd < 0 ? -1 : read(fd, hello, sizeof(hello) - 1);
	if (fd >= 0)
		close(fd);
	step("read", stat("hello.txt", &helloStat) == 0 && helloStat.st_size == 12
		&& got == 12 && memcmp(hello, "hello exfat\n", 12) == 0);

	/* Seeded folder CritSec contains alpha.txt, an entry set with an unknown
	   0xC2 critical secondary ("bad"), and omega.txt. List it through the
	   real driver (readdir) and open both normal files by name. */
	{
		int sawAlpha = 0;
		int sawOmega = 0;
		int sawBad = 0;
		int dirOk = 0;
		DIR* dir = opendir("CritSec");
		if (dir != NULL) {
			errno = 0;
			struct dirent* ent;
			while ((ent = readdir(dir)) != NULL) {
				if (strcmp(ent->d_name, "alpha.txt") == 0)
					sawAlpha = 1;
				else if (strcmp(ent->d_name, "omega.txt") == 0)
					sawOmega = 1;
				else if (strcmp(ent->d_name, "bad") == 0)
					sawBad = 1;
			}
			if (errno == 0)
				dirOk = 1;
			closedir(dir);
		}
		char bufA[16];
		char bufO[16];
		memset(bufA, 0, sizeof(bufA));
		memset(bufO, 0, sizeof(bufO));
		int fdA = open("CritSec/alpha.txt", O_RDONLY);
		ssize_t gotA = fdA < 0 ? -1 : read(fdA, bufA, sizeof(bufA) - 1);
		if (fdA >= 0)
			close(fdA);
		int fdO = open("CritSec/omega.txt", O_RDONLY);
		ssize_t gotO = fdO < 0 ? -1 : read(fdO, bufO, sizeof(bufO) - 1);
		if (fdO >= 0)
			close(fdO);
		step("crit-secondary", dirOk && sawAlpha && sawOmega && !sawBad
			&& gotA == 6 && memcmp(bufA, "alpha\n", 6) == 0
			&& gotO == 6 && memcmp(bufO, "omega\n", 6) == 0);
	}

	char odd[1000];
	memset(odd, 'a', sizeof(odd));
	fd = open("odd.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	int ok = fd >= 0 && write_all(fd, odd, sizeof(odd)) == 0;
	if (ok)
		ok = write_all(fd, odd, 1000) == 0;
	if (ok && lseek(fd, 0, SEEK_SET) == 0) {
		char back[64];
		ok = read(fd, back, sizeof(back)) == (ssize_t)sizeof(back)
			&& back[0] == 'a';
	}
	if (fd >= 0)
		close(fd);
	step("write", ok);

	struct stat st;
	ok = stat("odd.bin", &st) == 0 && st.st_size == 2000;
	step("append", ok);
	fd = open("odd.bin", O_RDWR);
	ok = fd >= 0 && ftruncate(fd, 1500) == 0;
	if (fd >= 0)
		close(fd);
	ok = ok && stat("odd.bin", &st) == 0 && st.st_size == 1500;
	step("truncate", ok);

	ok = rename("odd.bin", "even.bin") == 0 && access("even.bin", F_OK) == 0;
	step("rename", ok);

	ok = mkdir("Album", 0755) == 0;
	fd = ok ? open("Album/note.txt", O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;
	ok = fd >= 0 && write_all(fd, "note", 4) == 0;
	if (fd >= 0)
		close(fd);
	ok = ok && rename("Album/note.txt", "Album/NOTE.TXT") == 0;
	fd = ok ? open("Album/NOTE.TXT", O_RDONLY) : -1;
	char note[8];
	got = fd < 0 ? -1 : read(fd, note, sizeof(note));
	if (fd >= 0)
		close(fd);
	step("case", ok && got == 4 && memcmp(note, "note", 4) == 0);

	fd = open("keep.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && write_all(fd, "K", 1) == 0;
	if (fd >= 0)
		close(fd);
	fd = open("drop.txt", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = ok && fd >= 0 && write_all(fd, "D", 1) == 0;
	if (fd >= 0)
		close(fd);
	ok = ok && rename("keep.txt", "drop.txt") == 0;
	fd = ok ? open("drop.txt", O_RDONLY) : -1;
	char mark = 0;
	got = fd < 0 ? -1 : read(fd, &mark, 1);
	if (fd >= 0)
		close(fd);
	step("rename-over", ok && got == 1 && mark == 'K');

	ok = mkdir("Empty", 0755) == 0 && mkdir("Has", 0755) == 0;
	fd = ok ? open("Has/inside.txt", O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;
	ok = fd >= 0 && write_all(fd, "in", 2) == 0;
	if (fd >= 0)
		close(fd);
	errno = 0;
	int replaced = rename("Empty", "Has");
	step("dir-full", replaced == -1 && errno == ENOTEMPTY);
	fd = open("Has/inside.txt", O_RDONLY);
	step("dir-child", fd >= 0);
	if (fd >= 0)
		close(fd);
	ok = rename("Has", "Empty") == 0 && access("Empty/inside.txt", F_OK) == 0;
	step("dir-empty", ok);

	ok = mkdir("Packed", 0755) == 0;
	struct stat dirStat;
	memset(&dirStat, 0, sizeof(dirStat));
	if (ok && stat("Packed", &dirStat) != 0)
		ok = 0;
	off_t length = dirStat.st_size;
	int growths = 0;
	int fit = 0;
	int made = 0;
	for (; ok && made < 4000 && growths < 2; made++) {
		char name[64];
		snprintf(name, sizeof(name), "Packed/p%04d", made);
		fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) {
			ok = 0;
			break;
		}
		close(fd);
		if (stat("Packed", &dirStat) == 0 && dirStat.st_size != length) {
			if (growths == 0)
				fit = made;
			growths++;
			length = dirStat.st_size;
		}
	}
	for (int extra = 0; ok && extra < fit - 1; extra++) {
		char name[64];
		snprintf(name, sizeof(name), "Packed/q%04d", extra);
		fd = open(name, O_RDWR | O_CREAT | O_TRUNC, 0644);
		if (fd < 0) {
			ok = 0;
			break;
		}
		close(fd);
	}
	struct stat packedBefore;
	memset(&packedBefore, 0, sizeof(packedBefore));
	char longName[64];
	memset(longName, 'n', 48);
	longName[48] = '\0';
	memcpy(longName, "Packed/", 7);
	ok = ok && growths >= 1 && stat("Packed", &packedBefore) == 0
		&& rename("Packed/p0000", longName) == 0;
	struct stat packedAfter;
	memset(&packedAfter, 0, sizeof(packedAfter));
	fd = ok ? open(longName, O_RDONLY) : -1;
	if (stat("Packed", &packedAfter) == 0) {
		char line[96];
		snprintf(line, sizeof(line), "exfat: full-dir size %lld %lld",
			(long long)packedBefore.st_size, (long long)packedAfter.st_size);
		say(line);
	}
	step("full-dir", ok && fd >= 0
		&& packedAfter.st_size > packedBefore.st_size);
	if (fd >= 0)
		close(fd);
	fd = ok ? open("Packed/p0001", O_RDONLY) : -1;
	step("full-neighbor", fd >= 0);
	if (fd >= 0)
		close(fd);

	fd = open("held", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && write_all(fd, "old", 3) == 0;
	pid_t child = ok ? fork() : -1;
	if (child == 0) {
		sleep(2);
		ssize_t wrote = write(fd, "Z", 1);
		step("held-write", wrote == 1);
		_exit(wrote == 1 ? 0 : 1);
	}
	if (child > 0)
		sleep(1);
	ok = ok && child > 0 && unlink("held") == 0;
	int fresh = open("held", O_RDWR | O_CREAT | O_EXCL, 0644);
	ok = ok && fresh >= 0 && write_all(fresh, "new", 3) == 0;
	if (fresh >= 0)
		close(fresh);
	int childStatus = 1;
	if (child > 0)
		waitpid(child, &childStatus, 0);
	if (fd >= 0)
		close(fd);
	fd = open("held", O_RDONLY);
	char held[8];
	got = fd < 0 ? -1 : read(fd, held, sizeof(held));
	if (fd >= 0)
		close(fd);
	step("held", ok && childStatus == 0 && got == 3
		&& memcmp(held, "new", 3) == 0);

	ok = mkdir("Gone", 0755) == 0 && rmdir("Gone") == 0;
	step("rmdir", ok);

	ok = mkdir("Other", 0755) == 0;
	fd = ok ? open("cross.txt", O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;
	ok = ok && fd >= 0 && write_all(fd, "XY", 2) == 0;
	if (fd >= 0)
		close(fd);
	ok = ok && rename("cross.txt", "Other/cross.txt") == 0;
	fd = ok ? open("Other/cross.txt", O_RDONLY) : -1;
	char cross[4];
	got = fd < 0 ? -1 : read(fd, cross, sizeof(cross));
	if (fd >= 0)
		close(fd);
	step("cross", ok && got == 2 && memcmp(cross, "XY", 2) == 0);

	fd = open("log.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	char head[1000];
	char tail[1000];
	memset(head, 'A', sizeof(head));
	memset(tail, 'B', sizeof(tail));
	ok = fd >= 0 && write_all(fd, head, sizeof(head)) == 0;
	child = ok ? fork() : -1;
	if (child == 0) {
		sleep(1);
		ssize_t wrote = write(fd, tail, sizeof(tail));
		_exit(wrote == (ssize_t)sizeof(tail) ? 0 : 1);
	}
	if (child > 0)
		usleep(200000);
	ok = ok && child > 0 && rename("log.bin", "saved.bin") == 0;
	childStatus = 1;
	if (child > 0)
		waitpid(child, &childStatus, 0);
	char both[2000];
	got = -1;
	if (ok && fd >= 0 && lseek(fd, 0, SEEK_SET) == 0)
		got = read(fd, both, sizeof(both));
	if (fd >= 0)
		close(fd);
	ok = ok && childStatus == 0 && got == (ssize_t)sizeof(both)
		&& memcmp(both, head, sizeof(head)) == 0
		&& memcmp(both + sizeof(head), tail, sizeof(tail)) == 0;
	step("open-rename", ok);

	char* used = (char*)malloc(65536);
	ok = used != NULL;
	if (ok)
		memset(used, 'Z', 65536);
	fd = ok ? open("old.bin", O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;
	ok = ok && fd >= 0 && write_all(fd, used, 65536) == 0;
	if (fd >= 0)
		close(fd);
	ok = ok && unlink("old.bin") == 0;
	fd = ok ? open("pre.bin", O_RDWR | O_CREAT | O_TRUNC, 0644) : -1;
	ok = ok && fd >= 0 && ftruncate(fd, 65536) == 0
		&& ftruncate(fd, 32768) == 0;
	if (fd >= 0)
		close(fd);
	fd = ok ? open("pre.bin", O_RDONLY) : -1;
	char* trimmed = (char*)malloc(32768);
	if (trimmed != NULL)
		memset(trimmed, 1, 32768);
	got = fd < 0 || trimmed == NULL ? -1 : read(fd, trimmed, 32768);
	if (fd >= 0)
		close(fd);
	ok = ok && trimmed != NULL && got == 32768;
	for (int i = 0; ok && i < 32768; i++) {
		if (trimmed[i] != 0)
			ok = 0;
	}
	free(used);
	free(trimmed);
	step("prealloc", ok);

	say("exfat: fill start");
	int holes = 0;
	for (; holes < 3000; holes++) {
		char name[64];
		snprintf(name, sizeof(name), "hole%04d", holes);
		fd = open(name, O_RDWR | O_CREAT | O_EXCL, 0644);
		if (fd < 0)
			break;
		char byte = 'h';
		if (write(fd, &byte, 1) != 1) {
			close(fd);
			unlink(name);
			break;
		}
		close(fd);
		if (holes > 0 && holes % 400 == 0) {
			char line[64];
			snprintf(line, sizeof(line), "exfat: fill %d", holes);
			say(line);
		}
	}
	int dropped = 0;
	for (int i = 1; i < holes; i += 2) {
		char name[64];
		snprintf(name, sizeof(name), "hole%04d", i);
		if (unlink(name) == 0)
			dropped++;
	}
	char* block = (char*)malloc(32768);
	char* back = (char*)malloc(32768);
	if (block != NULL)
		memset(block, 'F', 32768);
	fd = open("frag.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && dropped > 0 && block != NULL && back != NULL;
	for (int n = 0; ok && n < 3; n++)
		ok = write_all(fd, block, 32768) == 0;
	if (ok && lseek(fd, 0, SEEK_SET) == 0) {
		for (int n = 0; ok && n < 3; n++) {
			ok = read(fd, back, 32768) == 32768
				&& memcmp(back, block, 32768) == 0;
		}
	}
	if (fd >= 0)
		close(fd);
	free(block);
	free(back);
	step("fragment", ok);

	/* cp and tar make a read-only file with open(O_CREAT | O_WRONLY, 0444)
	   and then write it through that descriptor. */
	{
		struct stat roStat;
		char roBack[8];
		memset(roBack, 0, sizeof(roBack));
		fd = open("ro.txt", O_CREAT | O_WRONLY | O_TRUNC, 0444);
		ok = fd >= 0 && write_all(fd, "ro ok", 5) == 0;
		if (fd >= 0)
			close(fd);
		ok = ok && stat("ro.txt", &roStat) == 0 && roStat.st_size == 5
			&& (roStat.st_mode & S_IWUSR) == 0;
		fd = ok ? open("ro.txt", O_RDONLY) : -1;
		ok = ok && fd >= 0 && read(fd, roBack, sizeof(roBack)) == 5
			&& memcmp(roBack, "ro ok", 5) == 0;
		if (fd >= 0)
			close(fd);
		step("ro-create", ok);
	}

	/* Custom has the read-only attribute, as Windows sets it on a folder it
	   has customised; the folder stays writable. Not only for root, who can
	   write anywhere: a person makes the file. The host looks at the attribute
	   afterwards (exfat_host pull). */
	{
		struct stat customStat;
		ok = stat("Custom", &customStat) == 0 && S_ISDIR(customStat.st_mode)
			&& (customStat.st_mode & S_IWUSR) != 0;
		pid_t person = ok ? fork() : -1;
		if (person == 0) {
			if (setgid(12345) != 0 || setuid(12345) != 0)
				_exit(1);
			fd = open("Custom/inside.txt", O_CREAT | O_WRONLY | O_TRUNC, 0644);
			if (fd < 0 || write_all(fd, "in", 2) != 0 || close(fd) != 0)
				_exit(2);
			_exit(0);
		}
		int personStatus = 1;
		ok = ok && person > 0 && waitpid(person, &personStatus, 0) == person
			&& personStatus == 0;
		ok = ok && chmod("Custom", 0755) == 0
			&& rename("Custom", "Customised") == 0
			&& rename("Customised", "Custom") == 0;
		step("ro-folder", ok);
	}

	step("rename-race", rename_race());
	step("move-up", move_up());
	step("two-renames", two_renames());

	/* A write past the end leaves a gap that must read back as zeros. */
	{
		const off_t gapEnd = 1024 * 1024 + 5;
		char* zeros = (char*)malloc(65536);
		fd = open("sparse.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
		ok = zeros != NULL && fd >= 0 && pwrite(fd, "Z", 1, gapEnd) == 1;
		struct stat sparseStat;
		ok = ok && fstat(fd, &sparseStat) == 0
			&& sparseStat.st_size == gapEnd + 1;
		for (off_t at = 0; ok && at < gapEnd;) {
			size_t want = gapEnd - at > 65536 ? 65536 : (size_t)(gapEnd - at);
			ssize_t chunk = pread(fd, zeros, want, at);
			if (chunk <= 0) {
				ok = 0;
				break;
			}
			for (ssize_t i = 0; i < chunk; i++) {
				if (zeros[i] != 0) {
					ok = 0;
					break;
				}
			}
			at += chunk;
		}
		char last = 0;
		ok = ok && pread(fd, &last, 1, gapEnd) == 1 && last == 'Z';
		if (fd >= 0)
			close(fd);
		free(zeros);
		step("sparse", ok);
	}

	char pull[4196];
	memset(pull, 'P', sizeof(pull));
	fd = open("pull.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	ok = fd >= 0 && write_all(fd, pull, sizeof(pull)) == 0;
	if (fd >= 0)
		close(fd);
	step("pull-close", ok);

	fd = open("sync.bin", O_RDWR | O_CREAT | O_TRUNC, 0644);
	char oldByte[1000];
	char newByte[1000];
	memset(oldByte, 'S', sizeof(oldByte));
	memset(newByte, 'T', sizeof(newByte));
	ok = fd >= 0 && write_all(fd, oldByte, sizeof(oldByte)) == 0;
	if (fd >= 0)
		close(fd);
	fd = ok ? open("sync.bin", O_RDWR) : -1;
	ok = ok && fd >= 0 && write_all(fd, newByte, sizeof(newByte)) == 0
		&& fsync(fd) == 0;
	step("fsync", ok);
	// Nothing is written after this. The host stops on the line, while
	// sync.bin stays open, so a later close or page write is not the flush.
	say("exfat: pull");
	if (access("/boot/home/users/user/exfat-unmount", F_OK) == 0)
		return ok ? 0 : 1;
	for (;;)
		sleep(60);
	return 0;
}
