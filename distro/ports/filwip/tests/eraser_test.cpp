/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip erases files. This checks what it leaves alone.
 */


#include <dirent.h>
#include <errno.h>
#include <stddef.h>
#include <sys/stat.h>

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


// What fstatat() and fstat() say about one file or folder, as if it changed
// or belonged to somebody else.
static ino_t sOddInode = 0;
static int sOddOwner = 0;
static int sOddDevice = 0;
static int sOddNumber = 0;
static bool sOddWhenOpen = false;
	// only fstat(): it was replaced between looking and opening


static void
make_odd(struct stat* info, bool isOpen)
{
	if (sOddInode == 0 || info->st_ino != sOddInode || isOpen != sOddWhenOpen)
		return;
	info->st_uid += sOddOwner;
	info->st_dev += sOddDevice;
	info->st_ino += sOddNumber;
}


static int
test_fstatat(int folder, const char* name, struct stat* info, int flags)
{
	const int result = fstatat(folder, name, info, flags);
	if (result == 0)
		make_odd(info, false);
	return result;
}


static int
test_fstat(int file, struct stat* info)
{
	const int result = fstat(file, info);
	if (result == 0)
		make_odd(info, true);
	return result;
}


#define fstat test_fstat
#define fstatat test_fstatat
#define readdir test_readdir
#include "Eraser.cpp"
	// one file, as scripts/quality/host-tests.py builds its tests
#undef readdir
#undef fstatat
#undef fstat

#include <stdio.h>
#include <stdlib.h>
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


// Counting first is part of erasing; these are for one call.
static Eraser::Result
count(Eraser& eraser, const std::string& path, Eraser::Kind kind)
{
	Eraser::Place place(path, kind);
	return eraser.Count(place);
}


static Eraser::Result
count_and_erase(Eraser& eraser, const std::string& path, Eraser::Kind kind)
{
	Eraser::Place place(path, kind);
	const Eraser::Result counted = eraser.Count(place);
	const Eraser::Result erased = eraser.Erase(place);
	return place.counted ? erased : counted;
}


static Eraser::Place
place_below(const std::string& top, const std::string& path, dev_t device)
{
	Eraser::Place place(path, Eraser::kFolder);
	place.top = top;
	place.device = device;
	return place;
}


static Eraser::Result
count_below(Eraser& eraser, const std::string& top, const std::string& path,
	dev_t device)
{
	Eraser::Place place(place_below(top, path, device));
	return eraser.Count(place);
}


