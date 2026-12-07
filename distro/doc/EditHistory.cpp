/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/EditHistory.h>

#include <document/Document.h>
#include <document/DocumentEdit.h>

#include <new>
#include <vector>


namespace BDocumentKit {


struct BEditHistory::Data {
	std::vector<BDocumentEdit*>	edits;
	// The edits [0, done) are applied, the rest can be redone.
	int32						done;
	// `done` when the document was saved; -1 when that state is gone.
	int32						saved;
	bool						mayMerge;

	void DropRedo()
	{
		for (size_t i = done; i < edits.size(); i++)
			delete edits[i];
		edits.resize(done);
		if (saved > done)
			saved = -1;
	}
};


BEditHistory::BEditHistory()
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData != NULL) {
		fData->done = 0;
		fData->saved = 0;
		fData->mayMerge = false;
	}
}


BEditHistory::~BEditHistory()
{
	Clear();
	delete fData;
}


status_t
BEditHistory::Do(BDocument* document, BDocumentEdit* edit)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL || document == NULL || edit == NULL) {
			delete edit;
			return B_BAD_VALUE;
		}
		status_t status = edit->Do(document);
		if (status != B_OK) {
			delete edit;
			return status;
		}
		fData->DropRedo();
		// Merging into the saved step would lose the saved state.
		if (fData->mayMerge && fData->done > 0 && fData->saved != fData->done
			&& fData->edits[fData->done - 1]->Merge(edit)) {
			delete edit;
		} else {
			fData->edits.push_back(edit);
			fData->done++;
		}
		fData->mayMerge = true;
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


status_t
BEditHistory::Undo(BDocument* document, document_range* selection)
{
	document_extent extent;
	status_t status = Undo(document, &extent);
	if (status == B_OK && selection != NULL) {
		selection->start.section = extent.start.section;
		selection->start.block = extent.start.block;
		selection->start.offset = extent.start.offset;
		selection->end.section = extent.end.section;
		selection->end.block = extent.end.block;
		selection->end.offset = extent.end.offset;
	}
	return status;
}


status_t
BEditHistory::Redo(BDocument* document, document_range* selection)
{
	document_extent extent;
	status_t status = Redo(document, &extent);
	if (status == B_OK && selection != NULL) {
		selection->start.section = extent.start.section;
		selection->start.block = extent.start.block;
		selection->start.offset = extent.start.offset;
		selection->end.section = extent.end.section;
		selection->end.block = extent.end.block;
		selection->end.offset = extent.end.offset;
	}
	return status;
}


status_t
BEditHistory::UndoStep(BDocument* document)
{
	return Undo(document, static_cast<document_extent*>(NULL));
}


status_t
BEditHistory::RedoStep(BDocument* document)
{
	return Redo(document, static_cast<document_extent*>(NULL));
}


status_t
BEditHistory::Undo(BDocument* document, document_extent* selection)
{
	if (!CanUndo())
		return B_NOT_ALLOWED;
	BDocumentEdit* edit = fData->edits[fData->done - 1];
	status_t status = edit->Undo(document);
	if (status != B_OK)
		return status;
	fData->done--;
	fData->mayMerge = false;
	if (selection != NULL)
		*selection = edit->ExtentBefore();
	return B_OK;
}


status_t
BEditHistory::Redo(BDocument* document, document_extent* selection)
{
	if (!CanRedo())
		return B_NOT_ALLOWED;
	BDocumentEdit* edit = fData->edits[fData->done];
	status_t status = edit->Do(document);
	if (status != B_OK)
		return status;
	fData->done++;
	fData->mayMerge = false;
	if (selection != NULL)
		*selection = edit->ExtentAfter();
	return B_OK;
}


bool
BEditHistory::CanUndo() const
{
	return fData != NULL && fData->done > 0;
}


bool
BEditHistory::CanRedo() const
{
	return fData != NULL && fData->done < (int32)fData->edits.size();
}


const BDocumentEdit*
BEditHistory::UndoEdit() const
{
	return CanUndo() ? fData->edits[fData->done - 1] : NULL;
}


const BDocumentEdit*
BEditHistory::RedoEdit() const
{
	return CanRedo() ? fData->edits[fData->done] : NULL;
}


void
BEditHistory::BreakMerge()
{
	if (fData != NULL)
		fData->mayMerge = false;
}


void
BEditHistory::Clear()
{
	if (fData == NULL)
		return;
	for (size_t i = 0; i < fData->edits.size(); i++)
		delete fData->edits[i];
	fData->edits.clear();
	fData->saved = fData->saved == fData->done ? 0 : -1;
	fData->done = 0;
	fData->mayMerge = false;
}


void
BEditHistory::MarkSaved()
{
	if (fData != NULL) {
		fData->saved = fData->done;
		fData->mayMerge = false;
	}
}


bool
BEditHistory::IsSaved() const
{
	return fData != NULL && fData->saved == fData->done;
}


}	// namespace BDocumentKit
