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


#include "Commands.h"
#include "FSUndoRedo.h"
#include "FSUtils.h"

#include <Autolock.h>
#include <Volume.h>
#include <Node.h>
#include <Path.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Directory.h>
#include <dirent.h>
#include <string.h>
#include <syslog.h>

#include <map>
#include <vector>
// SPDX-SnippetEnd


static const int32 kUndoRedoListMaxCount = 20;


namespace BPrivate {

class UndoItem {
	public:
		virtual ~UndoItem() {}

		virtual status_t Undo() = 0;
		virtual status_t Redo() = 0;

		virtual void UpdateEntry(BEntry* /*entry*/, const char* /*name*/) {}
			// updates the name of the target from the source entry "entry"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		virtual void SetDone(const entry_ref& /*source*/, bool /*merged*/) {}
			// the source entry was really copied or moved, or merged
		virtual void AddCreated(const char* /*sourcePath*/,
			const entry_ref& /*target*/) {}
			// a merge put this into a folder that was already there
		virtual bool Prune() { return true; }
			// keeps only what was done; false when nothing is left
		virtual void SetTarget(const entry_ref& /*source*/,
			const entry_ref& /*target*/) {}
			// where the source entry really went
// SPDX-SnippetEnd
};

static BObjectList<UndoItem> sUndoList, sRedoList;
static BLocker sLock("undo");

class UndoItemCopy : public UndoItem {
	public:
		UndoItemCopy(BObjectList<entry_ref, true>* sourceList, BDirectory &target,
			BList* pointList, uint32 moveMode);
		virtual ~UndoItemCopy();

		virtual status_t Undo();
		virtual status_t Redo();
		virtual void UpdateEntry(BEntry* entry, const char* name);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		virtual void SetDone(const entry_ref& source, bool merged);
		virtual void AddCreated(const char* sourcePath,
			const entry_ref& target);
		virtual bool Prune();
// SPDX-SnippetEnd

	private:
		BObjectList<entry_ref, true> fSourceList;
		BObjectList<entry_ref, true> fTargetList;
		entry_ref	fSourceRef, fTargetRef;
		uint32		fMoveMode;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		std::vector<uint8> fState;
		std::vector<MoveBackItem> fCreated;
// SPDX-SnippetEnd
};


class UndoItemMove : public UndoItem {
	public:
		/** source - list of file(s) that were moved.  Assumes ownership.
		 *	origfolder - location it was moved from
		 */
		UndoItemMove(BObjectList<entry_ref, true>* sourceList, BDirectory &target,
			BList* pointList);
		virtual ~UndoItemMove();

		virtual status_t Undo();
		virtual status_t Redo();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		virtual void UpdateEntry(BEntry* entry, const char* name);
		virtual void SetDone(const entry_ref& source, bool merged);
		virtual void AddCreated(const char* sourcePath,
			const entry_ref& target);
		virtual bool Prune();
		virtual void SetTarget(const entry_ref& source,
			const entry_ref& target);
// SPDX-SnippetEnd

	private:
		BObjectList<entry_ref, true> fSourceList;
		entry_ref	fSourceRef, fTargetRef;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BObjectList<entry_ref, true> fTargetList;
		std::vector<uint8> fState;
		std::vector<MoveBackItem> fCreated;
// SPDX-SnippetEnd
};


class UndoItemFolder : public UndoItem {
	public:
		UndoItemFolder(const entry_ref &ref);
			// ref - entry_ref indicating the folder created
		virtual ~UndoItemFolder();

		virtual status_t Undo();
		virtual status_t Redo();

	private:
		// this ref has two different meanings in the different states of
		// this object:
		//  - Undo() - fRef indicates the folder that was created via
		//    FSCreateNewFolderIn(...)
		//  - Redo() - fRef indicates the folder in which
		//    FSCreateNewFolderIn() should be performed
		entry_ref	fRef;
};


class UndoItemFileTemplate : public UndoItem {
	public:
		UndoItemFileTemplate(const entry_ref &fileRef, const entry_ref &templateRef);
		virtual ~UndoItemFileTemplate();

