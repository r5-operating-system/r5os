/*
 * Copyright (C) 2010 Stephan Aßmus <superstippi@gmx.de>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef BROWSING_HISTORY_H
#define BROWSING_HISTORY_H

#include "DateTime.h"
#include <List.h>
#include <Locker.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
#include <String.h>

#include "HashMap.h"
#include "HashString.h"
// SPDX-SnippetEnd

class BFile;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
class BPath;
// SPDX-SnippetEnd


class BrowsingHistoryItem {
public:
								BrowsingHistoryItem(const BString& url);
								BrowsingHistoryItem(
									const BrowsingHistoryItem& other);
								BrowsingHistoryItem(const BMessage* archive);
								~BrowsingHistoryItem();

			status_t			Archive(BMessage* archive) const;

			BrowsingHistoryItem& operator=(const BrowsingHistoryItem& other);

			bool				operator==(
									const BrowsingHistoryItem& other) const;
			bool				operator!=(
									const BrowsingHistoryItem& other) const;
			bool				operator<(
									const BrowsingHistoryItem& other) const;
			bool				operator<=(
									const BrowsingHistoryItem& other) const;
			bool				operator>(
									const BrowsingHistoryItem& other) const;
			bool				operator>=(
									const BrowsingHistoryItem& other) const;

			const BString&		URL() const { return fURL; }
			const BDateTime&	DateTime() const { return fDateTime; }
			uint32				InvokationCount() const {
									return fInvokationCount; }
			void				Invoked();

private:
			BString				fURL;
			BDateTime			fDateTime;
			uint32				fInvokationCount;
};


class BrowsingHistory : public BLocker {
public:
	static	BrowsingHistory*	DefaultInstance();

			bool				AddItem(const BrowsingHistoryItem& item);

	// Should Lock() the object when using these in some loop or so:
			int32				CountItems() const;
			BrowsingHistoryItem	HistoryItemAt(int32 index) const;
			void				Clear();

			void				SetMaxHistoryItemAge(int32 days);
			int32				MaxHistoryItemAge() const;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	// Writes the history to disk if a save is pending. Called by the
	// application when it receives MSG_SAVE_BROWSING_HISTORY.
			void				SaveIfNeeded();
	// SPDX-SnippetEnd

private:
								BrowsingHistory();
	virtual						~BrowsingHistory();

			void				_Clear();
			bool				_AddItem(const BrowsingHistoryItem& item,
									bool invoke);

			void				_LoadSettings();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Alan Shearer
			// SPDX-License-Identifier: MIT
			void				_ScheduleSave();
			// SPDX-SnippetEnd
			void				_SaveSettings();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Alan Shearer
			// SPDX-License-Identifier: MIT
			bool				_SettingsPath(BPath& path) const;
			// SPDX-SnippetEnd
			bool				_OpenSettingsFile(BFile& file, uint32 mode);

private:
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 Alan Shearer
	// SPDX-License-Identifier: MIT
	typedef HashMap<HashString, BrowsingHistoryItem*> ItemMap;
	// SPDX-SnippetEnd

			BList				fHistoryItems;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Alan Shearer
			// SPDX-License-Identifier: MIT
			ItemMap				fItemsByURL;
			// SPDX-SnippetEnd
			int32				fMaxHistoryItemAge;

	static	BrowsingHistory		sDefaultInstance;
			bool				fSettingsLoaded;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 Alan Shearer
			// SPDX-License-Identifier: MIT
			bool				fSaveScheduled;
			// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Alan Shearer
// SPDX-License-Identifier: MIT
// Sent to be_app to write out pending history changes.
static const uint32 MSG_SAVE_BROWSING_HISTORY = 'svbh';
// SPDX-SnippetEnd


#endif // BROWSING_HISTORY_H

