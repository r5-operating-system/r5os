/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_DEVICE_H
#define LINUX_LAYER_TEST_DEVICE_H


#include <Drivers.h>
#include <OS.h>


// What the driver kernel.cpp and the program run.cpp have in common.
#define LINUX_LAYER_TEST_DEVICE		"misc/linux_layer_test"
#define LINUX_LAYER_TEST_SIGNAL		SIGUSR1
// where the program and the kernel both see LayerTestOrder
#define LINUX_LAYER_TEST_ORDERS		(TEST_USER_BASE + 0x100000)
// stands for /boot/system; scripts/linux-layer-root.sh fills it
#define LINUX_LAYER_TEST_FILES		"/tmp/linux_layer_test"

enum {
	// Runs all tests, once. The argument is a LayerTestRun. B_OK when all
	// passed, B_ERROR when one did not.
	LINUX_LAYER_TEST_RUN = B_DEVICE_OP_CODES_END + 1,
	// Writes the use of memory to the log. The argument is the int32 number of
	// the round it is written with.
	LINUX_LAYER_TEST_NOTE_MEMORY
};


struct LayerTestRun {
	int32	seconds;	// of the crowded test
	int32	repeats;	// 0, or how often a part runs again to find a leak
};


// What a thread of the program has to do for host_program().
struct LayerTestOrder {
	sem_id	request;
	sem_id	done;
	int32	what;
	void*	address;
	size_t	size;
	uint32	seed;
	int32	result;
};


#endif	// LINUX_LAYER_TEST_DEVICE_H
