/*
 * Copyright 2021-26, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _VIRTIO_INPUT_DRIVER_H_
#define _VIRTIO_INPUT_DRIVER_H_


#include <Drivers.h>


enum {
	virtioInputRead = B_DEVICE_OP_CODES_END + 1,
	virtioInputCancelIO = B_DEVICE_OP_CODES_END + 2,
	virtioInputGetType = B_DEVICE_OP_CODES_END + 3,
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
enum VirtioInputType {
	kVirtioInputUnknown = 0,
	kVirtioInputTablet,
	kVirtioInputKeyboard,
	kVirtioInputTouchScreen,
};


enum {
	virtioInputGetAxisRange = virtioInputGetType + 1,
		// VirtioInputAxisRange, "code" is read
};


struct VirtioInputAxisRange {
	uint16	code;
	int32	min;
	int32	max;
	int32	resolution;
		// units per millimeter, 0 when not known
};
// SPDX-SnippetEnd


#endif	// _VIRTIO_INPUT_DRIVER_H_
