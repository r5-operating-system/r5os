/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * Host stand-in: a report can come in while a reader starts to wait.
 */
#ifndef TOUCH_HOST_CONDITION_VARIABLE_H
#define TOUCH_HOST_CONDITION_VARIABLE_H


#include "Driver.h"


#define B_RELATIVE_TIMEOUT	8
#define B_CAN_INTERRUPT		1


class ConditionVariableEntry {
public:
	// nothing comes in any more in this test
	status_t Wait(uint32, bigtime_t) { return B_INTERRUPTED; }
};


class ConditionVariable {
public:
	void Init(const void*, const char*) {}
	void Add(ConditionVariableEntry*) {}
	void NotifyAll(status_t = B_OK) {}
	void NotifyOne(status_t = B_OK) {}
};


#endif	// TOUCH_HOST_CONDITION_VARIABLE_H
