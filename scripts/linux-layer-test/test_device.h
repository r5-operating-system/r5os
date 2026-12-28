/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LINUX_LAYER_TEST_DEVICE_H
#define LINUX_LAYER_TEST_DEVICE_H


#include <Drivers.h>


// What the driver kernel.cpp and the program run.cpp have in common.
#define LINUX_LAYER_TEST_DEVICE		"misc/linux_layer_test"
#define LINUX_LAYER_TEST_SIGNAL		SIGUSR1
// stands for /boot/system; scripts/linux-layer-root.sh fills it
#define LINUX_LAYER_TEST_FILES		"/tmp/linux_layer_test"

enum {
	// Runs all tests, once. The argument is the int32 number of seconds of the
	// crowded test. B_OK when all passed, B_ERROR when one did not.
	LINUX_LAYER_TEST_RUN = B_DEVICE_OP_CODES_END + 1
};


#endif	// LINUX_LAYER_TEST_DEVICE_H
