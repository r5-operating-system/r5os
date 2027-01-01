/*
 * Copyright 2003-2008 Haiku Inc. All rights reserved.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		Jérôme Duval
 *		Oliver Ruiz Dorantes
 *		Atsushi Takamatsu
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef SOUND_EVENT_LIST_H
#define SOUND_EVENT_LIST_H


#include <ColumnListView.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
// SPDX-SnippetEnd
#include <String.h>


enum {
	kEventColumn,
	kSoundColumn,
};


class SoundEventRow : public BRow {
public:
								SoundEventRow(const char* event_name,
									const char* path);
	virtual						~SoundEventRow();

			const char*			Name() const { return fName.String(); }
			const char*			Path() const { return fPath.String(); }
			void				SetPath(const char* path);

private:
			BString				fName;
			BString				fPath;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Sent to the target when the selection changes: "name" and "path" (empty
// for none) of the selected event.
enum {
	kMsgSoundEventSelected = 'sdEs'
};
// SPDX-SnippetEnd


class SoundEventList : public BColumnListView {
public:
								SoundEventList(const char* name = "EventList");
	virtual						~SoundEventList();
			void				RemoveAll();
			void				SetType(const char* type);
			void				SetPath(const char* path);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The selection goes to the target of BInvoker::SetTarget().
			// Sets the file of the event called name, selected or not.
			void				SetPathFor(const char* name, const char* path);
			SoundEventRow*		RowFor(const char* name);
// SPDX-SnippetEnd

protected:
	virtual	void				SelectionChanged();

private:
			char*				fType;
};


#endif	// SOUND_EVENT_LIST_H