// As if it was all right when it was counted.
static Eraser::Result
erase_below(Eraser& eraser, const std::string& top, const std::string& path,
	dev_t device)
{
	Eraser::Place place(place_below(top, path, device));
	eraser.Count(place);
	place.counted = true;
	return eraser.Erase(place);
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
	Eraser::Result result = count_below(eraser, disk, trash,
		device);
	CHECK(result.files == 1 && result.folders == 1 && result.bytes == 10
		&& result.failed == 0);

	// The disk is another person's: not one file is counted or erased.
	Eraser other(getuid() + 1, sStop);
	result = count_below(other, disk, trash, device);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM);
	CHECK(erase_below(other, disk, trash, device).files == 0);
	CHECK(exists(trash + "/a/one"));

	// Another disk at that place than the one that was asked for.
	result = erase_below(eraser, disk, trash, device + 1);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM);
	CHECK(exists(trash + "/a/one"));
	// A step that is on another disk than the top.
	if (device_of("/") != device_of("/proc")) {
		result = count_below(eraser, "/", "/proc/self", device_of("/"));
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EPERM);
	}

	// Not below the top, or out of it again.
	CHECK(erase_below(eraser, disk, (away + "/trash"),
		device).failed == 1);
	CHECK(erase_below(eraser, (root + "/dis"), trash,
		device).failed == 1);
	CHECK(erase_below(eraser, disk, disk + "/../away/trash",
		device).failed == 1);

	// Links in the place of the trash, of the folder above it and of the top.
	CHECK(rename(trash.c_str(), (disk + "/home/kept").c_str()) == 0);
	CHECK(symlink((away + "/trash").c_str(), trash.c_str()) == 0);
	result = erase_below(eraser, disk, trash, device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(rename((disk + "/home").c_str(), (disk + "/old").c_str()) == 0);
	CHECK(symlink(away.c_str(), (disk + "/home").c_str()) == 0);
	result = erase_below(eraser, disk, trash, device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(symlink(root.c_str(), (root + "/top").c_str()) == 0);
	result = erase_below(eraser, (root + "/top"),
		root + "/top/away/trash", device);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(exists(away + "/trash/precious"));

	// Without a trash there is nothing to do, and no mistake.
	CHECK(unlink((disk + "/home").c_str()) == 0);
	result = erase_below(eraser, disk, trash, device);
	CHECK(result.files == 0 && result.failed == 0);

	CHECK(rename((disk + "/old").c_str(), (disk + "/home").c_str()) == 0);
	CHECK(unlink(trash.c_str()) == 0);
	CHECK(rename((disk + "/home/kept").c_str(), trash.c_str()) == 0);
	result = erase_below(eraser, disk, trash, device);
	CHECK(result.files == 1 && result.folders == 1 && result.failed == 0);
	CHECK(exists(trash) && !exists(trash + "/a"));

	CHECK(count_and_erase(eraser, disk, Eraser::kFolder).failed == 0);
	CHECK(count_and_erase(eraser, away, Eraser::kFolder).failed == 0);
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
		result = count(eraser, folder, Eraser::kFolder);
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EACCES && result.firstFailed == folder);
		result = count_below(eraser, root, folder,
			device_of(root));
		CHECK(result.files == 0 && result.failed == 1
			&& result.firstError == EACCES);
		chmod(folder.c_str(), 0700);
	}

	// The list of names stops with an error at the first name, and halfway.
	sFailReaddirAfter = 0;
	result = count(eraser, folder, Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EIO);
	sFailReaddirAfter = 3;
	result = count(eraser, folder, Eraser::kFolder);
	CHECK(result.files >= 1 && result.failed == 1);
	sFailReaddirAfter = -1;
	result = count(eraser, folder, Eraser::kFolder);
	CHECK(result.files == 2 && result.failed == 0);

	// A file that may be one of those asked for, but cannot be opened.
	write_file(folder + "/?", 1);
	QueryEraser queries;
	result = count_and_erase(queries, folder, Eraser::kFolderFiles);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EACCES && exists(folder + "/?"));

	CHECK(count_and_erase(eraser, folder, Eraser::kFolder).files == 3);
	CHECK(rmdir(folder.c_str()) == 0);
}


// Folders with nothing in them are something to erase too.
static void
test_empty_folders(const std::string& root)
{
	const std::string folder = root + "/folder";
	mkdir(folder.c_str(), 0700);
	Eraser eraser(getuid(), sStop);
	Eraser::Result result = count(eraser, folder, Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 0);
	mkdir((folder + "/a").c_str(), 0700);
	mkdir((folder + "/a/b").c_str(), 0700);
	mkdir((folder + "/c").c_str(), 0700);
	result = count(eraser, folder, Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 3 && result.failed == 0);
	CHECK(exists(folder + "/a/b"));
	result = count_and_erase(eraser, folder, Eraser::kFolder);
	CHECK(result.files == 0 && result.folders == 3 && result.failed == 0);
	CHECK(exists(folder) && !exists(folder + "/a") && !exists(folder + "/c"));
	CHECK(rmdir(folder.c_str()) == 0);
}


