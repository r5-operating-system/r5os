/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	The program that starts the tests of kernel.cpp. The layer reads and writes
	its memory and it gets a signal, as the program of a graphics driver would.
	Usage: linux_layer_run [seconds of the crowded test, default 20]
*/


#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <unistd.h>

#include <OS.h>

extern "C" {
#include "test.h"
}
#include "test_device.h"


static volatile sig_atomic_t sSignals;


static void
count_signal(int /*signal*/)
{
	sSignals = sSignals + 1;
}


int
main(int argc, char** argv)
{
	// Two pages to read and write, one to read only, and none after that.
	void* address = reinterpret_cast<void*>(TEST_USER_BASE);
	area_id area = create_area("linux layer test", &address, B_EXACT_ADDRESS,
		(TEST_USER_PAGES - 1) * B_PAGE_SIZE, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA);
	if (area < 0) {
		fprintf(stderr, "FAIL no memory at the place: %s\n", strerror(area));
		return 1;
	}
	if (mprotect(static_cast<char*>(address) + 2 * B_PAGE_SIZE, B_PAGE_SIZE,
			PROT_READ) != 0) {
		fprintf(stderr, "FAIL mprotect: %s\n", strerror(errno));
		return 1;
	}

	struct sigaction action;
	memset(&action, 0, sizeof(action));
	action.sa_handler = &count_signal;
	sigaction(LINUX_LAYER_TEST_SIGNAL, &action, NULL);

	int device = open("/dev/" LINUX_LAYER_TEST_DEVICE, O_RDWR);
	if (device < 0) {
		fprintf(stderr, "FAIL the driver: %s\n", strerror(errno));
		return 1;
	}
	int32 seconds = argc > 1 ? atoi(argv[1]) : 20;
	int result = ioctl(device, LINUX_LAYER_TEST_RUN, &seconds, sizeof(seconds));
	int error = errno;
	close(device);
	if (result != 0) {
		fprintf(stderr, "FAIL the tests: %s\n", strerror(error));
		return 1;
	}
	if (sSignals != 1) {
		fprintf(stderr, "FAIL %d signals\n", static_cast<int>(sSignals));
		return 1;
	}
	printf("passed\n");
	return 0;
}
