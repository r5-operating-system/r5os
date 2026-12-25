/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip erases files. This checks what it leaves alone.
 */


#include "Eraser.cpp"
	// one file, as scripts/quality/host-tests.py builds its tests

#include <errno.h>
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
	virtual bool Accept(int, const char* name)
	{
		return name[0] == 'q';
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


int
main()
{
	char pattern[] = "/tmp/eraser-test-XXXXXX";
	CHECK(mkdtemp(pattern) != NULL);
	const std::string root(pattern);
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
	CHECK(result.files == 8 && result.bytes == 61 && result.failed == 0);
	CHECK(eraser.Count(trash.c_str(), Eraser::kFolder).files == 8);

	// Another person's files are left, and reported.
	Eraser other(getuid() + 1, sStop);
	result = other.Erase(trash.c_str(), Eraser::kFolder);
	CHECK(result.files == 0 && result.failed == 1
		&& result.firstError == EPERM && result.firstFailed == trash);
	CHECK(exists(trash + "/one"));
	// A disk without owners.
	CHECK(other.Count(trash.c_str(), Eraser::kFolder, true).files == 8);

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
