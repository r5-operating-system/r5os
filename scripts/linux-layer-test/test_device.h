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
	// Writes the use of memory to the log. The argument is a LayerTestNote.
	LINUX_LAYER_TEST_NOTE_MEMORY,
	// Only the buffers in a program's memory. More programs can do it one after
	// the other, and the layer stays until one says that it is the last. The
	// argument is a LayerTestBuffers, the answer that of LINUX_LAYER_TEST_RUN.
	LINUX_LAYER_TEST_BUFFERS,
	// The caller is the second program of host_in_program(). No argument. It
	// comes back when the tests are over.
	LINUX_LAYER_TEST_SECOND
};


struct LayerTestRun {
	int32	seconds;	// of the crowded test
	int32	repeats;	// 0, or how often a part runs again to find a leak
	uint64	clocks;		// amd_clocks() in this program
};


struct LayerTestNote {
	int32	round;
	int32	empty;		// the kernel's heap gives back what it can first
	char	after[48];
};


struct LayerTestBuffers {
	int32	all;		// all tests with buffers, or 0: they come and go
	int32	rounds;
	int32	last;		// the layer ends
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
