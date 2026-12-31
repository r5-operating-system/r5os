/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6573: a program must not get more rights to memory by
 * making a clone of its own area. A file that is open for reading only is
 * mapped, and the mapping is cloned as writable. A kernel with the fault makes
 * that clone, and a write to it changes the file.
 *
 * It also checks that clones that are allowed still work: for reading, of a
 * file that is open for writing, of a private mapping, and of plain memory,
 * also with more rights than the area has now. The file is one the test makes
 * itself. Prints PASS and FAIL lines; the exit code is 1 after a FAIL.
 *
 * Usage: clone_rights_test [FILE]
 * How to run it: scripts/clone-rights-guest.sh
 */


#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>


static const char kOld = 'r';
static const char kNew = 'w';

static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	if (!ok)
		sFailures++;
}


static area_id
clone_of(void* address, uint32 protection, char** _clone)
{
	*_clone = NULL;
	area_id area = area_for(address);
	if (area < 0)
		return area;
	return clone_area("clone_rights_test", (void**)_clone, B_ANY_ADDRESS,
		protection, area);
}


static char
first_byte(const char* path)
{
	char byte = 0;
	int fd = open(path, O_RDONLY);
	if (fd < 0 || pread(fd, &byte, 1, 0) != 1)
		byte = 0;
	if (fd >= 0)
		close(fd);
	return byte;
}


static bool
make_file(const char* path)
{
	static char page[B_PAGE_SIZE];
	memset(page, kOld, sizeof(page));
	int fd = open(path, O_CREAT | O_TRUNC | O_WRONLY, 0644);
	if (fd < 0)
		return false;
	bool ok = write(fd, page, sizeof(page)) == (ssize_t)sizeof(page);
	return close(fd) == 0 && ok;
}


static void*
map_file(const char* path, int openMode, int flags)
{
	int fd = open(path, openMode);
	if (fd < 0)
		return MAP_FAILED;
	void* address = mmap(NULL, B_PAGE_SIZE, PROT_READ, flags, fd, 0);
	close(fd);
	return address;
}


static void
test_read_only_file(const char* path)
{
	void* address = map_file(path, O_RDONLY, MAP_SHARED);
	if (address == MAP_FAILED) {
		check(false, "map a file that is open for reading");
		return;
	}

	// first the way that was always closed, to know that the limit is there
	check(mprotect(address, B_PAGE_SIZE, PROT_READ | PROT_WRITE) != 0,
		"mprotect() does not make the mapping writable");

	char* clone;
	area_id area = clone_of(address, B_READ_AREA | B_WRITE_AREA, &clone);
	check(area == B_NOT_ALLOWED, "a writable clone is refused");
	if (area >= 0) {
		clone[0] = kNew;
		msync(clone, B_PAGE_SIZE, MS_SYNC);
		delete_area(area);
	}
	check(first_byte(path) == kOld, "the file is not changed");
	munmap(address, B_PAGE_SIZE);
}


static void
test_clone_for_reading(const char* path)
{
	void* address = map_file(path, O_RDONLY, MAP_SHARED);
	if (address == MAP_FAILED) {
		check(false, "map a file that is open for reading again");
		return;
	}

	char* clone;
	area_id area = clone_of(address, B_READ_AREA, &clone);
	check(area >= 0 && clone[0] == kOld, "a clone for reading works");
	if (area >= 0) {
		// a clone of the clone has the same limit
		char* second;
		area_id secondArea = clone_of(clone, B_READ_AREA | B_WRITE_AREA,
			&second);
		check(secondArea == B_NOT_ALLOWED,
			"a writable clone of that clone is refused");
		if (secondArea >= 0)
			delete_area(secondArea);
		delete_area(area);
	}
	munmap(address, B_PAGE_SIZE);
}


static void
test_writable_file(const char* path)
{
	void* address = map_file(path, O_RDWR, MAP_SHARED);
	if (address == MAP_FAILED) {
		check(false, "map a file that is open for writing");
		return;
	}
	char* clone;
	area_id area = clone_of(address, B_READ_AREA | B_WRITE_AREA, &clone);
	check(area >= 0, "a file open for writing: a writable clone works");
	if (area >= 0) {
		clone[0] = kNew;
		check(((volatile char*)address)[0] == kNew,
			"a file open for writing: both show the change");
		delete_area(area);
	}
	munmap(address, B_PAGE_SIZE);
}


static void
test_private_mapping(const char* path)
{
	// Writing is allowed here: the change stays in memory.
	void* address = map_file(path, O_RDONLY, MAP_PRIVATE);
	if (address == MAP_FAILED) {
		check(false, "make a private mapping");
		return;
	}
	char* clone;
	area_id area = clone_of(address, B_READ_AREA | B_WRITE_AREA, &clone);
	check(area >= 0, "a private mapping: a writable clone works");
	if (area >= 0) {
		clone[0] = kNew;
		check(((volatile char*)clone)[0] == kNew,
			"a private mapping: the clone shows the change");
		msync(clone, B_PAGE_SIZE, MS_SYNC);
		delete_area(area);
	}
	munmap(address, B_PAGE_SIZE);
	check(first_byte(path) == kOld,
		"a private mapping: the file is not changed");
}


static void
test_plain_memory()
{
	char* address = NULL;
	area_id source = create_area("clone_rights_test memory", (void**)&address,
		B_ANY_ADDRESS, B_PAGE_SIZE, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	if (source < 0) {
		check(false, "make an area");
		return;
	}
	address[0] = kOld;
	set_area_protection(source, B_READ_AREA);

	char* clone;
	area_id area = clone_of(address, B_READ_AREA | B_WRITE_AREA, &clone);
	check(area >= 0, "plain memory without a limit: a writable clone works");
	if (area >= 0) {
		clone[0] = kNew;
		check(((volatile char*)address)[0] == kNew,
			"plain memory: both show the change");
		delete_area(area);
	}
	delete_area(source);
}


int
main(int argc, char** argv)
{
	const char* path = argc > 1 ? argv[1] : "clone_rights_test.data";

	// A new file for each test: a kernel with the fault changes it.
	static void (*const kTests[])(const char*) = {
		test_read_only_file,
		test_clone_for_reading,
		test_private_mapping,
		test_writable_file
	};
	for (size_t i = 0; i < sizeof(kTests) / sizeof(kTests[0]); i++) {
		if (!make_file(path)) {
			printf("FAIL make %s: %s\n", path, strerror(errno));
			return 1;
		}
		kTests[i](path);
	}
	test_plain_memory();

	unlink(path);
	printf("%s %d failures\n", sFailures == 0 ? "PASS all," : "FAIL",
		sFailures);
	return sFailures == 0 ? 0 : 1;
}
