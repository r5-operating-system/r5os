/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-job.cpp: only what Job.cpp uses. */
#pragma once

#include <ObjectList.h>
#include <String.h>


namespace BSupportKit {

enum BJobState {
	B_JOB_STATE_WAITING_TO_RUN,
	B_JOB_STATE_STARTED,
	B_JOB_STATE_IN_PROGRESS,
	B_JOB_STATE_SUCCEEDED,
	B_JOB_STATE_FAILED,
	B_JOB_STATE_ABORTED
};


class BJob {
public:
	BJob(const BString& title)
		: fTitle(title), fState(B_JOB_STATE_WAITING_TO_RUN) {}
	virtual ~BJob() {}

	const BString& Title() const { return fTitle; }
	BJobState State() const { return fState; }
	status_t AddDependency(BJob*) { return B_OK; }

	virtual status_t Run()
	{
		status_t status = Execute();
		fState = status == B_OK
			? B_JOB_STATE_SUCCEEDED : B_JOB_STATE_FAILED;
		return status;
	}

protected:
	virtual status_t Execute() = 0;
	void SetState(BJobState state) { fState = state; }

private:
	BString fTitle;
	BJobState fState;
};

}	// namespace BSupportKit
