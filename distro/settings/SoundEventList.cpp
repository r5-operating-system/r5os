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
#include "SoundEventList.h"

#include <Catalog.h>
#include <ColumnTypes.h>
#include <Entry.h>
#include <Locale.h>
#include <MediaFiles.h>
#include <Path.h>
#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <string.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: Sound"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The names of the events that Haiku's media server and R5's programs
// register (MediaSounds.h, add_system_beep_event()), so they are in the
// catalog. A name not here is shown as the program registered it.
static const char* kEventNames[] = {
	B_TRANSLATE_MARK("Beep"),
	B_TRANSLATE_MARK("Startup"),
	B_TRANSLATE_MARK("Information alert"),
	B_TRANSLATE_MARK("Important alert"),
	B_TRANSLATE_MARK("Error alert"),
	B_TRANSLATE_MARK("Key down"),
	B_TRANSLATE_MARK("Key repeat"),
	B_TRANSLATE_MARK("Key up"),
	B_TRANSLATE_MARK("Mouse down"),
	B_TRANSLATE_MARK("Mouse up"),
	B_TRANSLATE_MARK("Window activated"),
	B_TRANSLATE_MARK("Window close"),
	B_TRANSLATE_MARK("Window minimized"),
	B_TRANSLATE_MARK("Window open"),
	B_TRANSLATE_MARK("Window restored"),
	B_TRANSLATE_MARK("Window zoomed"),
	B_TRANSLATE_MARK("New E-mail"),
	B_TRANSLATE_MARK("Battery low"),
	B_TRANSLATE_MARK("Battery critical"),
	B_TRANSLATE_MARK("Battery charged"),
	B_TRANSLATE_MARK("Notification information"),
	B_TRANSLATE_MARK("Notification important"),
	B_TRANSLATE_MARK("Notification error"),
	B_TRANSLATE_MARK("Notification progress"),
};


static const char*
event_label(const char* name)
{
	for (size_t i = 0; i < B_COUNT_OF(kEventNames); i++) {
		if (strcmp(name, kEventNames[i]) == 0)
			return B_TRANSLATE_NOCOLLECT(kEventNames[i]);
	}
	return name;
}
// SPDX-SnippetEnd


SoundEventRow::SoundEventRow(const char* name, const char* path)
	:
	BRow(),
	fName(name)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	SetField(new BStringField(event_label(name)), kEventColumn);
	// SPDX-SnippetEnd
	SetPath(path);
}


SoundEventRow::~SoundEventRow()
{
}


void
SoundEventRow::SetPath(const char* _path)
{
	fPath = _path;
	BPath path(_path);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool none = _path == NULL || _path[0] == '\0';
	SetField(new BStringField(none ? B_TRANSLATE("<none>") : path.Leaf()),
		kSoundColumn);
	// SPDX-SnippetEnd
}


SoundEventList::SoundEventList(const char* name)
	:
	BColumnListView(name, B_NAVIGABLE, B_PLAIN_BORDER, true),
	fType(NULL)
{
	AddColumn(new BStringColumn(B_TRANSLATE("Event"), 180, 50, 500,
		B_TRUNCATE_MIDDLE), kEventColumn);
	AddColumn(new BStringColumn(B_TRANSLATE("Sound"), 130, 50, 500,
		B_TRUNCATE_END), kSoundColumn);
}


SoundEventList::~SoundEventList()
{
	RemoveAll();
	free(fType);
}


void
SoundEventList::SetType(const char* type)
{
	RemoveAll();
	BMediaFiles mfiles;
	mfiles.RewindRefs(type);
	free(fType);
	fType = strdup(type);

	BString name;
	entry_ref ref;
	while (mfiles.GetNextRef(&name,&ref) == B_OK) {
		BPath path(&ref);
		if (path.InitCheck() != B_OK || ref.name == NULL
			|| strcmp(ref.name, "") == 0)
			AddRow(new SoundEventRow(name.String(), NULL));
		else
			AddRow(new SoundEventRow(name.String(), path.Path()));
	}

	ResizeAllColumnsToPreferred();
}


void
SoundEventList::RemoveAll()
{
	BRow* row;
	while ((row = RowAt((int32)0, NULL)) != NULL) {
		RemoveRow(row);
		delete row;
	}
}


void
SoundEventList::SelectionChanged()
{
	BColumnListView::SelectionChanged();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The page shows the file of the selected event under the list. A file
	// that is gone is shown as none; the media server keeps the entry, so a
	// file put back plays again (Sounds removed it and showed an alert).
	BMessage message(kMsgSoundEventSelected);
	SoundEventRow* row = (SoundEventRow*)CurrentSelection();
	if (row != NULL) {
		entry_ref ref;
		BString path;
		if (BMediaFiles().GetRefFor(fType, row->Name(), &ref) == B_OK) {
			BEntry entry(&ref);
			BPath filePath;
			if (entry.Exists() && entry.GetPath(&filePath) == B_OK)
				path = filePath.Path();
		}
		if (path != row->Path()) {
			row->SetPath(path.String());
			UpdateRow(row);
		}
		message.AddString("name", row->Name());
		message.AddString("path", path);
	}
	Messenger().SendMessage(&message);
	// SPDX-SnippetEnd
}


void
SoundEventList::SetPath(const char* path)
{
	SoundEventRow* row = (SoundEventRow*)CurrentSelection();
	if (row != NULL) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		SetPathFor(row->Name(), path);
		// SPDX-SnippetEnd
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	As Sounds' HEventList::SetPath(): the media server keeps the file of the
	event; an empty ref (no path) means no sound.
*/
void
SoundEventList::SetPathFor(const char* name, const char* path)
{
	SoundEventRow* row = RowFor(name);
	if (row == NULL || fType == NULL)
		return;

	entry_ref ref;
	if (path != NULL && path[0] != '\0') {
		BEntry entry(path);
		entry.GetRef(&ref);
	}
	BMediaFiles().SetRefFor(fType, row->Name(), ref);

	row->SetPath(path);
	UpdateRow(row);
}


SoundEventRow*
SoundEventList::RowFor(const char* name)
{
	for (int32 i = 0; i < CountRows(); i++) {
		SoundEventRow* row = (SoundEventRow*)RowAt(i);
		if (row != NULL && strcmp(row->Name(), name) == 0)
			return row;
	}
	return NULL;
}
// SPDX-SnippetEnd
