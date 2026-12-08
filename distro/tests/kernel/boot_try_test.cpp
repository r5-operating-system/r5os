/*
 * Copyright 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Test program for the boot counter R5BootTry (docs/BOOT-TRY.md). Not in
 * the image; scripts/build-stability-tests.sh builds it. All but "logic"
 * run as uid 0 and use /dev/misc/efi_vars directly, not sudo_server.
 *
 *   boot_try_test logic          the rules of <r5_boot_try.h>: validation,
 *                                arming, the loader's count; no device
 *   boot_try_test show           the variable, field by field
 *   boot_try_test refused        writes that /dev/misc/efi_vars must
 *                                refuse; prints one line each
 *   boot_try_test fail STATE     a trial with no start left and fall-back
 *                                STATE ("state_..."): the next start falls
 *                                back, as after a build that hung
 *   boot_try_test clear          deletes the variable
 *
 * The logic part also builds on a Linux host, without Haiku:
 *   g++ -DBOOT_TRY_LOGIC_ONLY -I<dir with a SupportDefs.h shim>
 *       -Idistro/kernel/headers/private/drivers boot_try_test.cpp
 */


#ifdef BOOT_TRY_LOGIC_ONLY
#	include <SupportDefs.h>
#	include <stdio.h>
#	include <string.h>
#else
#	include <errno.h>
#	include <fcntl.h>
#	include <stdio.h>
#	include <string.h>
#	include <sys/ioctl.h>
#	include <unistd.h>

#	include <r5_efi_vars.h>
#endif

#include <r5_boot_try.h>


static int sFailures = 0;


static void
check(bool condition, const char* what)
{
	printf("%s: %s\n", condition ? "ok  " : "FAIL", what);
	if (!condition)
		sFailures++;
}


static int
test_logic()
{
	r5_boot_try bootTry;
	check(r5_boot_try_arm(&bootTry, "state_2026-12-08_14:05:31"),
		"arm with a state name");
	check(r5_boot_try_valid(&bootTry, sizeof(bootTry)), "armed is valid");
	check(bootTry.mode == R5_BOOT_TRY_MODE_TRY && bootTry.tries_left == 1
		&& bootTry.failed_starts == 0, "armed: try, 1 start, 0 failed");
	check(!r5_boot_try_valid(&bootTry, sizeof(bootTry) - 1), "short size");
	check(!r5_boot_try_valid(NULL, sizeof(bootTry)), "NULL");

	r5_boot_try bad;
	check(!r5_boot_try_arm(&bad, "state_"), "refuses \"state_\" alone");
	check(!r5_boot_try_arm(&bad, "state_../x"), "refuses '/' and '.'");
	check(!r5_boot_try_arm(&bad, "State_1"), "refuses another prefix");
	check(!r5_boot_try_arm(&bad, ""), "refuses an empty name");
	char longName[80];
	memset(longName, 'a', sizeof(longName));
	memcpy(longName, "state_", 6);
	longName[64] = '\0';
	check(!r5_boot_try_arm(&bad, longName), "refuses 64 characters");
	longName[63] = '\0';
	check(r5_boot_try_arm(&bad, longName), "takes 63 characters");
	check(r5_boot_try_arm(&bad, "state_2026-12-08_14:05:31-1"),
		"takes a \"-1\" suffix");

	bad = bootTry;
	bad.magic ^= 1;
	check(!r5_boot_try_valid(&bad, sizeof(bad)), "wrong magic");
	bad = bootTry;
	bad.version = 2;
	check(!r5_boot_try_valid(&bad, sizeof(bad)), "other version");
	bad = bootTry;
	bad.mode = 0;
	check(!r5_boot_try_valid(&bad, sizeof(bad)), "mode 0");
	bad = bootTry;
	bad.reserved1 = 1;
	check(!r5_boot_try_valid(&bad, sizeof(bad)), "reserved not 0");
	bad = bootTry;
	memset(bad.fallback_state, 'a', sizeof(bad.fallback_state));
	memcpy(bad.fallback_state, "state_", 6);
	check(!r5_boot_try_valid(&bad, sizeof(bad)), "name not terminated");

	// One try, then fall back, then recovery after two failed starts.
	r5_boot_try counter = bootTry;
	check(r5_boot_try_next(&counter) == R5_BOOT_TRY_START_NEWEST
		&& counter.tries_left == 0 && counter.failed_starts == 1
		&& counter.mode == R5_BOOT_TRY_MODE_TRY, "start 1: newest");
	check(r5_boot_try_valid(&counter, sizeof(counter)), "start 1 valid");
	check(r5_boot_try_next(&counter) == R5_BOOT_TRY_START_FALLBACK
		&& counter.mode == R5_BOOT_TRY_MODE_FELL_BACK
		&& counter.failed_starts == 2, "start 2: fall back");
	r5_boot_try confirmed = counter;
	check(r5_boot_try_next(&counter) == R5_BOOT_TRY_START_RECOVERY
		&& counter.failed_starts == 3, "start 3: recovery");

	// A confirmed fall-back start (failed starts 0) keeps falling back.
	confirmed.failed_starts = 0;
	check(r5_boot_try_next(&confirmed) == R5_BOOT_TRY_START_FALLBACK
		&& confirmed.failed_starts == 1, "confirmed fall-back: fall back");
	check(r5_boot_try_next(&confirmed) == R5_BOOT_TRY_START_FALLBACK
		&& confirmed.failed_starts == 2, "one failed: still fall back");

	counter.failed_starts = 255;
	r5_boot_try_next(&counter);
	check(counter.failed_starts == 255, "failed starts stop at 255");

	printf("%s\n", sFailures == 0 ? "logic: all passed" : "logic: FAILED");
	return sFailures == 0 ? 0 : 1;
}


