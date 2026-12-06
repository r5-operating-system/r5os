/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_EDIT_HISTORY_H
#define _R5_EDIT_HISTORY_H


#include <SupportDefs.h>

#include <document/DocumentDefs.h>


namespace BDocumentKit {


class BDocument;
class BDocumentEdit;


// The edits of one document, for Undo and Redo without a limit. It lives
// as long as the window: closing the document ends it.
class BEditHistory {
public:
								BEditHistory();
								~BEditHistory();

			// Applies the edit and keeps it; drops what Redo had. Typing
			// joins the edit before it (BDocumentEdit::Merge()) unless
			// BreakMerge() was called since.
			status_t			Do(BDocument* document, BDocumentEdit* edit);
			status_t			Undo(BDocument* document,
									document_range* selection = NULL);
			status_t			Redo(BDocument* document,
									document_range* selection = NULL);

			bool				CanUndo() const;
			bool				CanRedo() const;
			const BDocumentEdit* UndoEdit() const;
			const BDocumentEdit* RedoEdit() const;

			// The next edit starts a step of its own (the caret moved).
			void				BreakMerge();
			void				Clear();

			// The document as it is now is the saved one.
			void				MarkSaved();
			bool				IsSaved() const;

			// Undo() and Redo() with the selection in any flow (format
			// version 2).
			status_t			Undo(BDocument* document,
									document_extent* selection);
			status_t			Redo(BDocument* document,
									document_extent* selection);

			// Undo() and Redo() when the selection is not needed (added
			// 4 Dec 2026): a NULL selection cannot choose between the two
			// calls of each above.
			status_t			UndoStep(BDocument* document);
			status_t			RedoStep(BDocument* document);

private:
			struct Data;

								BEditHistory(const BEditHistory&);
			BEditHistory&		operator=(const BEditHistory&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BDocumentKit


#endif	// _R5_EDIT_HISTORY_H
