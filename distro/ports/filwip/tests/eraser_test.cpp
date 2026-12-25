/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip erases files. This checks what it leaves alone.
 */


#include <dirent.h>
#include <errno.h>
#include <stddef.h>

static int sFailReaddirAfter = -1;
	// how many names readdir() gives before it fails; -1 is never


static struct dirent*
test_readdir(DIR* directory)
{
	if (sFailReaddirAfter == 0) {
		errno = EIO;
		return NULL;
	}
	if (sFailReaddirAfter > 0)
		sFailReaddirAfter--;
	return readdir(directory);
}


#define readdir test_readdir
#include "Eraser.cpp"
	// one file, as scripts/quality/host-tests.py builds its tests
#undef readdir

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <unistd.h>

#include <fstream>


#define CHECK(condition) \
	do { \
		if (!(condition)) { \
			fprintf(stderr, "%s:%d: %s\n", __FILE__, __LINE__, #condition); \
			exit(1); \
		} \
	} while (false)


static std::atomic<bool> sStop(false);


class QueryEraser : public Eraser {
public:
	QueryEraser()
		:
		Eraser(getuid(), sStop)
	{
	}

protected:
	virtual int Accept(int, const char* name, bool& accepted)
	{
		accepted = name[0] == 'q';
		return name[0] == '?' ? EACCES : 0;
	}
};


class StopAfterTwo : public Eraser {
public:
	StopAfterTwo()
		:
		Eraser(getuid(), sStop)
	{
	}

protected:
	virtual void Progress(const Result& result)
	{
		if (result.files == 2)
			sStop = true;
	}
};


static void
write_file(const std::string& path, int size)
{
	std::ofstream(path) << std::string(size, 'x');
}


static bool
exists(const std::string& path)
{
	struct stat info;
	return lstat(path.c_str(), &info) == 0;
}


static dev_t
device_of(const std::string& path)
{
	struct stat info;
	CHECK(stat(path.c_str(), &info) == 0);
	return info.st_dev;
}


// Another disk: only what is below real folders on the disk itself.
static void
test_below(const std::string& root)
{
	const std::string disk = root + "/disk";
	const std::string trash = disk + "/home/trash";
	const std::string away = root + "/away";
	mkdir(disk.c_str(), 0700);
	mkdir((disk + "/home").c_str(), 0700);
	mkdir(trash.c_str(), 0700);
	mkdir((trash + "/a").c_str(), 0700);
	write_file(trash + "/a/one", 10);
	mkdir(away.c_str(), 0700);
	mkdir((away + "/trash").c_str(), 0700);
	write_file(away + "/trash/precious", 5);

	const dev_t device = device_of(disk);
	Eraser eraser(getuid(), sStop);
	Eraser::Result result = eraser.CountBelow(disk.c_str(), trash.c_str(),
		device);
	CHECK(result.files == 1 && result.folders == 1 && result.bytes == 10
		&& result.failed == 0);

	// The disk is another person's: not one file is counted or erased.
	Eraser other(getuid() + 1, sStop);
	result = other.CountBelow(disk.c_str(), trash.c_str(), device);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM);
	CHECK(other.EraseBelow(disk.c_str(), trash.c_str(), device).files == 0);
	CHECK(exists(trash + "/a/one"));

	// Another disk at that place than the one that was asked for.
	result = eraser.EraseBelow(disk.c_str(), trash.c_str(), device + 1);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM);
	CHECK(exists(trash + "/a/one"));
	// A step that is on another disk than the top.
	if (device_of("/") != device_of("/proc")) {
		result = eraser.CountBelow("/", "/proc/self", device_of("/"));
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EPERM);
	}

	// Not below the top, or out of it again.
	CHECK(eraser.EraseBelow(disk.c_str(), (away + "/trash").c_str(),
		device).failed == 1);
	CHECK(eraser.EraseBelow((root + "/dis").c_str(), trash.c_str(),
		device).failed == 1);
	CHECK(eraser.EraseBelow(disk.c_str(),
		(disk + "/../away/trash").c_str(), device).failed == 1);

	// Links in the place of the trash, of the folder above it and of the top.
	CHECK(rename(trash.c_str(), (disk + "/home/kept").c_str()) == 0);
	CHECK(symlink((away + "/trash").c_str(), trash.c_str()) == 0);
	result = eraser.EraseBelow(disk.c_str(), trash.c_str(), device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(rename((disk + "/home").c_str(), (disk + "/old").c_str()) == 0);
	CHECK(symlink(away.c_str(), (disk + "/home").c_str()) == 0);
	result = eraser.EraseBelow(disk.c_str(), trash.c_str(), device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(symlink(root.c_str(), (root + "/top").c_str()) == 0);
	result = eraser.EraseBelow((root + "/top").c_str(),
		(root + "/top/away/trash").c_str(), device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(exists(away + "/trash/precious"));

	// Without a trash there is nothing to do, and no mistake.
	CHECK(unlink((disk + "/home").c_str()) == 0);
	result = eraser.EraseBelow(disk.c_str(), trash.c_str(), device);
	CHECK(result.files == 0 && result.failed == 0);

	CHECK(rename((disk + "/old").c_str(), (disk + "/home").c_str()) == 0);
	CHECK(unlink(trash.c_str()) == 0);
	CHECK(rename((disk + "/home/kept").c_str(), trash.c_str()) == 0);
	result = eraser.EraseBelow(disk.c_str(), trash.c_str(), device);
	CHECK(result.files == 1 && result.folders == 1 && result.failed == 0);
	CHECK(exists(trash) && !exists(trash + "/a"));

	CHECK(eraser.Erase(disk.c_str(), Eraser::kFolder).failed == 0);
	CHECK(eraser.Erase(away.c_str(), Eraser::kFolder).failed == 0);
	CHECK(unlink((root + "/top").c_str()) == 0);
	CHECK(rmdir(disk.c_str()) == 0 && rmdir(away.c_str()) == 0);
}


// What cannot be read is never "empty".
static void
test_unreadable(const std::string& root)
{
	const std::string folder = root + "/folder";
	mkdir(folder.c_str(), 0700);
	write_file(folder + "/one", 1);
	write_file(folder + "/two", 1);
	Eraser eraser(getuid(), sStop);
	Eraser::Result result;

	if (getuid() != 0) {
		chmod(folder.c_str(), 0);
		result = eraser.Count(folder.c_str(), Eraser::kFolder);
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EACCES && result.firstFailed == folder);
		result = eraser.CountBelow(root.c_str(), folder.c_str(),
			device_of(root));
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EACCES);
		chmod(folder.c_str(), 0700);
	}

	// The list of names stops with an error at the first name, and halfway.
	sFailReaddirAfter = 0;
	result = eraser.Count(folder.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EIO);
	sFailReaddirAfter = 3;
	result = eraser.Count(folder.c_str(), Eraser::kFolder);
	CHECK(result.files >= 1 && result.failed == 1);
	sFailReaddirAfter = -1;
	result = eraser.Count(folder.c_str(), Eraser::kFolder);
	CHECK(result.files == 2 && result.failed == 0);

	// A file that may be one of those asked for, but cannot be opened.
	write_file(folder + "/?", 1);
	QueryEraser queries;
	result = queries.Erase(folder.c_str(), Eraser::kFolderFiles);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EACCES && exists(folder + "/?"));

	CHECK(eraser.Erase(folder.c_str(), Eraser::kFolder).files == 3);
	CHECK(rmdir(folder.c_str()) == 0);
}


