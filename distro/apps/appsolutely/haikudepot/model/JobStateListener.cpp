/*
 * Copyright 2011, Oliver Tappe <zooey@hirschkaefer.de>
 * Copyright 2013, Rene Gollent, rene@gollent.com.
 * Distributed under the terms of the MIT License.
 */


#include "JobStateListener.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

#include <string.h>

#include "Logger.h"
// SPDX-SnippetEnd


using BSupportKit::BJob;


JobStateListener::JobStateListener()
{
}


void
JobStateListener::JobStarted(BJob* job)
{
}


void
JobStateListener::JobSucceeded(BJob* job)
{
	// TODO: notify user
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
void
JobStateListener::JobFailed(BJob* job)
{
	fFailureText = job->Title();
	BString error = job->ErrorString();
	if (error.IsEmpty())
		error = strerror(job->Result());
	if (!error.IsEmpty()) {
		if (!fFailureText.IsEmpty())
			fFailureText << ": ";
		fFailureText << error;
	}
	HDERROR("job failed: %s", fFailureText.String());
}


const BString&
JobStateListener::FailureText() const
{
	return fFailureText;
}
// SPDX-SnippetEnd


void
JobStateListener::JobAborted(BJob* job)
{
	// TODO: notify user
}
