/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Host test of FirstBootFile.h (#5887): the file that asks package_daemon for
 * the first boot processing, and the count of the attempts in it.
 * scripts/quality/host-tests.py runs it.
 */


#include "FirstBootFile.h"

#include <stdlib.h>


static const char* const kName = "FirstBootProcessingNeeded";
static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s: %s\n", ok ? "ok" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static void
write_file(int directory, const char* name, const char* text)
{
	int fd = openat(directory, name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	check(fd >= 0 && write(fd, text, strlen(text)) == (ssize_t)strlen(text),
		"(a file for the test)");
	close(fd);
}


int
main()
{
	char path[] = "/tmp/first-boot-XXXXXX";
	if (mkdtemp(path) == NULL)
		return 1;
	int directory = open(path, O_RDONLY | O_DIRECTORY);

	check(read_first_boot_attempts(directory, kName) == -1, "no file");

	write_file(directory, kName, "First Boot written by Installer.\n");
	check(read_first_boot_attempts(directory, kName) == 0,
		"the installer's file: no attempt yet");

	for (int i = 1; i <= kMaxFirstBootAttempts; i++) {
		check(write_first_boot_attempts(directory, kName, i) == 0
				&& read_first_boot_attempts(directory, kName) == i,
			"the count goes up");
	}
	check(faccessat(directory, "FirstBootProcessingNeeded.tmp", F_OK, 0) != 0,
		"no temporary file left");

	write_file(directory, kName, "");
	check(read_first_boot_attempts(directory, kName) == 0, "an empty file");
	write_file(directory, kName, "attempt -5\n");
	check(read_first_boot_attempts(directory, kName) == 0, "a negative count");

	// what a person can put in the directory of the own packages
	write_file(directory, "other", "keep");
	remove_first_boot_file(directory, kName);
	check(symlinkat("other", directory, kName) == 0
			&& symlinkat("other", directory, "FirstBootProcessingNeeded.tmp")
				== 0
			&& read_first_boot_attempts(directory, kName) == 0
			&& write_first_boot_attempts(directory, kName, 1) == 0
			&& read_first_boot_attempts(directory, kName) == 1,
		"links are replaced");
	char text[8] = "";
	int fd = openat(directory, "other", O_RDONLY);
	check(fd >= 0 && read(fd, text, sizeof(text) - 1) == 4
			&& strcmp(text, "keep") == 0,
		"and what they point to is not written");
	close(fd);

	remove_first_boot_file(directory, kName);
	check(mkfifoat(directory, kName, 0644) == 0
			&& read_first_boot_attempts(directory, kName) == 0,
		"a pipe does not hold the daemon");

	remove_first_boot_file(directory, kName);
	check(read_first_boot_attempts(directory, kName) == -1, "removed");
	check(write_first_boot_attempts(-1, kName, 1) != 0,
		"an error is reported");

	unlinkat(directory, "other", 0);
	close(directory);
	rmdir(path);
	return sFailures == 0 ? 0 : 1;
}
