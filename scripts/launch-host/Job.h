/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

#include <Message.h>


class BaseJob {
public:
	BaseJob(const char* name) : fName(name) {}
	virtual ~BaseJob() {}
	const char* Name() const { return fName.String(); }

private:
	BString fName;
};


class Job : public BaseJob {
public:
	Job(const char* name) : BaseJob(name) {}
};
