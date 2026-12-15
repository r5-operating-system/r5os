/*
 * Copyright 2007-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work. R5 draws the board with Doubles' glass
 * (GlassBoardView, docs/design/SUDOKU.md) and changes how you play; the
 * field, undo, the solver and export stay Haiku's.
 */
#ifndef SUDOKU_VIEW_H
#define SUDOKU_VIEW_H


#include <View.h>
#include <ObjectList.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

#include "GlassBoardView.h"
#include "SudokuScene.h"
// SPDX-SnippetEnd


class BDataIO;
class SudokuField;
class SudokuSolver;
struct entry_ref;


enum {
	kMarkValidHints = 0x01,
	kMarkInvalid = 0x02,
};


enum {
	kExportAsText,
	kExportAsHTML,
	kExportAsBitmap,
	kExportAsPicture
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A GlassBoardView, made with the layout constructor only (Haiku's
// constructor with a frame, the archive constructor, Archive() and
// Instantiate() served the replicant, whose dragger was switched off).
class SudokuView : public GlassBoardView {
public:
								SudokuView(const char* name,
									const BMessage& settings);
	virtual						~SudokuView();
// SPDX-SnippetEnd

			status_t			SaveState(BMessage& state) const;

			status_t			SetTo(entry_ref& ref);
			status_t			SetTo(const char* data);
			status_t			SetTo(SudokuField* field);

			status_t			SaveTo(entry_ref& ref,
									uint32 as = kExportAsText);
			status_t			SaveTo(BDataIO &to, uint32 as = kExportAsText);

			status_t			CopyToClipboard();

			void				ClearChanged();
			void				ClearAll();

			void				SetHintFlags(uint32 flags);
			uint32				HintFlags() const { return fHintFlags; }

			SudokuField*		Field() { return fField; }

			void				SetEditable(bool editable);
			bool				Editable() const { return fEditable; }

			bool				CanUndo() { return !fUndos.IsEmpty(); }
			bool				CanRedo() { return !fRedos.IsEmpty(); }
			void				Undo();
			void				Redo();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Notes mode: a digit is a pencil note, not a value.
			void				SetNotesMode(bool notes);
			bool				NotesMode() const { return fNotesMode; }
			// The picked square gets `value` (a note in notes mode); 0
			// clears it.
			void				PlaceDigit(uint32 value);
			void				MoveSelection(int32 dx, int32 dy);
			// The digit the shoulders of a controller pick, shown on the
			// number bar.
			void				SetPickedDigit(uint32 digit);
			uint32				PickedDigit() const { return fPickedDigit; }
			// Fills one square with its digit of the solution.
			void				Hint();
			// The board and the number bar fade out for the best times.
			void				FadeBoard(bool out);
			bool				HasSelection() const
									{ return fShowKeyboardFocus; }

	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
	virtual	bool				HasHeightForWidth();
	virtual	void				GetHeightForWidth(float width, float* min,
									float* max, float* preferred);
// SPDX-SnippetEnd

protected:
	virtual	void				AttachedToWindow();

	virtual void				FrameResized(float width, float height);
	virtual void				MouseDown(BPoint where);
	virtual void				KeyDown(const char *bytes, int32 numBytes);

	virtual void				MessageReceived(BMessage* message);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	SceneState			BuildScene(bigtime_t now, Atlas& atlas,
									std::vector<Quad>& quads);
	virtual	void				SceneSizeChanged(float width, float height);
	virtual	void				SceneColorsChanged(bool dark,
									rgb_color panel);
// SPDX-SnippetEnd

private:
			void				_InitObject(const BMessage* archive);

			status_t			_FilterString(const char* data,
									size_t dataLength, char* buffer,
									uint32& out, bool& ignore);
			void				_SetText(char* text, uint32 value);
			char				_BaseCharacter();
			bool				_ValidCharacter(char c);
			BPoint				_LeftTop(uint32 x, uint32 y);
			BRect				_Frame(uint32, uint32 y);
			void				_InvalidateHintField(uint32 x, uint32 y,
									uint32 hintX, uint32 hintY);
			void				_InvalidateField(uint32 x, uint32 y);
			void				_InvalidateValue(uint32 value,
									bool invalidateHint = false,
									uint32 x = UINT32_MAX,
									uint32 y = UINT32_MAX);
			void				_InvalidateKeyboardFocus(uint32 x, uint32 y);
			void				_InsertKey(char rawKey, int32 modifiers);
			bool				_GetHintFieldFor(BPoint where, uint32 x,
									uint32 y, uint32& hintX, uint32& hintY);
			bool				_GetFieldFor(BPoint where, uint32& x,
									uint32& y);
			void				_SetValue(uint32 x, uint32 y, uint32 value);
			void				_ToggleHintValue(uint32 x, uint32 y,
									uint32 hintX, uint32 hintY,
									uint32 value, uint32 field);
			void				_RemoveHintValues(uint32 atX, uint32 atY,
									uint32 value);
			void				_RemoveHintValue(uint32 x, uint32 y,
									uint32 valueMask);
			void				_SetAllHints();
			void				_Solve();
			void				_SolveSingle();
			bool				_GetSolutions(SudokuSolver& solver);
			void				_UndoRedo(BObjectList<BMessage>& undos,
									BObjectList<BMessage>& redos);
			void				_PushUndo();
			void				_SetValueHintValue(uint32 value);
			void				_RemoveHint();
			void				_FitFont(BFont& font, float width,
									float height);
			void				_DrawKeyboardFocus();
			void				_DrawHints(uint32 x, uint32 y);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Haiku's drawing of the grid, kept for the picture and the
			// bitmap that Copy and export make.
			void				_DrawClassic(BRect updateRect);
			BRect				_ClassicBounds() const;
			// Every change of the field ends in Invalidate(); these hide
			// BView's, so the scene follows the field in Haiku's code as
			// it is.
			void				Invalidate();
			void				Invalidate(BRect rect);
			void				_UpdateScene();
			void				_ValuePlaced(uint32 x, uint32 y,
									uint32 value);
			void				_Notify(uint32 what);
// SPDX-SnippetEnd

private:
			SudokuField*		fField;
			BObjectList<BMessage> fUndos;
			BObjectList<BMessage> fRedos;
			uint32				fBlockSize;
			float				fWidth;
			float				fHeight;
			float				fBaseline;
			BFont				fFieldFont;
			BFont				fHintFont;
			float				fHintHeight;
			float				fHintWidth;
			float				fHintBaseline;
			uint32				fShowHintX;
			uint32				fShowHintY;
			uint32				fLastHintValue;
			bool				fLastHintValueSet;
			uint32				fValueHintValue;
			uint32				fLastField;
			uint32				fKeyboardX;
			uint32				fKeyboardY;
			uint32				fHintFlags;
			bool				fShowKeyboardFocus;
			bool				fShowCursor;
			bool				fEditable;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			SudokuScene			fScene;
			bool				fNotesMode;
			uint32				fPickedDigit;
// SPDX-SnippetEnd
};


static const uint32 kMsgSudokuSolved = 'susl';
static const uint32 kMsgSolveSudoku = 'slvs';
static const uint32 kMsgSolveSingle = 'slsg';
static const uint32 kMsgSetAllHints = 'salh';

// you can observe these:
static const int32 kUndoRedoChanged = 'unre';

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// To the window (Looper()): a digit was placed ("correct": bool,
// "groups": int32, the full rows, columns and boxes); notes mode changed
// ("notes": bool); help was used (a hint or a solve), which keeps the game
// out of the best times.
static const uint32 kMsgSudokuPlaced = 'r5pl';
static const uint32 kMsgSudokuNotesChanged = 'r5nt';
static const uint32 kMsgSudokuHelped = 'r5hp';
// SPDX-SnippetEnd


#endif	// SUDOKU_VIEW_H
