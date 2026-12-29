/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in: a HID device that is only its report descriptor.
 */
#ifndef TOUCH_HOST_HID_DEVICE_H
#define TOUCH_HOST_HID_DEVICE_H


#include "HIDParser.h"


class HIDDevice {
public:
	HIDDevice() : fParser(this) {}

	HIDParser& Parser() { return fParser; }
	bool IsRemoved() const { return false; }
	int32 OpenCount() const { return 1; }
	bool IsOpen() const { return true; }
	status_t MaybeScheduleTransfer(HIDReport*, int32*, int32, int32)
		{ return B_OK; }
	status_t SendReport(HIDReport*) { return B_OK; }

private:
	HIDParser fParser;
};


#endif	// TOUCH_HOST_HID_DEVICE_H
