/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test for GitHub #6574: what fork() does with memory areas.
 *
 *   refused   A clone that fails must not leave the source area marked as
 *             shared. With the fault the next fork() shares that area, and
 *             what the child writes shows up in the parent.
 *   transfer  An area that could not be given to another team must not stay
 *             open to clones of other teams.
 *   locked    A program with a locked area forks, and lets go of the area
 *             while the child still has it. A kernel with the fault stops
 *             in the kernel debugger here, so this one runs last.
 *
 * Prints PASS and FAIL lines; the exit code is 1 after a FAIL.
 *
 * Usage: fork_area_test
 * How to run it: scripts/kernel-fork-timer-unmount-root.sh
 */


#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <unistd.h>

#include <OS.h>

#include <syscalls.h>


static const size_t kSize = 4 * B_PAGE_SIZE;
static const char kParent = 'p';
static const char kChild = 'c';

static int sFailures;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "PASS" : "FAIL", what);
	fflush(stdout);
	if (!ok)
		sFailures++;
}


static area_id
make_area(char** _address, uint32 lock)
{
	*_address = NULL;
	area_id area = create_area("fork_area_test", (void**)_address,
		B_ANY_ADDRESS, kSize, lock, B_READ_AREA | B_WRITE_AREA);
	if (area >= 0)
		memset(*_address, kParent, kSize);
	else
		check(false, "make an area");
	return area;
}


static bool
is_filled(const char* address, char with)
{
	for (size_t i = 0; i < kSize; i++) {
		if (((const volatile char*)address)[i] != with)
			return false;
	}
	return true;
}


static bool
ended_well(pid_t child)
{
	int status = -1;
	return child > 0 && waitpid(child, &status, 0) == child
		&& WIFEXITED(status) && WEXITSTATUS(status) == 0;
}


//!	Returns what the parent sees after a child wrote into the area.
static char
write_in_child(char* address)
{
	pid_t child = fork();
	if (child == 0) {
		memset(address, kChild, kSize);
		_exit(0);
	}
	if (!ended_well(child))
		return 0;
	return ((volatile char*)address)[0];
}


static void
test_plain()
{
	char* address;
	area_id area = make_area(&address, B_NO_LOCK);
	if (area < 0)
		return;
	check(write_in_child(address) == kParent, "fork() copies an area");

	char* clone = NULL;
	area_id cloned = clone_area("fork_area_test clone", (void**)&clone,
		B_ANY_ADDRESS, B_READ_AREA | B_WRITE_AREA, area);
	check(cloned >= 0, "a clone of the area works");
	check(write_in_child(address) == kChild,
		"fork() shares an area that has a clone");
	if (cloned >= 0)
		delete_area(cloned);
	delete_area(area);
}


static void
test_refused_place()
{
	char* address;
	area_id area = make_area(&address, B_NO_LOCK);
	if (area < 0)
		return;

	// The place is taken, by the area itself.
	void* place = address;
	area_id cloned = clone_area("fork_area_test clone", &place,
		B_EXACT_ADDRESS, B_READ_AREA | B_WRITE_AREA, area);
	check(cloned < 0, "a clone in a place that is taken is refused");
	check(write_in_child(address) == kParent,
		"fork() copies the area after that");
	delete_area(area);
}


static void
test_refused_address()
{
	char* address;
	area_id area = make_area(&address, B_NO_LOCK);
	if (area < 0)
		return;

	// The kernel can read where the address has to go, but not write there.
	void** place = (void**)mmap(NULL, B_PAGE_SIZE, PROT_READ,
		MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
	if (place == MAP_FAILED) {
		check(false, "make a page for reading only");
		delete_area(area);
		return;
	}
	area_id cloned = clone_area("fork_area_test clone", place, B_ANY_ADDRESS,
		B_READ_AREA | B_WRITE_AREA, area);
	check(cloned == B_BAD_ADDRESS,
		"a clone without a place for its address is refused");
	check(write_in_child(address) == kParent,
		"fork() copies the area after that");
	munmap(place, B_PAGE_SIZE);
	delete_area(area);
}


static void
test_refused_transfer()
{
	char* address;
	area_id area = make_area(&address, B_NO_LOCK);
	if (area < 0)
		return;

	area_info before;
	area_info after;
	void* place = NULL;
	bool ok = get_area_info(area, &before) == B_OK;
	area_id moved = _kern_transfer_area(area, &place, B_ANY_ADDRESS, 0x7ffffff0);
	check(moved < 0, "an area is not given to a team that does not exist");
	ok = ok && get_area_info(area, &after) == B_OK;
	check(ok && before.protection == after.protection,
		"the area has the rights that it had before");
	check(write_in_child(address) == kParent,
		"fork() copies the area after that");
	delete_area(area);
}


/*!	The child, and with \a nested a child of that child, keep the area after
	the program before them has deleted it.
*/
static void
test_locked(bool nested)
{
	char* address;
	area_id area = make_area(&address, B_FULL_LOCK);
	if (area < 0)
		return;

	int go[2];
	if (pipe(go) != 0) {
		check(false, "make a pipe");
		delete_area(area);
		return;
	}

	pid_t child = fork();
	if (child == 0) {
		close(go[1]);
		char byte;
		if (nested) {
			pid_t second = fork();
			if (second != 0) {
				memset(address, kChild, kSize);
				delete_area(area_for(address));
				_exit(ended_well(second) ? 0 : 3);
			}
		}
		// This ends when the parent has deleted its area.
		while (read(go[0], &byte, 1) > 0)
			;
		if (nested)
			snooze(100000);
		if (!is_filled(address, kParent))
			_exit(1);
		memset(address, kChild, kSize);
		_exit(is_filled(address, kChild) ? 0 : 2);
	}

	close(go[0]);
	memset(address, 'x', kSize);
	delete_area(area);
	close(go[1]);
	check(ended_well(child), nested
		? "a locked area: a child of a child keeps its copy"
		: "a locked area: the child keeps its copy");
}


int
main()
{
	test_plain();
	test_refused_place();
	test_refused_address();
	test_refused_transfer();
	for (int i = 0; i < 20; i++) {
		int failures = sFailures;
		test_locked(false);
		test_locked(true);
		if (sFailures != failures)
			break;
	}
	printf("%s %d failures\n", sFailures == 0 ? "PASS all," : "FAIL",
		sFailures);
	return sFailures == 0 ? 0 : 1;
}
