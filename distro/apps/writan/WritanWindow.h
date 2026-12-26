/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_WINDOW_H
#define WRITAN_WINDOW_H


#include <Entry.h>
#include <Messenger.h>
#include <Node.h>
#include <String.h>
#include <Window.h>

#include <vector>

#include <document/Document.h>
#include <document/EditHistory.h>


class BFilePanel;
namespace Writan {
class SavePanel;
}
class BMenu;
class BMenuBar;
class BMenuField;
class BMenuItem;
class BMessageRunner;

namespace BDocumentKit {
	class BBlock;
	class BImageBlock;
	class BShapeBlock;
	class BTable;
}

namespace BAppearanceKit {
	class BChromeView;
	class BNote;
	class BSegmentedControl;
	class BToolButton;
}


namespace Writan {


class FindBar;
class PageView;
class PrintView;
class Ruler;
class SidePanel;
class Spelling;
class StatusLine;


// A new document in the settings' page size, font and size.
BDocumentKit::BDocument* new_document();
// What a translator could not keep: strings in this field of the extension
// message ("tracked changes", "comments", ...).
#define WRITAN_LOST_FIELD	"r5:lost"

// Reads a file through the Translation Kit (or the base format as it is).
// `format` is the type the file was in, for saving it back; what the file
// has that Writan cannot keep goes into `lost` as WRITAN_LOST_FIELD strings.
status_t load_document(const entry_ref& ref,
	BDocumentKit::BDocument** document, uint32* format,
	BMessage* lost = NULL);


// One document. Every document has a window of its own.
class WritanWindow : public BWindow {
public:
								// ref NULL: untitled. document NULL: a new
								// one. recovery: the recovery copy it was
								// read from.
								WritanWindow(BRect frame,
									const entry_ref* ref,
									BDocumentKit::BDocument* document,
									uint32 format,
									const char* recovery = NULL);
	virtual						~WritanWindow();

			// The note above the page about what the file had that Writan
			// cannot keep; hidden when `lost` names nothing.
			void				SetLost(const BMessage& lost);

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				MenusBeginning();
	virtual	bool				QuitRequested();
	virtual	void				Show();
	virtual	void				FrameResized(float width, float height);

			bool				IsDocument(const entry_ref& ref) const;
			bool				IsUntouched() const;

private:
			void				_BuildMenu();
			BView*				_BuildToolbar();
			void				_UpdateControls(bool scrolledOnly);
			void				_UpdateTitle();
			BString				_DocumentName();
			void				_ApplyPreferences();

			bool				_IsDirty() const;
			bool				_CanSaveInPlace() const;
			bool				_CanAutosaveInPlace() const;
			status_t			_Save();
			void				_SaveAs();
			status_t			_SaveTo(const entry_ref& directory,
									const char* name, uint32 format = 0);
			status_t			_WriteFile(const entry_ref& ref,
									uint32 format);
			status_t			_Write(const entry_ref& ref, uint32 format);
			void				_DocumentChanged();
			void				_Autosave();
			void				_WriteRecovery();
			void				_RemoveRecovery();
			void				_Watch();
			void				_NodeMonitor(BMessage* message);
			void				_Reload();
			// Review 4.15: asks whether to read the file again.
			void				_OfferReload();
			void				_Recount();
			void				_ShowLost(const BMessage* lost);
			void				_SizeLost();
			BRect				_PaperOf(int32 page) const;
			void				_Print(bool pdf);

			void				_Face(uint16 face, uint32 mask,
									BMessage* message);
			void				_ColorMenu(bool highlight);
			void				_Zoom(int32 direction);

			void				_UpdateStyleMenu(int32 style);
			int32				_ListKind(
									const BDocumentKit::paragraph_attributes&
										paragraph) const;
			void				_SetList(int32 kind, int32 number);
			void				_SetPageNumbers(int32 kind);
			void				_ListLevel(int32 delta);
			void				_NewStyle();
			void				_MatchStyle(int32 style);
			void				_FindAll();
			void				_FindStep(bool forward);
			void				_Replace(bool all);
			bool				_CurrentTable(
									BDocumentKit::document_location* where,
									BDocumentKit::BTable** table,
									int32* row, int32* column) const;
			bool				_SelectedImage(
									BDocumentKit::document_location* where,
									BDocumentKit::BImageBlock** image) const;
			void				_ReplaceTable(
									const BDocumentKit::document_location&
										where,
									BDocumentKit::BTable* copy, int32 row,
									int32 column);
			void				_InsertTable(int32 rows, int32 columns,
									bool header);
			void				_InsertImage(const entry_ref& ref,
									bool replace);
			void				_TableMessage(BMessage* message);
			void				_InsertNote(bool endnote);
			void				_InsertColumnBreak();
			void				_InsertContents();
			void				_SetLink(const char* url);
			void				_ImageMessage(BMessage* message);
			void				_UpdateObject();
			BDocumentKit::BBlock* _SelectedBlock(
									BDocumentKit::document_location* where,
									int32 kind) const;
			BDocumentKit::BShapeBlock* _CurrentShape(
									BDocumentKit::document_location* where,
									bool* inside) const;
			void				_InsertShape(int32 kind);
			void				_InsertChart();
			void				_ShapeMessage(BMessage* message);
			void				_ChartMessage(BMessage* message);
			void				_SaveAsTemplate(const char* name);
			void				_CheckSpelling();
			void				_NextMisspelling();
			void				_ContextMenu(BPoint where);
			void				_LanguageMenu(BPoint where);
			bool				_ChangeHere() const;
			void				_SetLanguage(const char* language);
			void				_SetHyphenation(bool hyphenate);
			void				_HyphenateParagraphs(bool hyphenate);
			BString				_CaretLanguage() const;