#ifndef BOOT_TRY_LOGIC_ONLY


static const efi_vendor_guid kR5VendorGuid = R5_VENDOR_GUID_INIT;


static status_t
access_variable(uint32 op, const char* name, void* data, uint32* size,
	uint32 attributes = R5_BOOT_TRY_ATTRIBUTES)
{
	int fd = open(R5_EFI_VARS_DEVICE, O_RDWR | O_CLOEXEC);
	if (fd < 0)
		return errno;
	r5_efi_vars_request request;
	memset(&request, 0, sizeof(request));
	request.size = sizeof(request);
	strlcpy(request.name, name, sizeof(request.name));
	request.vendor = kR5VendorGuid;
	request.attributes = attributes;
	request.data = data;
	request.data_size = *size;
	status_t status = ioctl(fd, op, &request, sizeof(request)) == 0
		? B_OK : errno;
	*size = request.data_size;
	close(fd);
	return status;
}


static int
show()
{
	r5_boot_try bootTry;
	uint32 size = sizeof(bootTry);
	status_t status = access_variable(R5_EFI_VARS_GET, R5_BOOT_TRY_NAME,
		&bootTry, &size);
	if (status == B_ENTRY_NOT_FOUND) {
		printf("no R5BootTry\n");
		return 0;
	}
	if (status != B_OK) {
		printf("read: %s\n", strerror(status));
		return 1;
	}
	printf("size %u, %s\n", (unsigned)size,
		r5_boot_try_valid(&bootTry, size) ? "valid" : "NOT VALID");
	printf("mode %u, tries left %u, failed starts %u, fall back to %.64s\n",
		bootTry.mode, bootTry.tries_left, bootTry.failed_starts,
		bootTry.fallback_state);
	return 0;
}


static void
expect_refused(const char* what, const char* name, const void* data,
	uint32 size, uint32 attributes = R5_BOOT_TRY_ATTRIBUTES)
{
	uint8 copy[256];
	memcpy(copy, data, size < sizeof(copy) ? size : sizeof(copy));
	status_t status = access_variable(R5_EFI_VARS_SET, name, copy, &size,
		attributes);
	check(status != B_OK, what);
	if (status == B_OK)
		printf("      (written! delete it: boot_try_test clear)\n");
}


static int
refused()
{
	r5_boot_try good;
	r5_boot_try_arm(&good, "state_2026-01-01_00:00:00");

	r5_boot_try bad = good;
	bad.magic = 0;
	expect_refused("bad magic", R5_BOOT_TRY_NAME, &bad, sizeof(bad));
	bad = good;
	bad.mode = 7;
	expect_refused("bad mode", R5_BOOT_TRY_NAME, &bad, sizeof(bad));
	bad = good;
	strlcpy(bad.fallback_state, "state_../../x", sizeof(bad.fallback_state));
	expect_refused("bad state name", R5_BOOT_TRY_NAME, &bad, sizeof(bad));
	expect_refused("short size", R5_BOOT_TRY_NAME, &good, sizeof(good) - 1);
	expect_refused("volatile attributes", R5_BOOT_TRY_NAME, &good,
		sizeof(good), 0x00000002 | 0x00000004);
	expect_refused("another name of the R5 GUID", "R5Other", &good,
		sizeof(good));

	uint8 buffer[16];
	uint32 size = sizeof(buffer);
	status_t status = access_variable(R5_EFI_VARS_GET, "R5Other", buffer,
		&size);
	check(status == B_NOT_ALLOWED, "reading another name of the R5 GUID");

	printf("%s\n", sFailures == 0 ? "refused: all passed" : "refused: FAILED");
	return sFailures == 0 ? 0 : 1;
}


static int
fail_next(const char* state)
{
	r5_boot_try bootTry;
	if (!r5_boot_try_arm(&bootTry, state)) {
		fprintf(stderr, "not a state name: %s\n", state);
		return 1;
	}
	bootTry.tries_left = 0;
	bootTry.failed_starts = 1;
	uint32 size = sizeof(bootTry);
	status_t status = access_variable(R5_EFI_VARS_SET, R5_BOOT_TRY_NAME,
		&bootTry, &size);
	printf("write: %s\n", strerror(status));
	return status == B_OK ? show() : 1;
}


static int
clear()
{
	uint32 size = 0;
	status_t status = access_variable(R5_EFI_VARS_SET, R5_BOOT_TRY_NAME,
		NULL, &size);
	printf("delete: %s\n", strerror(status));
	return status == B_OK || status == B_ENTRY_NOT_FOUND ? 0 : 1;
}


#endif	// !BOOT_TRY_LOGIC_ONLY


int
main(int argc, char** argv)
{
	if (argc >= 2 && strcmp(argv[1], "logic") == 0)
		return test_logic();
#ifndef BOOT_TRY_LOGIC_ONLY
	if (argc >= 2 && strcmp(argv[1], "show") == 0)
		return show();
	if (argc >= 2 && strcmp(argv[1], "refused") == 0)
		return refused();
	if (argc >= 3 && strcmp(argv[1], "fail") == 0)
		return fail_next(argv[2]);
	if (argc >= 2 && strcmp(argv[1], "clear") == 0)
		return clear();
#endif
	fprintf(stderr, "usage: boot_try_test logic|show|refused|fail STATE"
		"|clear\n");
	return 2;
}