// What came after the question was asked is not part of the answer.
static void
test_only_counted(const std::string& root)
{
	const std::string folder = root + "/folder";
	mkdir(folder.c_str(), 0700);
	mkdir((folder + "/a").c_str(), 0700);
	write_file(folder + "/one", 1);
	write_file(folder + "/two", 1);
	Eraser eraser(getuid(), sStop);

	Eraser::Place place(folder, Eraser::kFolder);
	Eraser::Result result = eraser.Erase(place);
	CHECK(result.files == 0 && exists(folder + "/one"));
	result = eraser.Count(place);
	CHECK(result.files == 2 && result.folders == 1);

	// a new file, a new folder, and another file with the name of an old one
	write_file(folder + "/new", 1);
	mkdir((folder + "/later").c_str(), 0700);
	write_file(folder + "/later/precious", 1);
	write_file(folder + "/other", 1);
	CHECK(rename((folder + "/other").c_str(), (folder + "/two").c_str())
		== 0);
	result = eraser.Erase(place);
	CHECK(result.files == 1 && result.folders == 1 && result.failed == 0);
	CHECK(!exists(folder + "/one") && !exists(folder + "/a"));
	CHECK(exists(folder + "/new") && exists(folder + "/two")
		&& exists(folder + "/later/precious"));

	// A place that was not there, a file and a folder.
	Eraser::Place file(folder + "/file", Eraser::kFile);
	Eraser::Place inner(folder + "/inner", Eraser::kFolder);
	CHECK(eraser.Count(file).failed == 0 && eraser.Count(inner).failed == 0);
	write_file(folder + "/file", 1);
	mkdir((folder + "/inner").c_str(), 0700);
	write_file(folder + "/inner/x", 1);
	CHECK(eraser.Erase(file).files == 0 && eraser.Erase(inner).files == 0);
	CHECK(exists(folder + "/file") && exists(folder + "/inner/x"));

	CHECK(count_and_erase(eraser, folder, Eraser::kFolder).failed == 0);
	CHECK(rmdir(folder.c_str()) == 0);
}


// CleanLooper asks for 448 open files; the walk needs one for each level.
static void
test_deep_folders(const std::string& root)
{
	const std::string folder = root + "/folder";
	const int kLevels = 400;
	std::string path(folder);
	mkdir(path.c_str(), 0700);
	for (int i = 0; i < kLevels; i++) {
		path += "/d";
		CHECK(mkdir(path.c_str(), 0700) == 0);
	}
	write_file(path + "/one", 1);
	Eraser eraser(getuid(), sStop);
	const Eraser::Result result = count_and_erase(eraser, folder,
		Eraser::kFolder);
	CHECK(result.files == 1 && result.folders == kLevels
		&& result.failed == 0);
	CHECK(!exists(folder + "/d") && rmdir(folder.c_str()) == 0);
}


static void
check_odd(Eraser& eraser, const std::string& folder, const std::string& odd,
	bool whenOpen, int owner, int device, int number)
{
	Eraser::Place place(folder, Eraser::kFolder);
	CHECK(eraser.Count(place).failed == 0);

	struct stat info;
	CHECK(stat(odd.c_str(), &info) == 0);
	sOddInode = info.st_ino;
	sOddWhenOpen = whenOpen;
	sOddOwner = owner;
	sOddDevice = device;
	sOddNumber = number;
	const Eraser::Result counted = count(eraser, folder, Eraser::kFolder);
	const Eraser::Result erased = eraser.Erase(place);
	sOddInode = 0;

	CHECK(counted.failed == 1 && counted.firstError == EPERM
		&& counted.firstFailed == odd);
	CHECK(erased.failed == 1 && erased.firstError == EPERM
		&& erased.firstFailed == odd);
	CHECK(exists(odd));
}