		virtual status_t Undo();
		virtual status_t Redo();

	private:
		entry_ref	fFileRef;
		entry_ref	fTemplateRef;
};


class UndoItemRename : public UndoItem {
	public:
		UndoItemRename(const entry_ref &origRef, const entry_ref &ref);
		UndoItemRename(const BEntry &entry, const char* newName);
		virtual ~UndoItemRename();

		virtual status_t Undo();
		virtual status_t Redo();

	private:
		entry_ref	fRef, fOrigRef;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class UndoItemRenameMany : public UndoItem {
	public:
		virtual ~UndoItemRenameMany();

		void Add(const BEntry &entry, const char* newName);
		bool IsEmpty() const { return fItems.empty(); }

		virtual status_t Undo();
		virtual status_t Redo();

	private:
		status_t _Rename(bool undo);

		// the name before and after; undo and redo go through
		// FSRenameMany(), so a shift or a swap goes back too
		std::vector<std::pair<entry_ref, entry_ref> > fItems;
};


// SPDX-SnippetEnd
class UndoItemRenameVolume : public UndoItem {
	public:
		UndoItemRenameVolume(BVolume &volume, const char* newName);
		virtual ~UndoItemRenameVolume();

		virtual status_t Undo();
		virtual status_t Redo();

	private:
		BVolume	fVolume;
		BString	fOldName, fNewName;
};


//--------------------------


static status_t
ChangeListSource(BObjectList<entry_ref, true> &list, BEntry &entry)
{
	node_ref source;
	if (entry.GetNodeRef(&source) != B_OK)
		return B_ERROR;

	for (int32 index = 0; index < list.CountItems(); index++) {
		entry_ref* ref = list.ItemAt(index);

		ref->device = source.device;
		ref->directory = source.node;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// What became of each item of the source list.
enum {
	kNotDone = 0,
	kDone,
		// copied or moved: Undo takes it back
	kMerged
		// merged into a folder that was there: Undo leaves the folder, Redo
		// merges it again
};


static void
MarkDone(const BObjectList<entry_ref, true>& sources,
	std::vector<uint8>& state, const entry_ref& source, bool merged)
{
	for (int32 index = 0; index < sources.CountItems(); index++) {
		if (*sources.ItemAt(index) == source)
			state[index] = merged ? kMerged : kDone;
	}
}


// Keeps what was done or merged; false when the step holds nothing.
static bool
PruneLists(BObjectList<entry_ref, true>& sources,
	BObjectList<entry_ref, true>& targets, std::vector<uint8>& state,
	const std::vector<MoveBackItem>& created)
{
	for (int32 index = sources.CountItems() - 1; index >= 0; index--) {
		if (state[index] != kNotDone)
			continue;
		delete sources.RemoveItemAt(index);
		delete targets.RemoveItemAt(index);
		state.erase(state.begin() + index);
	}
	return !sources.IsEmpty() || !created.empty();
}
// SPDX-SnippetEnd


static void
AddUndoItem(UndoItem* item)
{
	BAutolock locker(sLock);

	// we have a restricted number of possible undos
	if (sUndoList.CountItems() == kUndoRedoListMaxCount)
		sUndoList.RemoveItem(sUndoList.LastItem());

	sUndoList.AddItem(item, 0);
	sRedoList.MakeEmpty();
}


//	#pragma mark - Undo


Undo::~Undo()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fUndo != NULL && !fUndo->Prune()) {
		delete fUndo;
		fUndo = NULL;
	}
// SPDX-SnippetEnd
	if (fUndo != NULL)
		AddUndoItem(fUndo);
}


void
Undo::UpdateEntry(BEntry* entry, const char* destName)
{
	if (fUndo != NULL)
		fUndo->UpdateEntry(entry, destName);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
Undo::SetDone(const entry_ref& source, bool merged)
{
	if (fUndo != NULL)
		fUndo->SetDone(source, merged);
}


void
Undo::AddCreated(const char* sourcePath, const entry_ref& target)
{
	if (fUndo != NULL)
		fUndo->AddCreated(sourcePath, target);
}


void
Undo::SetTarget(const entry_ref& source, const entry_ref& target)
{
	if (fUndo != NULL)
		fUndo->SetTarget(source, target);
}
// SPDX-SnippetEnd


void
Undo::Remove()
{
	delete fUndo;
	fUndo = NULL;
}


MoveCopyUndo::MoveCopyUndo(BObjectList<entry_ref, true>* sourceList,
	BDirectory &dest, BList* pointList, uint32 moveMode)
{
	if (moveMode == kMoveSelectionTo)
		fUndo = new UndoItemMove(sourceList, dest, pointList);
	else
		fUndo = new UndoItemCopy(sourceList, dest, pointList, moveMode);
}


NewFileTemplateUndo::NewFileTemplateUndo(const entry_ref &fileRef, const entry_ref &templateRef)
{
	fUndo = new UndoItemFileTemplate(fileRef, templateRef);
}


NewFolderUndo::NewFolderUndo(const entry_ref &ref)
{
	fUndo = new UndoItemFolder(ref);
}


RenameUndo::RenameUndo(BEntry &entry, const char* newName)
{
	fUndo = new UndoItemRename(entry, newName);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
RenameManyUndo::RenameManyUndo()
{
	fUndo = new UndoItemRenameMany();
}


void
RenameManyUndo::Add(const BEntry &entry, const char* newName)
{
	if (fUndo != NULL)
		static_cast<UndoItemRenameMany*>(fUndo)->Add(entry, newName);
}
// SPDX-SnippetEnd


RenameVolumeUndo::RenameVolumeUndo(BVolume &volume, const char* newName)
{
	fUndo = new UndoItemRenameVolume(volume, newName);
}


//	#pragma mark - UndoItemCopy


UndoItemCopy::UndoItemCopy(BObjectList<entry_ref, true>* sourceList,
	BDirectory &target, BList* /*pointList*/, uint32 moveMode)
	:
	fSourceList(*sourceList),
	fTargetList(*sourceList),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fMoveMode(moveMode),
	fState(sourceList->CountItems(), kNotDone)
// SPDX-SnippetEnd
{
	BEntry entry(sourceList->ItemAt(0));

	BEntry sourceEntry;
	entry.GetParent(&sourceEntry);
	sourceEntry.GetRef(&fSourceRef);

	BEntry targetEntry;
	target.GetEntry(&targetEntry);
	targetEntry.GetRef(&fTargetRef);
	ChangeListSource(fTargetList, targetEntry);
}


UndoItemCopy::~UndoItemCopy()
{
}


status_t
UndoItemCopy::Undo()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The copies go to the Trash, not deleted for good: a copy may have
	// been changed since. Only what this copy made goes: the items it
	// copied, and what it put into folders that were already there (A1).
	BObjectList<entry_ref, true>* list = new BObjectList<entry_ref, true>;
	for (int32 index = 0; index < fTargetList.CountItems(); index++) {
		if (fState[index] == kDone)
			list->AddItem(new entry_ref(*fTargetList.ItemAt(index)));
	}
	for (size_t index = 0; index < fCreated.size(); index++)
		list->AddItem(new entry_ref(fCreated[index].current));
	FSMoveToFolder(list, NULL, FSUndoMoveMode(kMoveSelectionTo), NULL);
// SPDX-SnippetEnd
	return B_OK;
}


status_t
UndoItemCopy::Redo()
{
	FSMoveToFolder(new BObjectList<entry_ref, true>(fSourceList),
		new BEntry(&fTargetRef), FSUndoMoveMode(fMoveMode), NULL);

	return B_OK;
}


void
UndoItemCopy::UpdateEntry(BEntry* entry, const char* name)
{
	entry_ref changedRef;
	if (entry->GetRef(&changedRef) != B_OK)
		return;

	for (int32 index = 0; index < fSourceList.CountItems(); index++) {
		entry_ref* ref = fSourceList.ItemAt(index);
		if (changedRef != *ref)
			continue;

		ref = fTargetList.ItemAt(index);
		ref->set_name(name);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
UndoItemCopy::SetDone(const entry_ref& source, bool merged)
{
	MarkDone(fSourceList, fState, source, merged);
}


void
UndoItemCopy::AddCreated(const char* sourcePath, const entry_ref& target)
{
	MoveBackItem item;
	item.current = target;
	item.originalPath = sourcePath;
	fCreated.push_back(item);
}


bool
UndoItemCopy::Prune()
{
	return PruneLists(fSourceList, fTargetList, fState, fCreated);
}
// SPDX-SnippetEnd


//	#pragma mark - UndoItemMove


UndoItemMove::UndoItemMove(BObjectList<entry_ref, true>* sourceList,
	BDirectory &target, BList* /*pointList*/)
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSourceList(*sourceList),
	fTargetList(*sourceList),
	fState(sourceList->CountItems(), kNotDone)
// SPDX-SnippetEnd
{
	BEntry entry(sourceList->ItemAt(0));
	BEntry source;
	entry.GetParent(&source);
	source.GetRef(&fSourceRef);

	BEntry targetEntry;
	target.GetEntry(&targetEntry);
	targetEntry.GetRef(&fTargetRef);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ChangeListSource(fTargetList, targetEntry);
// SPDX-SnippetEnd
}


UndoItemMove::~UndoItemMove()
{
}


status_t
UndoItemMove::Undo()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Only what was moved, back to where it was and under its own name
	// (Keep both and Trash gave it another, #4931, D2), and what a merge
	// put into a folder that was already there (A1).
	std::vector<MoveBackItem>* items = new std::vector<MoveBackItem>;
	for (int32 index = 0; index < fTargetList.CountItems(); index++) {
		if (fState[index] != kDone)
			continue;
		BPath original(fSourceList.ItemAt(index));
		if (original.InitCheck() != B_OK)
			continue;
		MoveBackItem item;
		item.current = *fTargetList.ItemAt(index);
		item.originalPath = original.Path();
		items->push_back(item);
	}
	items->insert(items->end(), fCreated.begin(), fCreated.end());
	FSMoveBack(items);
// SPDX-SnippetEnd

	return B_OK;
}


status_t
UndoItemMove::Redo()
{
	// FSMoveToFolder() owns its arguments
	FSMoveToFolder(new BObjectList<entry_ref, true>(fSourceList),
		new BEntry(&fTargetRef), FSUndoMoveMode(kMoveSelectionTo), NULL);

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
UndoItemMove::UpdateEntry(BEntry* entry, const char* name)
{
	entry_ref changedRef;
	if (entry->GetRef(&changedRef) != B_OK)
		return;

	for (int32 index = 0; index < fSourceList.CountItems(); index++) {
		if (changedRef == *fSourceList.ItemAt(index))
			fTargetList.ItemAt(index)->set_name(name);
	}
}


void
UndoItemMove::SetDone(const entry_ref& source, bool merged)
{
	MarkDone(fSourceList, fState, source, merged);
}


void
UndoItemMove::AddCreated(const char* sourcePath, const entry_ref& target)
{
	MoveBackItem item;
	item.current = target;
	item.originalPath = sourcePath;
	fCreated.push_back(item);
}


bool
UndoItemMove::Prune()
{
	return PruneLists(fSourceList, fTargetList, fState, fCreated);
}


void
UndoItemMove::SetTarget(const entry_ref& source, const entry_ref& target)
{
	for (int32 index = 0; index < fSourceList.CountItems(); index++) {
		if (*fSourceList.ItemAt(index) == source)
			*fTargetList.ItemAt(index) = target;
	}
}
// SPDX-SnippetEnd


//	#pragma mark - UndoItemFileTemplate


UndoItemFileTemplate::UndoItemFileTemplate(const entry_ref &fileRef, const entry_ref &templateRef)
	:
	fFileRef(fileRef),
	fTemplateRef(templateRef)
{
}


UndoItemFileTemplate::~UndoItemFileTemplate()
{
}


status_t
UndoItemFileTemplate::Undo()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// in its own thread: a delete waits in the copy queue (#4931, A21)
	FSDelete(new entry_ref(fFileRef), true, false);
// SPDX-SnippetEnd
	return B_OK;
}


status_t
UndoItemFileTemplate::Redo()
{
	return FSCreateNewFileTemplate(&fFileRef, &fTemplateRef);
}


//	#pragma mark -


UndoItemFolder::UndoItemFolder(const entry_ref &ref)
	:
	fRef(ref)
{
}


UndoItemFolder::~UndoItemFolder()
{
}


status_t
UndoItemFolder::Undo()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// in its own thread: a delete waits in the copy queue (#4931, A21)
	FSDelete(new entry_ref(fRef), true, false);
// SPDX-SnippetEnd
	return B_OK;
}


status_t
UndoItemFolder::Redo()
{
	return FSCreateNewFolder(&fRef);
}


//	#pragma mark -


UndoItemRename::UndoItemRename(const entry_ref &origRef, const entry_ref &ref)
	:
	fRef(ref),
	fOrigRef(origRef)
{
}


UndoItemRename::UndoItemRename(const BEntry &entry, const char* newName)
{
	entry.GetRef(&fOrigRef);

	fRef = fOrigRef;
	fRef.set_name(newName);
}


UndoItemRename::~UndoItemRename()
{
}


status_t
UndoItemRename::Undo()
{
	BEntry entry(&fRef, false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// also a name that only differs in case on FAT (#4935, O4)
	return FSRenameEntry(entry, fOrigRef.name);
// SPDX-SnippetEnd
}


status_t
UndoItemRename::Redo()
{
	BEntry entry(&fOrigRef, false);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	return FSRenameEntry(entry, fRef.name);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static bool has_exact_entry(BDirectory& folder, const char* name,
	const node_ref& node);


status_t
FSRenameEntry(BEntry& entry, const char* name)
{
	entry_ref ref;
	status_t status = entry.GetRef(&ref);
	if (status != B_OK)
		return status;
	if (strcmp(ref.name, name) == 0)
		return B_OK;

	BDirectory folder;
	BEntry existing;
	node_ref own;
	node_ref existingNode;
	if (entry.GetNodeRef(&own) != B_OK || entry.GetParent(&folder) != B_OK
		|| folder.FindEntry(name, &existing) != B_OK
		|| existing.GetNodeRef(&existingNode) != B_OK
		|| existingNode != own) {
		return entry.Rename(name);
	}

	// The new name finds this same file: a file system that ignores case,
	// such as FAT. Nothing else can be in the way, so the rename may pass
	// over it; FAT changes the case in place. A temporary name is only the
	// fallback: on FAT the new name still finds the file after that first
	// step, and the second step was refused as "already exists".
	// A second link to the same file under another name (on a disk that
	// keeps case) is found the same way, and a rename onto it succeeds
	// without changing anything: only the names in the folder tell.
	status = entry.Rename(name, true);
	if (status == B_OK && has_exact_entry(folder, name, own)
		&& !has_exact_entry(folder, ref.name, own)) {
		return B_OK;
	}
	if (status == B_OK) {
		// the entry is still the file under its old name
		entry.SetTo(&ref);
	}

	BString temp;
	for (int32 i = 0; i < 100; i++) {
		temp.SetToFormat(".r5-rename-%" B_PRId32 "-%" B_PRId32 ".tmp",
			find_thread(NULL), i);
		if (!folder.Contains(temp.String()))
			break;
		temp = "";
	}
	if (temp.IsEmpty())
		return B_FILE_EXISTS;

	status = entry.Rename(temp.String());
	if (status != B_OK) {
		syslog(LOG_WARNING, "Tracker: could not rename \"%s\" to \"%s\" on the way"
			" to \"%s\": %s", ref.name, temp.String(), name, strerror(status));
		return status;
	}

	status = entry.Rename(name);
	if (status != B_OK) {
		syslog(LOG_WARNING, "Tracker: could not rename \"%s\" to \"%s\": %s",
			temp.String(), name, strerror(status));
		entry.Rename(ref.name);
	}
	return status;
}


// Whether the folder holds an entry spelled exactly "name" for this node, as
// read from the folder itself: a BEntry keeps the name it was given.
static bool
has_exact_entry(BDirectory& folder, const char* name, const node_ref& node)
{
	// many names per call, not one: this runs for every rename that only
	// changes case
	folder.Rewind();
	uint64 buffer[8192 / sizeof(uint64)];
	int32 count;
	while ((count = folder.GetNextDirents((dirent*)buffer, sizeof(buffer)))
			> 0) {
		dirent* entry = (dirent*)buffer;
		for (int32 i = 0; i < count; i++) {
			if (entry->d_ino == node.node && strcmp(entry->d_name, name) == 0)
				return true;
			entry = (dirent*)((uint8*)entry + entry->d_reclen);
		}
	}
	return false;
}


// A name in the folder of `ref` that is not taken, for a step on the way.
static status_t
free_temporary_name(const entry_ref& ref, BString& temp)
{
	BDirectory folder;
	node_ref folderNode;
	folderNode.device = ref.device;
	folderNode.node = ref.directory;
	status_t status = folder.SetTo(&folderNode);
	if (status != B_OK)
		return status;

	for (int32 i = 0; i < 100; i++) {
		temp.SetToFormat(".r5-rename-%" B_PRId32 "-%" B_PRId32 ".tmp",
			find_thread(NULL), i);
		if (!folder.Contains(temp.String()))
			return B_OK;
	}
	temp = "";
	return B_FILE_EXISTS;
}


// The key of a name in a folder, without case.
static BString
rename_key(const entry_ref& folderOf, const char* name)
{
	BString key;
	key.SetToFormat("%" B_PRIdDEV ":%" B_PRIdINO ":", folderOf.device,
		folderOf.directory);
	BString lower(name);
	lower.ToLower();
	key << lower;
	return key;
}


void
FSRenameMany(std::vector<RenameManyItem>& items)
{
	const int32 count = (int32)items.size();
	std::vector<entry_ref> current(count);
	std::map<BString, int32> holder;
		// a name in a folder -> the item that has it now
	for (int32 i = 0; i < count; i++) {
		current[i] = items[i].from;
		items[i].status = B_OK;
		holder[rename_key(current[i], current[i].name)] = i;
	}

	// The item that has the name item i wants: it goes first. A file that
	// keeps its name blocks nothing.
	std::vector<int32> blocker(count, -1);
	for (int32 i = 0; i < count; i++) {
		if (items[i].to == current[i].name)
			continue;
		std::map<BString, int32>::iterator found
			= holder.find(rename_key(current[i], items[i].to.String()));
		if (found != holder.end() && found->second != i
			&& items[found->second].to != current[found->second].name) {
			blocker[i] = found->second;
		}
	}

	std::vector<bool> done(count, false);
	std::vector<bool> onPath(count, false);
	for (int32 start = 0; start < count; start++) {
		if (done[start])
			continue;

		// follow what has to go first, up to the end of the chain or back
		// to an item on it (a cycle)
		std::vector<int32> path;
		int32 next = start;
		while (next >= 0 && !done[next] && !onPath[next]) {
			onPath[next] = true;
			path.push_back(next);
			next = blocker[next];
		}

		if (next >= 0 && onPath[next]) {
			// a cycle: the first of it steps aside to a temporary name
			BString temp;
			status_t status = free_temporary_name(current[next], temp);
			if (status == B_OK) {
				BEntry entry(&current[next]);
				status = entry.Rename(temp.String());
				if (status == B_OK)
					current[next].set_name(temp.String());
			}
			if (status != B_OK) {
				syslog(LOG_WARNING, "Tracker: could not rename \"%s\" to a "
					"temporary name: %s", current[next].name,
					strerror(status));
			}
		}

		// the last of the path first: its new name is free now
		for (int32 i = (int32)path.size() - 1; i >= 0; i--) {
			int32 item = path[i];
			onPath[item] = false;
			done[item] = true;
			if (items[item].to == current[item].name)
				continue;
			BEntry entry(&current[item]);
			status_t status = entry.InitCheck();
			if (status == B_OK)
				status = FSRenameEntry(entry, items[item].to.String());
			items[item].status = status;
			if (status != B_OK && strcmp(current[item].name,
					items[item].from.name) != 0) {
				// it stepped aside for a cycle: its old name back
				BEntry(&current[item]).Rename(items[item].from.name);
			}
		}
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - UndoItemRenameMany


UndoItemRenameMany::~UndoItemRenameMany()
{
}


void
UndoItemRenameMany::Add(const BEntry &entry, const char* newName)
{
	entry_ref before;
	if (entry.GetRef(&before) != B_OK)
		return;
	entry_ref after(before);
	after.set_name(newName);
	fItems.push_back(std::make_pair(before, after));
}


status_t
UndoItemRenameMany::_Rename(bool undo)
{
	std::vector<RenameManyItem> renames(fItems.size());
	for (size_t i = 0; i < fItems.size(); i++) {
		renames[i].from = undo ? fItems[i].second : fItems[i].first;
		renames[i].to = undo ? fItems[i].first.name : fItems[i].second.name;
	}
	FSRenameMany(renames);

	status_t result = B_OK;
	for (size_t i = 0; i < renames.size(); i++) {
		if (renames[i].status != B_OK)
			result = renames[i].status;
	}
	return result;
}


status_t
UndoItemRenameMany::Undo()
{
	return _Rename(true);
}


status_t
UndoItemRenameMany::Redo()
{
	return _Rename(false);
}


// SPDX-SnippetEnd
//	#pragma mark - UndoItemRenameVolume


UndoItemRenameVolume::UndoItemRenameVolume(BVolume &volume,
	const char* newName)
	:
	fVolume(volume),
	fNewName(newName)
{
	char* buffer = fOldName.LockBuffer(B_FILE_NAME_LENGTH);
	if (buffer != NULL) {
		fVolume.GetName(buffer);
		fOldName.UnlockBuffer();
	}
}


UndoItemRenameVolume::~UndoItemRenameVolume()
{
}


status_t
UndoItemRenameVolume::Undo()
{
	return fVolume.SetName(fOldName.String());
}


status_t
UndoItemRenameVolume::Redo()
{
	return fVolume.SetName(fNewName.String());
}


//	#pragma mark - FSUndo() and FSRedo() functions


void
FSUndo()
{
	BAutolock locker(sLock);

	UndoItem* undoItem = sUndoList.FirstItem();
	if (undoItem == NULL)
		return;

	undoItem->Undo();
		// ToDo: evaluate return code

	sUndoList.RemoveItem(undoItem);

	if (sRedoList.CountItems() == kUndoRedoListMaxCount)
		sRedoList.RemoveItem(sRedoList.LastItem());

	sRedoList.AddItem(undoItem, 0);
}


void
FSRedo()
{
	BAutolock locker(sLock);

	UndoItem* undoItem = sRedoList.FirstItem();
	if (undoItem == NULL)
		return;

	undoItem->Redo();
		// ToDo: evaluate return code

	sRedoList.RemoveItem(undoItem);

	if (sUndoList.CountItems() == kUndoRedoListMaxCount)
		sUndoList.RemoveItem(sUndoList.LastItem());

	sUndoList.AddItem(undoItem, 0);
}

}	// namespace BPrivate
