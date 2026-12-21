/*
 * Copyright 2011, Oliver Tappe <zooey@hirschkaefer.de>
 * Copyright 2013, Rene Gollent, rene@gollent.com.
 * Distributed under the terms of the MIT License.
 */


#include "DecisionProvider.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors

#include <Looper.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>

#include "AppUtils.h"
#include "HaikuDepotConstants.h"
#include "Logger.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
bool
DecisionProvider::YesNoDecisionNeeded(const BString& description,
	const BString& question, const BString& yes, const BString& no,
	const BString& defaultChoice)
{
	BMessenger target = AppUtils::ReportTarget();
	BLooper* looper = NULL;
	target.Target(&looper);
	if (!target.IsValid() || (looper != NULL && looper->Thread() == find_thread(NULL))) {
		HDERROR("nobody can answer [%s]; the answer is no", question.String());
		return false;
	}

	BMessage request(MSG_DECISION_REQUEST);
	request.AddString("description", description);
	request.AddString("question", question);
	request.AddString("yes", yes);
	request.AddString("no", no);
	request.AddString("default", defaultChoice);

	BMessage reply;
	bool answer = false;
	if (target.SendMessage(&request, &reply) != B_OK
		|| reply.FindBool("yes", &answer) != B_OK) {
		HDERROR("no answer to [%s]; the answer is no", question.String());
		return false;
	}

	HDINFO("the answer to [%s] is [%s]", question.String(), answer ? "yes" : "no");
	return answer;
}
// SPDX-SnippetEnd
