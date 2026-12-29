/*
 * Copyright 2018-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef APP_UTILS_H
#define APP_UTILS_H


#include "Alert.h"
#include "Menu.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <Messenger.h>
// SPDX-SnippetEnd
#include "SimpleAlert.h"


class AppUtils {

public:
	static	void			NotifySimpleError(const SimpleAlert& simpleAlert);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The engine reports to the face through this messenger, and never
	// through be_app: errors, notices and questions.
	static	void			SetReportTarget(const BMessenger& target);
	static	BMessenger		ReportTarget();
	static	status_t		PostReport(BMessage* message);
	static	void			NotifySimpleInfo(const SimpleAlert& simpleAlert);
// SPDX-SnippetEnd

	static	status_t		MarkItemWithKeyValueInMenuOrFirst(BMenu* menu,
								const BString& key, const BString& value);
	static	status_t		MarkItemWithKeyValueInMenu(BMenu* menu,
								const BString& key, const BString& value);
	static	int32			IndexOfKeyValueInMenu(BMenu* menu,
								const BString& key, const BString& value);
	static	status_t		GetValueForKeyAtIndexInMenu(BMenu* menu, int32 index,
								const BString& key, BString* result);

	static	status_t		GetAppVersionString(BString& result);
};


#endif // APP_UTILS_H
