//------------------------------------------------------------------------------
//	Copyright (c) 2001-2002, Haiku
//
//	Permission is hereby granted, free of charge, to any person obtaining a
//	copy of this software and associated documentation files (the "Software"),
//	to deal in the Software without restriction, including without limitation
//	the rights to use, copy, modify, merge, publish, distribute, sublicense,
//	and/or sell copies of the Software, and to permit persons to whom the
//	Software is furnished to do so, subject to the following conditions:
//
//	The above copyright notice and this permission notice shall be included in
//	all copies or substantial portions of the Software.
//
//	THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
//	IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
//	FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
//	AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
//	LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING
//	FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER
//	DEALINGS IN THE SOFTWARE.
//
//	File Name:		RecentApps.h
//	Author:			Tyler Dauwalder (tyler@dauwalder.net)
//	Description:	Recently launched apps list
//------------------------------------------------------------------------------
/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
/*! \file RecentApps.h
	\brief RecentApps class declarations
*/

#ifndef RECENT_APPS_H
#define RECENT_APPS_H

#include <SupportDefs.h>

#include <list>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <map>

#include <Entry.h>
#include <OS.h>
// SPDX-SnippetEnd
#include <stdio.h>
#include <string>

class BMessage;
class TRoster;
struct entry_ref;


class RecentApps {
public:
	RecentApps();
	~RecentApps();

	status_t Add(const char *appSig, int32 appFlags = kQualifyingAppFlags);
	status_t Add(const entry_ref *ref, int32 appFlags);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The application's file as the roster registered it, so Get() finds
	// it without the MIME database (issue #5695).
	status_t Add(const char *appSig, int32 appFlags, const entry_ref *appRef);
// SPDX-SnippetEnd
	status_t Get(int32 maxCount, BMessage *list);
	status_t Clear();
	status_t Print();
	status_t Save(FILE* file);

private:
	static const int32 kMaxRecentApps = 100;
	static const int32 kQualifyingAppFlags = 0;

private:
	friend class TRoster;
		// For loading from disk

	static status_t GetRefForApp(const char *appSig, entry_ref *result);

	std::list<std::string> fAppList;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// When each application was last added (issue #5695): real time in
	// microseconds, keyed by the signature in lower case. An application
	// without a time (from a file of before) answers 0.
	std::map<std::string, bigtime_t> fAppTimes;
	// The file of each application, as the roster registered it, keyed the
	// same way. The registrar (uid 0) reads root's MIME database, while an
	// account's applications leave their app hint in the account's own one
	// (MIMEManager, audit R9), so GetRefForApp() does not find them there.
	std::map<std::string, entry_ref> fAppRefs;
// SPDX-SnippetEnd
};

#endif	// RECENT_APPS_H
