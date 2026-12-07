/*
Open Tracker License

Terms and Conditions

Copyright (c) 1991-2000, Be Incorporated. All rights reserved.

Permission is hereby granted, free of charge, to any person obtaining a copy of
this software and associated documentation files (the "Software"), to deal in
the Software without restriction, including without limitation the rights to
use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies
of the Software, and to permit persons to whom the Software is furnished to do
so, subject to the following conditions:

The above copyright notice and this permission notice applies to all licensees
and shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF TITLE, MERCHANTABILITY,
FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
BE INCORPORATED BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN
AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF, OR IN CONNECTION
WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE.

Except as contained in this notice, the name of Be Incorporated shall not be
used in advertising or otherwise to promote the sale, use or other dealings in
this Software without prior written authorization from Be Incorporated.

Tracker(TM), Be(R), BeOS(R), and BeIA(TM) are trademarks or registered trademarks
of Be Incorporated in the United States and other countries. Other brand product
names are registered trademarks or trademarks of their respective holders.
All rights reserved.
*/
#ifndef _FS_UNDO_REDO_H
#define _FS_UNDO_REDO_H


#include <Entry.h>
#include <ObjectList.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <String.h>

#include <vector>
// SPDX-SnippetEnd


namespace BPrivate {

static const uint32_t kUndoOperation = 'U' << 24;
static const uint32_t kDoOperation = 'T' << 24;

class UndoItem;

class Undo {
	public:
		~Undo();
		void UpdateEntry(BEntry* entry, const char* destName);
		void Remove();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Marks the item from the source list that was really copied or
		// moved. A move or copy keeps only those in its undo step, and
		// keeps no undo step when none was done. A folder that was merged
		// into one that was already there is `merged`: Undo leaves that
		// folder, and takes back only what the merge put into it.
		void SetDone(const entry_ref& source, bool merged = false);
		// A file or folder a merge put into a folder that was already
		// there (#4931, A1): where it was before, and where it is now.
		void AddCreated(const char* sourcePath, const entry_ref& target);
		// `source` of the list is now at `target`: where a same-disk move or
		// the Trash really put it, under the name it got (#4935, F1, F3).
		void SetTarget(const entry_ref& source, const entry_ref& target);
// SPDX-SnippetEnd

	protected:
		UndoItem* fUndo;
};


class MoveCopyUndo : public Undo {
	public:
		MoveCopyUndo(BObjectList<entry_ref, true>* sourceList, BDirectory &dest,
			BList* pointList, uint32 moveMode);
};


class NewFileTemplateUndo : public Undo {
	public:
		NewFileTemplateUndo(const entry_ref &fileRef, const entry_ref &templateRef);
};


class NewFolderUndo : public Undo {
	public:
		NewFolderUndo(const entry_ref &ref);
};


class RenameUndo : public Undo {
	public:
		RenameUndo(BEntry &entry, const char* newName);
};


class RenameVolumeUndo : public Undo {
	public:
		RenameVolumeUndo(BVolume &volume, const char* newName);
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Many renames as one undo step (renaming many files at once,
// TRACKER-2027.md, 3b). Add() each file before it is renamed.
class RenameManyUndo : public Undo {
	public:
		RenameManyUndo();
		void Add(const BEntry &entry, const char* newName);
};
// SPDX-SnippetEnd


static
inline bool FSIsUndoMoveMode(uint32 moveMode)
{
	return (moveMode & 0xFF000000) == kUndoOperation;
}


static
inline uint32 FSUndoMoveMode(uint32 moveMode)
{
	return (moveMode & 0x00FFFFFF) | kUndoOperation;
}


static
inline uint32 FSMoveMode(uint32 moveMode)
{
	return (moveMode & 0x00FFFFFF) | kDoOperation;
}


extern void FSUndo();
extern void FSRedo();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Undo of a move (#4931, A1, D2): every item goes back to the path it had,
// under its own name, in one thread. A folder on the way that is gone is
// made again; a name that is taken meanwhile gets " copy". Takes `items`.
struct MoveBackItem {
	entry_ref	current;
	BString		originalPath;
};
extern void FSMoveBack(std::vector<MoveBackItem>* items);
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Renames `entry` in its folder. A name that only differs in case on FAT
// or exFAT is found as the entry itself, and BEntry::Rename() without
// clobber refuses it; that one goes through a free temporary name, and if
// the last step fails the old name comes back (#4935, O4).
status_t FSRenameEntry(BEntry& entry, const char* name);

// One file of FSRenameMany(): the file now, its new name in the same folder,
// and the result.
struct RenameManyItem {
	entry_ref	from;
	BString		to;
	status_t	status;
};

// Renames many files in an order in which a name is freed before it is
// taken: for a -> b and b -> c, b is renamed first. A cycle (a <-> b) goes
// through one temporary name. Names are compared without case, so a file
// system that ignores case is ordered the same way. Each item gets its own
// result; one that fails does not stop the others.
void FSRenameMany(std::vector<RenameManyItem>& items);
// SPDX-SnippetEnd

}	// namespace BPrivate

#endif	// _FS_UNDO_REDO_H
