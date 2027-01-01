/*
 * Copyright 2004-2013, Haiku, Inc. All rights reserved.
 * Copyright 2001 Dr. Zoidberg Enterprises. All rights reserved.
 *
 * Distributed under the terms of the MIT License.
 */


//!	Performs action depending on matching a header value.


#include "RuleFilter.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <fnmatch.h>
// SPDX-SnippetEnd
#include <stdlib.h>
#include <stdio.h>

#include <Catalog.h>
#include <Directory.h>
#include <fs_attr.h>
#include <Node.h>
#include <String.h>

#include <MailProtocol.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <mail_util.h>
// SPDX-SnippetEnd

#include "MatchHeaderSettings.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RuleFilter"


RuleFilter::RuleFilter(BMailProtocol& protocol,
	const BMailAddOnSettings& addOnSettings)
	:
	BMailFilter(protocol, &addOnSettings)
{
	MatchHeaderSettings settings(addOnSettings);

	// attribute is adapted to our "capitalize-each-word-in-the-header" policy
	fAttribute = settings.Attribute();
	fAttribute.CapitalizeEachWord();

	fExpression = settings.Expression();
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fIsRegex = fExpression.StartsWith("REGEX:");
	if (fIsRegex) {
		fExpression.RemoveFirst("REGEX:");
		fMatcher.SetPattern(fExpression, false);
	} else if (fExpression.FindFirst('*') < 0
		&& fExpression.FindFirst('?') < 0) {
		// "Subject has spam": also in the middle of it
		fExpression.Prepend("*");
		fExpression.Append("*");
	}
	// SPDX-SnippetEnd

	fAction = settings.Action();
	fMoveTarget = settings.MoveTarget();
	fSetFlags = settings.SetFlagsTo();
	fReplyAccount = settings.ReplyAccount();
}


BMailFilterAction
RuleFilter::HeaderFetched(entry_ref& ref, BFile& file, BMessage& attributes)
{
	// That field doesn't exist? NO match
	if (fAttribute == "")
		return B_NO_MAIL_ACTION;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The rule names a field of the message, "Subject" or "List-Id". The
	// attributes have other names ("MAIL:subject"), and not every field.
	BString header;
	BString data;
	if (read_mail_header(file, header) != B_OK
		|| extract_from_header(header, fAttribute, data) != B_OK
		|| !_Matches(data)) {
		return B_NO_MAIL_ACTION;
	}
	// SPDX-SnippetEnd

	switch (fAction) {
		case ACTION_MOVE_TO:
		{
			BDirectory dir(fMoveTarget);
			node_ref nodeRef;
			status_t status = dir.GetNodeRef(&nodeRef);
			if (status != B_OK)
				return status;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The protocol moves it there when the message is complete.
			if (nodeRef.device != ref.device)
				return B_CROSS_DEVICE_LINK;
			ref.directory = nodeRef.node;
			// SPDX-SnippetEnd
			return B_MOVE_MAIL_ACTION;
		}

		case ACTION_DELETE_MESSAGE:
			return B_DELETE_MAIL_ACTION;

		case ACTION_SET_FLAGS_TO:
			file.WriteAttrString("MAIL:filter_flags", &fSetFlags);
			break;

		case ACTION_REPLY_WITH:
			file.WriteAttr("MAIL:reply_with", B_INT32_TYPE, 0, &fReplyAccount,
				sizeof(int32));
			break;
		case ACTION_SET_AS_READ:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// The protocol does not know the message yet.
			attributes.SetInt32(B_MAIL_ATTR_READ, B_READ);
			attributes.SetString(B_MAIL_ATTR_STATUS, "Read");
			break;
			// SPDX-SnippetEnd
		default:
			fprintf(stderr,"Unknown do_what: 0x%04x!\n", fAction);
	}

	return B_NO_MAIL_ACTION;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
RuleFilter::_Matches(const BString& value) const
{
	if (fIsRegex)
		return fMatcher.Match(value);

	// Only * and ? are special: "[list]" is a common part of a subject.
	BString pattern(fExpression);
	pattern.CharacterEscape("[\\", '\\');
	return fnmatch(pattern, value, FNM_CASEFOLD) == 0;
}
// SPDX-SnippetEnd


// #pragma mark -


BString
filter_name(const BMailAccountSettings& accountSettings,
	const BMailAddOnSettings* addOnSettings)
{
	if (addOnSettings != NULL) {
		MatchHeaderSettings settings(*addOnSettings);
		if (settings.Attribute() != NULL && settings.Expression() != NULL) {
			BString name(
				B_TRANSLATE("Match \"%attribute\" against \"%regex\""));
			name.ReplaceAll("%attribute", settings.Attribute());
			name.ReplaceAll("%regex", settings.Expression());
			return name;
		}
	}
	return B_TRANSLATE("Match header");
}


BMailFilter*
instantiate_filter(BMailProtocol& protocol, const BMailAddOnSettings& settings)
{
	return new RuleFilter(protocol, settings);
}
