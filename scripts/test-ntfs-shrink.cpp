// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// install_ntfs_shrink() with a made-up ntfsresize: the partition is held from
// before the first look at its size until the program that writes has ended.
// The made-up program is a script that tries to get the hold itself, as a mount
// would. The hold in the kernel is tested in R5, by installer-check --hold.

#include "ShrinkHost.h"

#include <signal.h>
#include <stdio.h>
#include <sys/stat.h>
#include <sys/wait.h>

#include "../distro/rest/src/apps/installer/NtfsResize.cpp"


HostDisk gDisk;

static const off_t kSize = 50LL << 30;
static int sChecks = 0;

#define CHECK(x) \
	do { \
		sChecks++; \
		if (!(x)) { \
			printf("FAIL line %d: %s\n", __LINE__, #x); \
			exit(1); \
		} \
	} while (0)


static const char* kProgram =
	"#!/bin/sh\n"
	"cd \"$(dirname \"$0\")\"\n"
	"if flock -n partition true; then state=free; else state=held; fi\n"
	"[ -e writing ] && state=\"$state marked\"\n"
	"case \"$*\" in\n"
	"--info*) echo \"info $state\" >> calls; echo 'Minsize (in MB): 1000';;\n"
	"--no-action*) echo \"dry $state\" >> calls\n"
	"	[ -e replace ] && cp partition other && mv other partition\n"
	"	[ -e dry-fails ] && exit 1\n"
	"	echo 'The read-only test run ended successfully.';;\n"
	"--size*) read answer; echo \"write $state $answer\" >> calls\n"
	"	[ -e refuses ] && exit 1\n"
	"	[ -e killed ] && kill -9 $$\n"
	"	echo 'Schedule chkdsk for NTFS consistency check at Windows boot'\n"
	"	[ -e write-fails ] && exit 1\n"
	"	if [ -e slow ]; then touch started\n"
	"		while [ ! -e go ]; do sleep 0.05; done; fi\n"
	// as the real one, which prints while it writes
	"	for i in 1 2 3 4 5; do echo \"$i.00 percent completed\"; done\n"
	"	echo written >> calls\n"
	// a copy of the hold that is closed later than the program ends
	"	if [ -e late ]; then sleep 5 > /dev/null 2>&1 < /dev/null & fi\n"
	"	echo \"Successfully resized NTFS on device '$3'\";;\n"
	"esac\n";


static std::string
in_folder(const char* name)
{
	return gDisk.folder + "/" + name;
}


static void
write_file(const char* name, const char* text)
{
	FILE* file = fopen(in_folder(name).c_str(), "w");
	CHECK(file != NULL);
	fputs(text, file);
	fclose(file);
}


static std::string
calls()
{
	std::string text;
	FILE* file = fopen(in_folder("calls").c_str(), "r");
	if (file != NULL) {
		int c;
		while ((c = fgetc(file)) != EOF)
			text += (char)c;
		fclose(file);
	}
	unlink(in_folder("calls").c_str());
	return text;
}


/*!	As a mount, or another hold. */
static bool
is_free()
{
	int fd = open(in_folder("partition").c_str(), O_RDWR);
	CHECK(fd >= 0);
	bool isFree = flock(fd, LOCK_EX | LOCK_NB) == 0;
	close(fd);
	return isFree;
}


static status_t
shrink(off_t size = kSize)
{
	gDisk.lookups = 0;
	return install_ntfs_shrink(1, size, NULL, NULL, NULL);
}


static bool
wait_for(bool (*done)())
{
	for (int i = 0; i < 400; i++) {
		if (done())
			return true;
		usleep(25000);
	}
	return false;
}


int
main()
{
	char folder[] = "/tmp/r5-ntfs-shrink-XXXXXX";
	CHECK(mkdtemp(folder) != NULL);
	gDisk.folder = folder;
	write_file("partition", "ntfs");
	write_file("ntfsresize", kProgram);
	CHECK(chmod(in_folder("ntfsresize").c_str(), 0700) == 0);

	// held in every step, and free afterwards
	CHECK(shrink() == B_OK);
	CHECK(calls() == "info held\ndry held\nwrite held marked y\nwritten\n");
	CHECK(is_free());

	// free at once, also when the copy of ntfsresize is closed later
	write_file("late", "");
	CHECK(shrink() == B_OK);
	CHECK(is_free());
	CHECK(calls() == "info held\ndry held\nwrite held marked y\nwritten\n");
	unlink(in_folder("late").c_str());

	// another disk has the name after the dry run: nothing is written
	write_file("replace", "");
	CHECK(shrink() == B_BUSY);
	CHECK(calls() == "info held\ndry held\n");
	CHECK(is_free());
	unlink(in_folder("replace").c_str());

	// a step that fails ends the hold, and nothing is written
	write_file("dry-fails", "");
	CHECK(shrink() == B_ERROR);
	CHECK(calls() == "info held\ndry held\n");
	CHECK(is_free());
	unlink(in_folder("dry-fails").c_str());
	CHECK(shrink(100LL << 20) == B_BAD_VALUE);
	CHECK(calls() == "info held\n");
	CHECK(is_free());

	// no hold: ntfsresize does not even start
	gDisk.held = true;
	CHECK(shrink() == B_BUSY && calls() == "");
	gDisk.held = false;
	gDisk.mounted = true;
	CHECK(shrink() == B_BUSY && calls() == "");
	gDisk.mounted = false;
	gDisk.flags = BStorageKit::B_SYSTEM_CHECK_HIBERNATED;
	CHECK(shrink() == B_NOT_ALLOWED && calls() == "");
	gDisk.flags = 0;
	for (int changed = CHANGED_PATH; changed <= CHANGED_SIZE; changed++) {
		gDisk.changed = changed;
		CHECK(shrink() == B_BUSY && calls() == "" && is_free());
	}
	gDisk.changed = 0;
	gDisk.removable = true;
	CHECK(shrink() == B_NOT_SUPPORTED && calls() == "" && is_free());
	gDisk.removable = false;

	// it stops before its first write: an error like the others
	write_file("refuses", "");
	CHECK(shrink() == B_ERROR && is_free());
	CHECK(calls() == "info held\ndry held\nwrite held marked y\n");
	unlink(in_folder("refuses").c_str());

	// It fails after that, or nobody knows: a result of its own, and held until
	// the Installer ends. The write is over, so a shutdown does not wait.
	for (const char* how : { "write-fails", "killed" }) {
		write_file(how, "");
		pid_t installer = fork();
		CHECK(installer >= 0);
		if (installer == 0) {
			_exit(shrink() == kInstallNtfsWriteFailed && !is_free()
				&& access(in_folder("writing").c_str(), F_OK) != 0 ? 0 : 1);
		}
		int status = -1;
		CHECK(waitpid(installer, &status, 0) == installer && status == 0);
		CHECK(is_free());
		CHECK(calls() == "info held\ndry held\nwrite held marked y\n");
		unlink(in_folder(how).c_str());
	}

	// The Installer is killed while ntfsresize writes: held until that ends,
	// and it does all its work, though nobody reads what it prints.
	write_file("slow", "");
	pid_t installer = fork();
	CHECK(installer >= 0);
	if (installer == 0) {
		shrink();
		_exit(0);
	}
	CHECK(wait_for([]() { return access(in_folder("started").c_str(), F_OK)
		== 0; }));
	CHECK(!is_free());
	kill(installer, SIGKILL);
	waitpid(installer, NULL, 0);
	CHECK(!is_free());
	write_file("go", "");
	CHECK(wait_for(is_free));
	CHECK(calls() == "info held\ndry held\nwrite held marked y\nwritten\n");

	for (const char* name : { "partition", "ntfsresize", "calls", "slow",
			"started", "go", "writing" })
		unlink(in_folder(name).c_str());
	rmdir(folder);
	printf("ok ntfs shrink %d checks\n", sChecks);
	return 0;
}
