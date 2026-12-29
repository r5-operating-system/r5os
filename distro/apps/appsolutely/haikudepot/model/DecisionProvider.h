/*
 * Copyright 2011, Oliver Tappe <zooey@hirschkaefer.de>
 * Copyright 2013, Oliver Tappe <zooey@hirschkaefer.de>
 * Distributed under the terms of the MIT License.
 */
#ifndef DECISION_PROVIDER_H
#define DECISION_PROVIDER_H


#include <package/Context.h>


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Asks the person. The question goes to the face as a
	MSG_DECISION_REQUEST (AppUtils::PostReport()) with the strings
	"description", "question", "yes", "no" and "default"; the face replies
	with the bool "yes". Called from a worker thread only. When nobody can
	answer, the answer is no.
*/
struct DecisionProvider : public BPackageKit::BDecisionProvider {
	virtual bool YesNoDecisionNeeded(const BString& description,
		const BString& question, const BString& yes, const BString& no,
		const BString& defaultChoice);
};
// SPDX-SnippetEnd


#endif	// DECISION_PROVIDER_H