// Folders with nothing in them are something to erase too.
static void
test_empty_folders(const std::string& root)
{
	const std::string folder = root + "/folder";
	mkdir(folder.c_str(), 0700);
	Eraser eraser(getuid(), sStop);
	Eraser::Result result = eraser.Count(folder.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 0);
	mkdir((folder + "/a").c_str(), 0700);
	mkdir((folder + "/a/b").c_str(), 0700);
	mkdir((folder + "/c").c_str(), 0700);
	result = eraser.Count(folder.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 3 && result.failed == 0);
	CHECK(exists(folder + "/a/b"));
	result = eraser.Erase(folder.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 3 && result.failed == 0);
	CHECK(exists(folder) && !exists(folder + "/a") && !exists(folder + "/c"));
	CHECK(rmdir(folder.c_str()) == 0);
}


int
main()
{
	char pattern[] = "/tmp/eraser-test-XXXXXX";
	CHECK(mkdtemp(pattern) != NULL);
	const std::string root(pattern);
	test_below(root);
	test_unreadable(root);
	test_empty_folders(root);

	const std::string trash = root + "/trash";
	const std::string keep = root + "/keep";
	mkdir(trash.c_str(), 0700);
	mkdir(keep.c_str(), 0700);
	mkdir((trash + "/a").c_str(), 0700);
	mkdir((trash + "/a/b").c_str(), 0700);
	mkdir((trash + "/empty").c_str(), 0700);
	write_file(trash + "/one", 10);
	write_file(trash + "/.hidden", 1);
	write_file(trash + "/a/two", 20);
	write_file(trash + "/a/b/three", 30);
	write_file(keep + "/precious", 5);
	// links to a folder, to a file, to nothing and to itself
	CHECK(symlink(keep.c_str(), (trash + "/link").c_str()) == 0);
	CHECK(symlink((keep + "/precious").c_str(),
		(trash + "/a/file link").c_str()) == 0);
	CHECK(symlink("/nowhere", (trash + "/broken").c_str()) == 0);
	CHECK(symlink("../trash", (trash + "/circle").c_str()) == 0);

	Eraser eraser(getuid(), sStop);

	// Counting changes nothing.
	Eraser::Result result = eraser.Count(trash.c_str(), Eraser::kFolder);
	CHECK(result.files == 8 && result.folders == 3 && result.bytes == 61
		&& result.failed == 0);
	CHECK(eraser.Count(trash.c_str(), Eraser::kFolder).files == 8);

	// Another person's files are left, and reported.
	Eraser other(getuid() + 1, sStop);
	result = other.Erase(trash.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM && result.firstFailed == trash);
	CHECK(exists(trash + "/one"));

	// A folder that is a link is not used.
	CHECK(symlink(keep.c_str(), (root + "/fake").c_str()) == 0);
	result = eraser.Erase((root + "/fake").c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(symlink((keep + "/precious").c_str(),
		(root + "/fake file").c_str()) == 0);
	result = eraser.Erase((root + "/fake file").c_str(), Eraser::kFile);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(exists(keep + "/precious") && exists(root + "/fake file"));
	// A folder where a file is expected, and the other way round.
	CHECK(eraser.Erase(keep.c_str(), Eraser::kFile).failed == 1);
	CHECK(eraser.Erase((keep + "/precious").c_str(),
		Eraser::kFolder).failed == 1);

	// What cannot be erased is counted, the rest goes.
	if (getuid() != 0) {
		chmod((trash + "/a/b").c_str(), 0500);
		result = eraser.Erase(trash.c_str(), Eraser::kFolder);
		CHECK(result.files == 7 && result.bytes == 31
			&& result.failed == 1);
		CHECK(result.firstFailed == trash + "/a/b/three");
		CHECK(exists(trash + "/a/b/three") && !exists(trash + "/one")
			&& !exists(trash + "/empty"));
		chmod((trash + "/a/b").c_str(), 0700);
	}
	result = eraser.Erase(trash.c_str(), Eraser::kFolder);
	CHECK(result.failed == 0);
	CHECK(exists(trash) && !exists(trash + "/a"));
	CHECK(exists(keep + "/precious"));

	// Nothing there: nothing to do, and no mistake.
	result = eraser.Erase((root + "/gone").c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 0);
	result = eraser.Erase((root + "/gone/file").c_str(), Eraser::kFile);
	CHECK(result.files == 0 && result.failed == 0);

	// Only the files that are asked for, and no folder below.
	mkdir((trash + "/quiet").c_str(), 0700);
	write_file(trash + "/quiet/q", 1);
	write_file(trash + "/q1", 1);
	write_file(trash + "/note", 1);
	QueryEraser queries;
	result = queries.Erase(trash.c_str(), Eraser::kFolderFiles);
	CHECK(result.files == 1 && result.failed == 0);
	CHECK(exists(trash + "/note") && exists(trash + "/quiet/q")
		&& !exists(trash + "/q1"));

	// Stop leaves the rest.
	write_file(trash + "/x", 1);
	StopAfterTwo stopping;
	result = stopping.Erase(trash.c_str(), Eraser::kFolder);
	CHECK(result.files == 2 && result.failed == 0);
	CHECK(sStop);
	sStop = false;
	CHECK(eraser.Count(trash.c_str(), Eraser::kFolder).files == 1);

	CHECK(eraser.Erase((keep + "/precious").c_str(), Eraser::kFile).bytes
		== 5);
	CHECK(eraser.Erase(root.c_str(), Eraser::kFolder).failed == 0);
	CHECK(rmdir(root.c_str()) == 0);
	puts("eraser_test: ok");
	return 0;
}