			BDocumentKit::BDocument* fDocument;
			BDocumentKit::BEditHistory fHistory;
			entry_ref			fRef;
			bool				fHasRef;
			int32				fUntitledNumber;
			uint32				fFormat;
			BString				fRecovery;
			bool				fRecovered;
			node_ref			fWatched;
			bool				fWatching;
			struct timespec		fSavedTime;
			bool				fQuitAfterSave;
			bool				fHasLost;
			bigtime_t			fLastChange;
			int32				fWords;

			BMenuBar*			fMenuBar;
			BAppearanceKit::BChromeView*	fToolbar;
			PageView*			fPageView;
			Ruler*				fRuler;
			SidePanel*			fSidePanel;
			StatusLine*			fStatusLine;
			FindBar*			fFindBar;
			BAppearanceKit::BNote* fLostNote;
			BView*				fLostBox;
			std::vector<BDocumentKit::document_extent> fHits;
			int32				fHit;
			BString				fStyleSignature;
			PrintView*			fPrintView;

			BAppearanceKit::BToolButton* fUndoButton;
			BAppearanceKit::BToolButton* fRedoButton;
			BMenuField*			fStyleField;
			BMenuField*			fFontField;
			BMenuField*			fSizeField;
			BAppearanceKit::BToolButton* fBoldButton;
			BAppearanceKit::BToolButton* fItalicButton;
			BAppearanceKit::BToolButton* fUnderlineButton;
			BAppearanceKit::BToolButton* fColorButton;
			BAppearanceKit::BToolButton* fHighlightButton;
			BAppearanceKit::BSegmentedControl* fAlignment;
			BAppearanceKit::BToolButton* fPanelButton;
			BAppearanceKit::BToolButton* fBulletsButton;
			BAppearanceKit::BToolButton* fNumbersButton;
			BAppearanceKit::BToolButton* fFindButton;

			BMenuItem*			fUndoItem;
			BMenuItem*			fRedoItem;
			BMenuItem*			fCutItem;
			BMenuItem*			fCopyItem;
			BMenuItem*			fPanelItem;
			BMenuItem*			fRulerItem;
			BMenuItem*			fBoldItem;
			BMenuItem*			fItalicItem;
			BMenuItem*			fUnderlineItem;
			BMenuItem*			fStrikeoutItem;
			BMenuItem*			fBulletsItem;
			BMenuItem*			fNumbersItem;
			BMenu*				fFontMenu;
			BMenu*				fSizeMenu;

			Writan::SavePanel*	fSavePanel;
			BFilePanel*			fImagePanel;
			int32				fLastObject;
			BMenu*				fTableMenu;
			BMenuItem*			fInsertTableItem;
			BMenuItem*			fInsertImageItem;
			BMenu*				fInsertMenu;
			BMenu*				fLayoutMenu;
			BMenu*				fColumnsMenu;
			BMessenger			fSymbols;
				// the Insert, Symbol window while it is open
			BMenu*				fShapeMenu;
			BMenuItem*			fMergeItem;
			BMessageRunner*		fAutosaveRunner;
			// Review 5.9: the words are counted once typing pauses.
			BMessageRunner*		fRecountRunner;
			bigtime_t			fRecountDue;
			BMessage*			fPrintSettings;
			int32				fUnits;
			bool				fAutosave;

			Spelling*			fSpelling;
			bool				fSkippedWord;
			std::vector<BDocumentKit::document_extent> fMisspellings;
			BDocumentKit::document_extent fContextWord;
			BString				fContextLanguage;
			BMenuItem*			fSpellingItem;
			BMenuItem*			fHyphenationItem;
			BMenu*				fLanguageMenu;
			// Round 6: Review.
			BMenuItem*			fTrackItem;
			BMenuItem*			fShowCommentsItem;
};


}	// namespace Writan


#endif	// WRITAN_WINDOW_H