// One entry that belongs to somebody else, is another disk, or is replaced by
// another folder between looking and opening.
static void
test_odd_entries(const std::string& root)
{
	const std::string folder = root + "/folder";
	const std::string inner = folder + "/deep/inner";
	Eraser eraser(getuid(), sStop);
	for (int test = 0; test < 6; test++) {
		mkdir(folder.c_str(), 0700);
		mkdir((folder + "/deep").c_str(), 0700);
		mkdir(inner.c_str(), 0700);
		write_file(folder + "/deep/file", 1);
		write_file(inner + "/precious", 1);
		switch (test) {
			case 0:
				check_odd(eraser, folder, folder + "/deep/file", false,
					1, 0, 0);
				break;
			case 1:
				check_odd(eraser, folder, folder + "/deep/file", false,
					0, 1, 0);
				break;
			case 2:
				check_odd(eraser, folder, inner, false, 1, 0, 0);
				break;
			case 3:
				check_odd(eraser, folder, inner, false, 0, 1, 0);
				break;
			case 4:
				check_odd(eraser, folder, inner, true, 0, 1, 0);
				break;
			case 5:
				check_odd(eraser, folder, inner, true, 0, 0, 1);
				break;
		}
		CHECK(test < 2 || exists(inner + "/precious"));
		CHECK(count_and_erase(eraser, folder, Eraser::kFolder).failed == 0);
		CHECK(rmdir(folder.c_str()) == 0);
	}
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
	test_only_counted(root);
	test_odd_entries(root);
	test_deep_folders(root);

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
	Eraser::Result result = count(eraser, trash, Eraser::kFolder);
	CHECK(result.files == 8 && result.folders == 3 && result.bytes == 61
		&& result.failed == 0);
	CHECK(count(eraser, trash, Eraser::kFolder).files == 8);

	// Another person's files are left, and reported.
	Eraser other(getuid() + 1, sStop);
	result = count_and_erase(other, trash, Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM && result.firstFailed == trash);
	CHECK(exists(trash + "/one"));

	result = count(other, keep + "/precious", Eraser::kFile);
	CHECK(result.files == 0 && result.failed == 1);
	Eraser::Place one(keep + "/precious", Eraser::kFile);
	CHECK(eraser.Count(one).files == 1);
	CHECK(other.Erase(one).failed == 1 && exists(keep + "/precious"));

	// A folder that is a link is not used.
	CHECK(symlink(keep.c_str(), (root + "/fake").c_str()) == 0);
	result = count_and_erase(eraser, (root + "/fake"), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(symlink((keep + "/precious").c_str(),
		(root + "/fake file").c_str()) == 0);
	result = count_and_erase(eraser, (root + "/fake file"), Eraser::kFile);
	CHECK(result.files == 0 && result.failed == 1);
	CHECK(exists(keep + "/precious") && exists(root + "/fake file"));
	// A folder where a file is expected, and the other way round.
	CHECK(count_and_erase(eraser, keep, Eraser::kFile).failed == 1);
	CHECK(count_and_erase(eraser, (keep + "/precious"),
		Eraser::kFolder).failed == 1);

	// What cannot be erased is counted, the rest goes.
	if (getuid() != 0) {
		chmod((trash + "/a/b").c_str(), 0500);
		result = count_and_erase(eraser, trash, Eraser::kFolder);
		CHECK(result.files == 7 && result.bytes == 31
			&& result.failed == 1);
		CHECK(result.firstFailed == trash + "/a/b/three");
		CHECK(exists(trash + "/a/b/three") && !exists(trash + "/one")
			&& !exists(trash + "/empty"));
		chmod((trash + "/a/b").c_str(), 0700);
	}
	result = count_and_erase(eraser, trash, Eraser::kFolder);
	CHECK(result.failed == 0);
	CHECK(exists(trash) && !exists(trash + "/a"));
	CHECK(exists(keep + "/precious"));

	// Nothing there: nothing to do, and no mistake.
	result = count_and_erase(eraser, (root + "/gone"), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 0);
	result = count_and_erase(eraser, (root + "/gone/file"), Eraser::kFile);
	CHECK(result.files == 0 && result.failed == 0);

	// Only the files that are asked for, and no folder below.
	mkdir((trash + "/quiet").c_str(), 0700);
	write_file(trash + "/quiet/q", 1);
	write_file(trash + "/q1", 1);
	write_file(trash + "/note", 1);
	QueryEraser queries;
	result = count_and_erase(queries, trash, Eraser::kFolderFiles);
	CHECK(result.files == 1 && result.failed == 0);
	CHECK(exists(trash + "/note") && exists(trash + "/quiet/q")
		&& !exists(trash + "/q1"));

	// Stop leaves the rest.
	write_file(trash + "/x", 1);
	StopAfterTwo stopping;
	Eraser::Place halfway(trash, Eraser::kFolder);
	eraser.Count(halfway);
	result = stopping.Erase(halfway);
	CHECK(result.files == 2 && result.failed == 0);
	CHECK(sStop);
	sStop = false;
	CHECK(count(eraser, trash, Eraser::kFolder).files == 1);

	CHECK(count_and_erase(eraser, (keep + "/precious"), Eraser::kFile).bytes
		== 5);
	CHECK(count_and_erase(eraser, root, Eraser::kFolder).failed == 0);
	CHECK(rmdir(root.c_str()) == 0);
	puts("eraser_test: ok");
	return 0;
}
