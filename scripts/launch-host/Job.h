/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

// The guard of the real Job.h, which is next to Log.cpp and so found first.
#define JOB_H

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
