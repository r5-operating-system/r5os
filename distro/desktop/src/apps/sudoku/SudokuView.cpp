/*
 * Copyright 2007-2025, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */


#include "SudokuView.h"

#include "Sudoku.h"
#include "SudokuField.h"
#include "SudokuSolver.h"

#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include <Application.h>
#include <Beep.h>
#include <Bitmap.h>
#include <Clipboard.h>
#include <DataIO.h>
#include <Dragger.h>
#include <File.h>
#include <NodeInfo.h>
#include <Path.h>
#include <Picture.h>
#include <String.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Window.h>

#include <algorithm>
#include <new>

#include "SudokuPlay.h"
// SPDX-SnippetEnd


static const uint32 kMsgCheckSolved = 'chks';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kMsgHintSolved = 'r5hs';
	// from the hint thread: "solution", int32 for each square, none when
	// there is no solution
// SPDX-SnippetEnd

static const uint32 kStrongLineSize = 2;

static const rgb_color kHintColor = {255, 115, 0};
static const rgb_color kValueColor = {0, 91, 162};
static const rgb_color kValueCompletedColor = {55, 140, 35};
static const rgb_color kInvalidValueColor = {200, 0, 0};
static const rgb_color kIdealValueHintBackgroundColor = {255, 215, 127};
static const rgb_color kIdealHintValueHintBackgroundColor = {255, 235, 185};

extern const char* kSignature;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SudokuView::SudokuView(const char* name, const BMessage& settings)
	:
	GlassBoardView(name, "Sudoku")
{
	_InitObject(&settings);
}
// SPDX-SnippetEnd


SudokuView::~SudokuView()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The render thread must not build the scene while it goes.
	StopAndJoin();
// SPDX-SnippetEnd
	delete fField;
}


status_t
SudokuView::SaveState(BMessage& state) const
{
	BMessage field;
	status_t status = fField->Archive(&field, true);
	if (status == B_OK)
		status = state.AddMessage("field", &field);
	if (status == B_OK)
		status = state.AddInt32("hint flags", fHintFlags);
	if (status == B_OK)
		status = state.AddBool("show cursor", fShowCursor);

	return status;
}


status_t
SudokuView::SetTo(entry_ref& ref)
{
	BPath path;
	status_t status = path.SetTo(&ref);
	if (status < B_OK)
		return status;

	FILE* file = fopen(path.Path(), "r");
	if (file == NULL)
		return errno;

	uint32 maxOut = fField->Size() * fField->Size();
	char buffer[1024];
	char line[1024];
	bool ignore = false;
	uint32 out = 0;

	while (fgets(line, sizeof(line), file) != NULL
		&& out < maxOut) {
		status = _FilterString(line, sizeof(line), buffer, out, ignore);
		if (status < B_OK) {
			fclose(file);
			return status;
		}
	}

	_PushUndo();
	status = fField->SetTo(_BaseCharacter(), buffer);
	fValueHintValue = UINT32_MAX;
	Invalidate();
	fclose(file);
	return status;
}


status_t
SudokuView::SetTo(const char* data)
{
	if (data == NULL)
		return B_BAD_VALUE;

	char buffer[1024];
	bool ignore = false;
	uint32 out = 0;

	status_t status = _FilterString(data, 65536, buffer, out, ignore);
	if (status < B_OK)
		return B_BAD_VALUE;

	_PushUndo();
	status = fField->SetTo(_BaseCharacter(), buffer);
	fValueHintValue = UINT32_MAX;
	Invalidate();
	return status;
}


status_t
SudokuView::SetTo(SudokuField* field)
{
	if (field == NULL || field == fField)
		return B_BAD_VALUE;

	_PushUndo();
	delete fField;
	fField = field;

	fBlockSize = fField->BlockSize();
	fValueHintValue = UINT32_MAX;
	FrameResized(0, 0);
	Invalidate();
	return B_OK;
}


status_t
SudokuView::SaveTo(entry_ref& ref, uint32 exportAs)
{
	BFile file;
	status_t status = file.SetTo(&ref, B_WRITE_ONLY | B_CREATE_FILE
		| B_ERASE_FILE);
	if (status < B_OK)
		return status;

	return SaveTo(file, exportAs);
}


status_t
SudokuView::SaveTo(BDataIO& stream, uint32 exportAs)
{
	BFile* file = dynamic_cast<BFile*>(&stream);
	uint32 i = 0;
	BNodeInfo nodeInfo;

	if (file)
		nodeInfo.SetTo(file);

	switch (exportAs) {
		case kExportAsText:
		{
			BString text = "# Written by Sudoku\n\n";
			stream.Write(text.String(), text.Length());

			char* line = text.LockBuffer(1024);
			memset(line, 0, 1024);
			for (uint32 y = 0; y < fField->Size(); y++) {
				for (uint32 x = 0; x < fField->Size(); x++) {
					if (x != 0 && x % fBlockSize == 0)
						line[i++] = ' ';
					_SetText(&line[i++], fField->ValueAt(x, y));
				}
				line[i++] = '\n';
			}
			text.UnlockBuffer();

			stream.Write(text.String(), text.Length());
			if (file)
				nodeInfo.SetType("text/plain");
			return B_OK;
		}

		case kExportAsHTML:
		{
			bool netPositiveFriendly = false;
			BString text = "<html>\n<head>\n<!-- Written by Sudoku -->\n"
				"<style type=\"text/css\">\n"
				"table.sudoku { background: #000000; border:0; border-collapse: "
					"collapse; cellpadding: 10px; cellspacing: 10px; width: "
					"300px; height: 300px; }\n"
				"td.sudoku { background: #ffffff; border-color: black; "
					"border-left: none ; border-top: none ; /*border: none;*/ "
					"text-align: center; }\n"
				"td.sudoku_initial {  }\n"
				"td.sudoku_filled { color: blue; }\n"
				"td.sudoku_empty {  }\n";

			// border styles: right bottom (none, small or large)
			const char* kStyles[] = {"none", "small", "large"};
			const char* kCssStyles[] = {"none", "solid 1px black",
				"solid 3px black"};
			enum style_type { kNone = 0, kSmall, kLarge };

			for (int32 right = 0; right < 3; right++) {
				for (int32 bottom = 0; bottom < 3; bottom++) {
					text << "td.sudoku_";
					if (right != bottom)
						text << kStyles[right] << "_" << kStyles[bottom];
					else
						text << kStyles[right];

					text << " { border-right: " << kCssStyles[right]
						<< "; border-bottom: " << kCssStyles[bottom] << "; }\n";
				}
			}

			text << "</style>\n"
				"</head>\n<body>\n\n";
			stream.Write(text.String(), text.Length());

			text = "<table";
			if (netPositiveFriendly)
				text << " border=\"1\"";
			text << " class=\"sudoku\">";
			stream.Write(text.String(), text.Length());

			text = "";
			BString divider;
			divider << (int)(100.0 / fField->Size()) << "%";
			for (uint32 y = 0; y < fField->Size(); y++) {
				text << "<tr height=\"" << divider << "\">\n";
				for (uint32 x = 0; x < fField->Size(); x++) {
					char buff[2];
					_SetText(buff, fField->ValueAt(x, y));

					BString style = "sudoku_";
					style_type right = kSmall;
					style_type bottom = kSmall;
					if ((x + 1) % fField->BlockSize() == 0)
						right = kLarge;
					if ((y + 1) % fField->BlockSize() == 0)
						bottom = kLarge;
					if (x == fField->Size() - 1)
						right = kNone;
					if (y == fField->Size() - 1)
						bottom = kNone;

					if (right != bottom)
						style << kStyles[right] << "_" << kStyles[bottom];
					else
						style << kStyles[right];

					if (fField->ValueAt(x, y) == 0) {
						text << "<td width=\"" << divider << "\" ";
						text << "class=\"sudoku sudoku_empty " << style;
						text << "\">\n&nbsp;";
					} else if (fField->IsInitialValue(x, y)) {
						text << "<td width=\"" << divider << "\" ";
						text << "class=\"sudoku sudoku_initial " << style
							<< "\">\n";
						if (netPositiveFriendly)
							text << "<font color=\"#000000\">";
						text << buff;
						if (netPositiveFriendly)
							text << "</font>";
					} else {
						text << "<td width=\"" << divider << "\" ";
						text << "class=\"sudoku sudoku_filled sudoku_" << style
							<< "\">\n";
						if (netPositiveFriendly)
							text << "<font color=\"#0000ff\">";
						text << buff;
						if (netPositiveFriendly)
							text << "</font>";
					}
					text << "</td>\n";
				}
				text << "</tr>\n";
			}
			text << "</table>\n\n";

			stream.Write(text.String(), text.Length());
			text = "</body></html>\n";
			stream.Write(text.String(), text.Length());
			if (file)
				nodeInfo.SetType("text/html");
			return B_OK;
		}

		case kExportAsBitmap:
		{
			BMallocIO mallocIO;
			status_t status = SaveTo(mallocIO, kExportAsPicture);
			if (status < B_OK)
				return status;

			mallocIO.Seek(0LL, SEEK_SET);
			BPicture picture;
			status = picture.Unflatten(&mallocIO);
			if (status < B_OK)
				return status;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The board only, as Haiku drew it, without the number bar.
			BBitmap* bitmap = new BBitmap(_ClassicBounds(),
				B_BITMAP_ACCEPTS_VIEWS, B_RGB32);
			BView* view = new BView(_ClassicBounds(), "bitmap",
				B_FOLLOW_NONE, B_WILL_DRAW);
// SPDX-SnippetEnd
			bitmap->AddChild(view);

			if (bitmap->Lock()) {
				view->DrawPicture(&picture);
				view->Sync();

				view->RemoveSelf();
				delete view;
					// it should not become part of the archive
				bitmap->Unlock();
			}

			BMessage archive;
			status = bitmap->Archive(&archive);
			if (status >= B_OK)
				status = archive.Flatten(&stream);

			delete bitmap;
			return status;
		}

		case kExportAsPicture:
		{
			BPicture picture;
			BeginPicture(&picture);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			_DrawClassic(_ClassicBounds());
// SPDX-SnippetEnd

			status_t status = B_ERROR;
			if (EndPicture())
				status = picture.Flatten(&stream);

			return status;
		}

		default:
			return B_BAD_VALUE;
	}
}


status_t
SudokuView::CopyToClipboard()
{
	if (!be_clipboard->Lock())
		return B_ERROR;

	be_clipboard->Clear();

	BMessage* clip = be_clipboard->Data();
	if (clip == NULL) {
		be_clipboard->Unlock();
		return B_ERROR;
	}

	// As BBitmap
	BMallocIO mallocIO;
	status_t status = SaveTo(mallocIO, kExportAsBitmap);
	if (status >= B_OK) {
		mallocIO.Seek(0LL, SEEK_SET);
		// ShowImage, ArtPaint & WonderBrush use that
		status = clip->AddData("image/bitmap", B_MESSAGE_TYPE,
			mallocIO.Buffer(), mallocIO.BufferLength());
		// Becasso uses that ?
		clip->AddData("image/x-be-bitmap", B_MESSAGE_TYPE, mallocIO.Buffer(),
			mallocIO.BufferLength());
		// Gobe Productive uses that...
		// QuickRes as well, with a rect field.
		clip->AddData("image/x-vnd.Be-bitmap", B_MESSAGE_TYPE,
			mallocIO.Buffer(), mallocIO.BufferLength());
	}
	mallocIO.Seek(0LL, SEEK_SET);
	mallocIO.SetSize(0LL);

	// As HTML
	if (status >= B_OK)
		status = SaveTo(mallocIO, kExportAsHTML);
	if (status >= B_OK) {
		status = clip->AddData("text/html", B_MIME_TYPE, mallocIO.Buffer(),
			mallocIO.BufferLength());
	}
	mallocIO.Seek(0LL, SEEK_SET);
	mallocIO.SetSize(0LL);

	// As plain text
	if (status >= B_OK)
		SaveTo(mallocIO, kExportAsText);
	if (status >= B_OK) {
		status = clip->AddData("text/plain", B_MIME_TYPE, mallocIO.Buffer(),
			mallocIO.BufferLength());
	}
	mallocIO.Seek(0LL, SEEK_SET);
	mallocIO.SetSize(0LL);

	// As flattened BPicture, anyone handles that?
	if (status >= B_OK)
		status = SaveTo(mallocIO, kExportAsPicture);
	if (status >= B_OK) {
		status = clip->AddData("image/x-vnd.Be-picture", B_MIME_TYPE,
			mallocIO.Buffer(), mallocIO.BufferLength());
	}
	mallocIO.SetSize(0LL);

	be_clipboard->Commit();
	be_clipboard->Unlock();

	return status;
}


void
SudokuView::ClearChanged()
{
	_PushUndo();

	for (uint32 y = 0; y < fField->Size(); y++) {
		for (uint32 x = 0; x < fField->Size(); x++) {
			if (!fField->IsInitialValue(x, y))
				fField->SetValueAt(x, y, 0);
		}
	}

	Invalidate();
}


void
SudokuView::ClearAll()
{
	_PushUndo();
	fField->Reset();
	Invalidate();
}


void
SudokuView::SetHintFlags(uint32 flags)
{
	if (flags == fHintFlags)
		return;

	if ((flags & kMarkInvalid) ^ (fHintFlags & kMarkInvalid))
		Invalidate();

	fHintFlags = flags;
}


void
SudokuView::SetEditable(bool editable)
{
	fEditable = editable;
}


void
SudokuView::Undo()
{
	_UndoRedo(fUndos, fRedos);
}


void
SudokuView::Redo()
{
	_UndoRedo(fRedos, fUndos);
}


// #pragma mark - BWindow methods


void
SudokuView::AttachedToWindow()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	GlassBoardView::AttachedToWindow();
	_UpdateScene();
// SPDX-SnippetEnd
	MakeFocus(true);
}


void
SudokuView::FrameResized(float /*width*/, float /*height*/)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The glass board takes the size of the view first. Haiku calls this
	// with (0, 0) after a new field, too: only a real change of size goes
	// on, so a new game does not make the swapchain again.
	BSize viewSize = Bounds().Size();
	if (viewSize != fSceneSize) {
		fSceneSize = viewSize;
		GlassBoardView::FrameResized(viewSize.width, viewSize.height);
	}
// SPDX-SnippetEnd

	// font for numbers

	uint32 size = fField->Size();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Haiku's grid, for export: a square as large as the glass board.
	BRect bounds = _ClassicBounds();
	fWidth = (bounds.Width() + 2 - kStrongLineSize * (fBlockSize - 1)) / size;
	fHeight = (bounds.Height() + 2 - kStrongLineSize * (fBlockSize - 1))
		/ size;
// SPDX-SnippetEnd
	_FitFont(fFieldFont, fWidth - 2, fHeight - 2);

	font_height fontHeight;
	fFieldFont.GetHeight(&fontHeight);
	fBaseline = ceilf(fontHeight.ascent) / 2
		+ (fHeight - ceilf(fontHeight.descent)) / 2;

	// font for hint

	fHintWidth = (fWidth - 2) / fBlockSize;
	fHintHeight = (fHeight - 2) / fBlockSize;
	_FitFont(fHintFont, fHintWidth, fHintHeight);

	fHintFont.GetHeight(&fontHeight);
	fHintBaseline = ceilf(fontHeight.ascent) / 2
		+ (fHintHeight - ceilf(fontHeight.descent)) / 2;

	// fix the dragger's position
	BView *dragger = FindView("_dragger_");
	if (dragger)
		dragger->MoveTo(Bounds().right - 7, Bounds().bottom - 7);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SudokuView::MouseDown(BPoint where)
{
	// A click picks a square; a click on the number bar puts that digit
	// in it (docs/design/SUDOKU.md, choice 1). A finger on a touch screen
	// comes as the same messages.
	MakeFocus(true);
	if (!fEditable)
		return;

	const SudokuPlay::Layout& layout = fScene.Layout();
	uint32 x;
	uint32 y;
	if (layout.CellAt(where.x, where.y, x, y)) {
		fKeyboardX = x;
		fKeyboardY = y;
		fShowKeyboardFocus = true;
		Invalidate();
		return;
	}

	uint32 digit = layout.DigitAt(where.x, where.y);
	if (digit != 0)
		PlaceDigit(digit);
}


void
SudokuView::KeyDown(const char* bytes, int32 numBytes)
{
	// The arrows move the picked square, 1 to 9 put a digit in it (a note
	// in notes mode), Backspace or Delete clear it, N switches notes mode
	// and H gives a hint (docs/design/SUDOKU.md, choice 1). Shift with a
	// digit adds a note and Option with a digit removes one, as in Haiku.
	be_app->ObscureCursor();

	switch (bytes[0]) {
		case B_UP_ARROW:
			MoveSelection(0, -1);
			return;
		case B_DOWN_ARROW:
			MoveSelection(0, 1);
			return;
		case B_LEFT_ARROW:
			MoveSelection(-1, 0);
			return;
		case B_RIGHT_ARROW:
			MoveSelection(1, 0);
			return;

		case B_BACKSPACE:
		case B_DELETE:
		case B_SPACE:
			if (fShowKeyboardFocus)
				_InsertKey(_BaseCharacter(), 0);
			return;

		case 'n':
		case 'N':
			SetNotesMode(!fNotesMode);
			_Notify(kMsgSudokuNotesChanged);
			return;

		case 'h':
		case 'H':
			Hint();
			return;
	}

	int32 rawKey = bytes[0];
	int32 modifiers = 0;
	if (Looper() != NULL && Looper()->CurrentMessage() != NULL) {
		Looper()->CurrentMessage()->FindInt32("raw_char", &rawKey);
		Looper()->CurrentMessage()->FindInt32("modifiers", &modifiers);
	}
	if (!_ValidCharacter(rawKey)) {
		GlassBoardView::KeyDown(bytes, numBytes);
		return;
	}
	if (!fShowKeyboardFocus) {
		// The first digit goes where the picked square is shown.
		fShowKeyboardFocus = true;
	}
	if ((modifiers & (B_SHIFT_KEY | B_OPTION_KEY)) != 0) {
		// A note on or off; _InsertKey() itself does not redraw.
		_InsertKey(rawKey, modifiers);
		Invalidate();
	} else
		PlaceDigit(rawKey - _BaseCharacter());
}
// SPDX-SnippetEnd


void
SudokuView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgCheckSolved:
			if (fField->IsSolved()) {
				// notify window
				Looper()->PostMessage(kMsgSudokuSolved);
			}
			break;

		case B_UNDO:
			Undo();
			break;

		case B_REDO:
			Redo();
			break;

		case kMsgSetAllHints:
			_SetAllHints();
			break;

		case kMsgSolveSudoku:
			_Solve();
			break;

		case kMsgSolveSingle:
			_SolveSingle();
			break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgHintSolved:
			_HintSolved(message);
			break;
		default:
			GlassBoardView::MessageReceived(message);
			break;
// SPDX-SnippetEnd
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's Draw(), kept for the picture and the bitmap that Copy and export
// make: the whole function is here because it was renamed; only the grid
// lines use `bounds` (Haiku's grid, not the view with the number bar)
// instead of Bounds().
void
SudokuView::_DrawClassic(BRect bounds)
{
	// draw lines

	const color_which kBackgroundColorWhich = B_DOCUMENT_BACKGROUND_COLOR;
	const rgb_color kBackgroundColor = ui_color(kBackgroundColorWhich);
	const color_which kTextColorWhich = B_DOCUMENT_TEXT_COLOR;
	const rgb_color kTextColor = ui_color(kTextColorWhich);

	SetLowUIColor(kBackgroundColorWhich);
	SetHighUIColor(B_CONTROL_BORDER_COLOR);

	uint32 size = fField->Size();
	// The size of Haiku's grid, not of the view with the number bar.
	float width = fWidth - 1;
	for (uint32 x = 1; x < size; x++) {
		if (x % fBlockSize == 0) {
			FillRect(BRect(width, 0, width + kStrongLineSize,
				bounds.Height()));
			width += kStrongLineSize;
		} else {
			StrokeLine(BPoint(width, 0), BPoint(width, bounds.Height()));
		}
		width += fWidth;
	}

	float height = fHeight - 1;
	for (uint32 y = 1; y < size; y++) {
		if (y % fBlockSize == 0) {
			FillRect(BRect(0, height, bounds.Width(),
				height + kStrongLineSize));
			height += kStrongLineSize;
		} else {
			StrokeLine(BPoint(0, height), BPoint(bounds.Width(), height));
		}
		height += fHeight;
	}

	// draw text

	for (uint32 y = 0; y < size; y++) {
		for (uint32 x = 0; x < size; x++) {
			uint32 value = fField->ValueAt(x, y);
			rgb_color fieldBackgroundColor = kBackgroundColor;

			if (value == fValueHintValue) {
				fieldBackgroundColor = mix_color(kBackgroundColor,
					kIdealValueHintBackgroundColor, 100);
			} else if (value == 0 && fField->HasHint(x, y, fValueHintValue)) {
				fieldBackgroundColor = mix_color(kBackgroundColor,
					kIdealHintValueHintBackgroundColor, 100);
			}

			if (((fShowCursor && x == fShowHintX && y == fShowHintY)
					|| (fShowKeyboardFocus && x == fKeyboardX
						&& y == fKeyboardY))
				&& !fField->IsInitialValue(x, y)) {
				// TODO: make color more intense
				SetLowColor(tint_color(fieldBackgroundColor, B_DARKEN_2_TINT));
				FillRect(_Frame(x, y), B_SOLID_LOW);
			} else {
				SetLowColor(fieldBackgroundColor);
				FillRect(_Frame(x, y), B_SOLID_LOW);
			}

			if (fShowKeyboardFocus && x == fKeyboardX && y == fKeyboardY)
				_DrawKeyboardFocus();

			if (value == 0) {
				_DrawHints(x, y);
				continue;
			}

			SetFont(&fFieldFont);
			if (fField->IsInitialValue(x, y))
				SetHighUIColor(kTextColorWhich);
			else {
				if ((fHintFlags & kMarkInvalid) == 0
					|| fField->IsValid(x, y, value)) {
					if (fField->IsValueCompleted(value)) {
						if (kTextColor.IsDark())
							SetHighColor(kValueCompletedColor);
						else
							SetHighColor(tint_color(kValueCompletedColor, B_LIGHTEN_2_TINT));
					} else {
						if (kTextColor.IsDark())
							SetHighColor(kValueColor);
						else
							SetHighColor(tint_color(kValueColor, B_LIGHTEN_2_TINT));
					}
				} else {
					if (kTextColor.IsDark())
						SetHighColor(kInvalidValueColor);
					else
						SetHighColor(tint_color(kInvalidValueColor, B_LIGHTEN_2_TINT));
				}
			}

			char text[2];
			_SetText(text, value);
			DrawString(text, _LeftTop(x, y)
				+ BPoint((fWidth - StringWidth(text)) / 2, fBaseline));
		}
	}
}
// SPDX-SnippetEnd


// #pragma mark - Private methods


void
SudokuView::_InitObject(const BMessage* archive)
{
	fField = NULL;
	fShowHintX = UINT32_MAX;
	fValueHintValue = UINT32_MAX;
	fLastHintValue = UINT32_MAX;
	fLastField = UINT32_MAX;
	fKeyboardX = 0;
	fKeyboardY = 0;
	fShowKeyboardFocus = false;
	fEditable = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fNotesMode = false;
	fPickedDigit = 0;
	fHintRunning = false;
	fSceneSize = BSize(-1, -1);
// SPDX-SnippetEnd

	BMessage field;
	if (archive->FindMessage("field", &field) == B_OK) {
		fField = new SudokuField(&field);
		if (fField->InitCheck() != B_OK) {
			delete fField;
			fField = NULL;
		} else if (fField->IsSolved())
			ClearAll();
	}
	if (fField == NULL)
		fField = new SudokuField(3);

	fBlockSize = fField->BlockSize();

	if (archive->FindInt32("hint flags", (int32*)&fHintFlags) != B_OK)
		fHintFlags = kMarkInvalid;
	if (archive->FindBool("show cursor", &fShowCursor) != B_OK)
		fShowCursor = false;

	SetViewColor(B_TRANSPARENT_COLOR);
		// to avoid flickering
	SetLowUIColor(B_CONTROL_BACKGROUND_COLOR);
	FrameResized(0, 0);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_UpdateScene();
// SPDX-SnippetEnd
}


status_t
SudokuView::_FilterString(const char* data, size_t dataLength, char* buffer,
	uint32& out, bool& ignore)
{
	uint32 maxOut = fField->Size() * fField->Size();

	for (uint32 i = 0; i < dataLength && data[i]; i++) {
		if (data[i] == '#')
			ignore = true;
		else if (data[i] == '\n')
			ignore = false;

		if (ignore || isspace(data[i]))
			continue;

		if (!_ValidCharacter(data[i])) {
			return B_BAD_VALUE;
		}

		buffer[out++] = data[i];
		if (out == maxOut)
			break;
	}

	buffer[out] = '\0';
	return B_OK;
}


void
SudokuView::_SetText(char* text, uint32 value)
{
	text[0] = value + _BaseCharacter();
	text[1] = '\0';
}


char
SudokuView::_BaseCharacter()
{
	return fField->Size() > 9 ? '@' : '0';
}


bool
SudokuView::_ValidCharacter(char c)
{
	char min = _BaseCharacter();
	char max = min + fField->Size();
	return c >= min && c <= max;
}


BPoint
SudokuView::_LeftTop(uint32 x, uint32 y)
{
	return BPoint(x * fWidth - 1 + x / fBlockSize * kStrongLineSize + 1,
		y * fHeight - 1 + y / fBlockSize * kStrongLineSize + 1);
}


BRect
SudokuView::_Frame(uint32 x, uint32 y)
{
	BPoint leftTop = _LeftTop(x, y);
	BPoint rightBottom = leftTop + BPoint(fWidth - 2, fHeight - 2);

	return BRect(leftTop, rightBottom);
}


void
SudokuView::_InvalidateHintField(uint32 x, uint32 y, uint32 hintX,
	uint32 hintY)
{
	BPoint leftTop = _LeftTop(x, y);
	leftTop.x += hintX * fHintWidth;
	leftTop.y += hintY * fHintHeight;
	BPoint rightBottom = leftTop;
	rightBottom.x += fHintWidth;
	rightBottom.y += fHintHeight;

	Invalidate(BRect(leftTop, rightBottom));
}


void
SudokuView::_InvalidateField(uint32 x, uint32 y)
{
	Invalidate(_Frame(x, y));
}


void
SudokuView::_InvalidateValue(uint32 value, bool invalidateHint,
	uint32 fieldX, uint32 fieldY)
{
	for (uint32 y = 0; y < fField->Size(); y++) {
		for (uint32 x = 0; x < fField->Size(); x++) {
			if (fField->ValueAt(x, y) == value || (x == fieldX && y == fieldY))
				Invalidate(_Frame(x, y));
			else if (invalidateHint && fField->ValueAt(x, y) == 0
				&& fField->HasHint(x, y, value))
				Invalidate(_Frame(x, y));
		}
	}
}


void
SudokuView::_InvalidateKeyboardFocus(uint32 x, uint32 y)
{
	BRect frame = _Frame(x, y);
	frame.InsetBy(-1, -1);
	Invalidate(frame);
}


void
SudokuView::_InsertKey(char rawKey, int32 modifiers)
{
	if (!fEditable || !_ValidCharacter(rawKey)
		|| fField->IsInitialValue(fKeyboardX, fKeyboardY))
		return;

	uint32 value = rawKey - _BaseCharacter();

	if (modifiers & (B_SHIFT_KEY | B_OPTION_KEY)) {
		// set or remove hint
		if (value == 0)
			return;

		_PushUndo();
		uint32 hintMask = fField->HintMaskAt(fKeyboardX, fKeyboardY);
		uint32 valueMask = 1UL << (value - 1);
		if (modifiers & B_OPTION_KEY)
			hintMask &= ~valueMask;
		else
			hintMask |= valueMask;

		fField->SetValueAt(fKeyboardX, fKeyboardY, 0);
		fField->SetHintMaskAt(fKeyboardX, fKeyboardY, hintMask);
	} else {
		_PushUndo();
		_SetValue(fKeyboardX, fKeyboardY, value);
	}
}


bool
SudokuView::_GetHintFieldFor(BPoint where, uint32 x, uint32 y,
	uint32& hintX, uint32& hintY)
{
	BPoint leftTop = _LeftTop(x, y);
	hintX = (uint32)floor((where.x - leftTop.x) / fHintWidth);
	hintY = (uint32)floor((where.y - leftTop.y) / fHintHeight);

	if (hintX >= fBlockSize || hintY >= fBlockSize)
		return false;

	return true;
}


bool
SudokuView::_GetFieldFor(BPoint where, uint32& x, uint32& y)
{
	float block = fWidth * fBlockSize + kStrongLineSize;
	x = (uint32)floor(where.x / block);
	uint32 offsetX = (uint32)floor((where.x - x * block) / fWidth);
	x = x * fBlockSize + offsetX;

	block = fHeight * fBlockSize + kStrongLineSize;
	y = (uint32)floor(where.y / block);
	uint32 offsetY = (uint32)floor((where.y - y * block) / fHeight);
	y = y * fBlockSize + offsetY;

	if (offsetX >= fBlockSize || offsetY >= fBlockSize
		|| x >= fField->Size() || y >= fField->Size())
		return false;

	return true;
}


void
SudokuView::_SetValue(uint32 x, uint32 y, uint32 value)
{
	bool wasCompleted;
	if (value == 0) {
		// Remove value
		value = fField->ValueAt(x, y);
		wasCompleted = fField->IsValueCompleted(value);

		fField->SetValueAt(x, y, 0);
		fShowHintX = x;
		fShowHintY = y;
	} else {
		// Set value
		wasCompleted = fField->IsValueCompleted(value);

		fField->SetValueAt(x, y, value);
		BMessenger(this).SendMessage(kMsgCheckSolved);

		_RemoveHintValues(x, y, value);

		// allow dragging to remove the hint from other fields
		fLastHintValueSet = false;
		fLastHintValue = value - 1;
		fLastField = x + y * fField->Size();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

		_ValuePlaced(x, y, value);
// SPDX-SnippetEnd
	}

	if (value != fValueHintValue && fValueHintValue != UINT32_MAX)
		_SetValueHintValue(value);

	if (wasCompleted != fField->IsValueCompleted(value))
		_InvalidateValue(value, false, x, y);
	else
		_InvalidateField(x, y);
}


void
SudokuView::_ToggleHintValue(uint32 x, uint32 y, uint32 hintX, uint32 hintY,
	uint32 value, uint32 field)
{
	uint32 hintMask = fField->HintMaskAt(x, y);
	uint32 valueMask = 1UL << value;
	fLastHintValueSet = (hintMask & valueMask) == 0;

	if (fLastHintValueSet)
		hintMask |= valueMask;
	else
		hintMask &= ~valueMask;

	fField->SetHintMaskAt(x, y, hintMask);

	if (value + 1 != fValueHintValue) {
		_SetValueHintValue(UINT32_MAX);
		_InvalidateHintField(x, y, hintX, hintY);
	} else
		_InvalidateField(x, y);

	fLastHintValue = value;
	fLastField = field;
}


void
SudokuView::_RemoveHintValues(uint32 atX, uint32 atY, uint32 value)
{
	// Remove all hints in the same block
	uint32 blockSize = fField->BlockSize();
	uint32 blockX = (atX / blockSize) * blockSize;
	uint32 blockY = (atY / blockSize) * blockSize;
	uint32 valueMask = 1UL << (value - 1);

	for (uint32 y = blockY; y < blockY + blockSize; y++) {
		for (uint32 x = blockX; x < blockX + blockSize; x++) {
			if (x != atX && y != atY)
				_RemoveHintValue(x, y, valueMask);
		}
	}

	// Remove all hints from the vertical and horizontal lines

	for (uint32 i = 0; i < fField->Size(); i++) {
		if (i != atX)
			_RemoveHintValue(i, atY, valueMask);
		if (i != atY)
			_RemoveHintValue(atX, i, valueMask);
	}
}


void
SudokuView::_RemoveHintValue(uint32 x, uint32 y, uint32 valueMask)
{
	uint32 hintMask = fField->HintMaskAt(x, y);
	if ((hintMask & valueMask) != 0) {
		fField->SetHintMaskAt(x, y, hintMask & ~valueMask);
		_InvalidateField(x, y);
	}
}


void
SudokuView::_SetAllHints()
{
	uint32 size = fField->Size();

	for (uint32 y = 0; y < size; y++) {
		for (uint32 x = 0; x < size; x++) {
			uint32 validMask = fField->ValidMaskAt(x, y);
			fField->SetHintMaskAt(x, y, validMask);
		}
	}
	Invalidate();
}


void
SudokuView::_Solve()
{
	SudokuSolver solver;
	if (_GetSolutions(solver)) {
		_PushUndo();
		fField->SetTo(solver.SolutionAt(0));
		Invalidate();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_Notify(kMsgSudokuHelped);
		BMessenger(this).SendMessage(kMsgCheckSolved);
// SPDX-SnippetEnd
	} else
		beep();
}


void
SudokuView::_SolveSingle()
{
	if (fField->IsSolved()) {
		beep();
		return;
	}

	SudokuSolver solver;
	if (_GetSolutions(solver)) {
		_PushUndo();

		// find free spot
		uint32 x, y;
		do {
			x = rand() % fField->Size();
			y = rand() % fField->Size();
		} while (fField->ValueAt(x, y));

		uint32 value = solver.SolutionAt(0)->ValueAt(x, y);
		_SetValue(x, y, value);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_Notify(kMsgSudokuHelped);
// SPDX-SnippetEnd
	} else
		beep();
}


bool
SudokuView::_GetSolutions(SudokuSolver& solver)
{
	solver.SetTo(fField);
	bigtime_t start = system_time();
	solver.ComputeSolutions();

	printf("found %" B_PRIu32 " solutions in %g msecs\n",
		solver.CountSolutions(), (system_time() - start) / 1000.0);

	return solver.CountSolutions() > 0;
}


void
SudokuView::_UndoRedo(BObjectList<BMessage>& undos,
	BObjectList<BMessage>& redos)
{
	if (undos.IsEmpty())
		return;

	BMessage* undo = undos.RemoveItemAt(undos.CountItems() - 1);

	BMessage* redo = new BMessage;
	if (fField->Archive(redo, true) == B_OK)
		redos.AddItem(redo);

	SudokuField field(undo);
	delete undo;

	fField->SetTo(&field);

	SendNotices(kUndoRedoChanged);
	Invalidate();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// An undo out of a solved board starts the clock again; a redo into
	// one ends the game (the window follows kMsgSudokuSolved).
	BMessenger(this).SendMessage(kMsgCheckSolved);
// SPDX-SnippetEnd
}


void
SudokuView::_PushUndo()
{
	fRedos.MakeEmpty();

	BMessage* undo = new BMessage;
	if (fField->Archive(undo, true) == B_OK
		&& fUndos.AddItem(undo))
		SendNotices(kUndoRedoChanged);
}


void
SudokuView::_SetValueHintValue(uint32 value)
{
	if (value == fValueHintValue)
		return;

	if (fValueHintValue != UINT32_MAX)
		_InvalidateValue(fValueHintValue, true);

	fValueHintValue = value;

	if (fValueHintValue != UINT32_MAX)
		_InvalidateValue(fValueHintValue, true);
}


void
SudokuView::_RemoveHint()
{
	if (fShowHintX == UINT32_MAX)
		return;

	uint32 x = fShowHintX;
	uint32 y = fShowHintY;
	fShowHintX = UINT32_MAX;
	fShowHintY = UINT32_MAX;

	_InvalidateField(x, y);
}


void
SudokuView::_FitFont(BFont& font, float fieldWidth, float fieldHeight)
{
	font.SetSize(100);

	font_height fontHeight;
	font.GetHeight(&fontHeight);

	float width = font.StringWidth("W");
	float height = ceilf(fontHeight.ascent) + ceilf(fontHeight.descent);

	float factor = fieldWidth != fHintWidth ? 4.f / 5.f : 1.f;
	float widthFactor = fieldWidth / (width / factor);
	float heightFactor = fieldHeight / (height / factor);
	font.SetSize(100 * min_c(widthFactor, heightFactor));
}


void
SudokuView::_DrawKeyboardFocus()
{
	BRect frame = _Frame(fKeyboardX, fKeyboardY);
	SetHighColor(ui_color(B_KEYBOARD_NAVIGATION_COLOR));
	StrokeRect(frame);
	frame.InsetBy(-1, -1);
	StrokeRect(frame);
	frame.InsetBy(2, 2);
	StrokeRect(frame);
}


void
SudokuView::_DrawHints(uint32 x, uint32 y)
{
	bool showAll = fShowHintX == x && fShowHintY == y;
	uint32 hintMask = fField->HintMaskAt(x, y);
	if (hintMask == 0 && !showAll)
		return;

	uint32 validMask = fField->ValidMaskAt(x, y);
	BPoint leftTop = _LeftTop(x, y);
	SetFont(&fHintFont);

	for (uint32 j = 0; j < fBlockSize; j++) {
		for (uint32 i = 0; i < fBlockSize; i++) {
			uint32 value = j * fBlockSize + i;
			if ((hintMask & (1UL << value)) != 0) {
				SetHighColor(kHintColor);
			} else {
				if (!showAll)
					continue;

				if ((fHintFlags & kMarkValidHints) == 0
					|| (validMask & (1UL << value)) != 0)
					SetHighColor(110, 110, 80);
				else
					SetHighColor(180, 180, 120);
			}

			char text[2];
			_SetText(text, value + 1);
			DrawString(text, leftTop + BPoint((i + 0.5f) * fHintWidth
				- StringWidth(text) / 2, floorf(j * fHintHeight)
					+ fHintBaseline));
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - R5: the glass board and the new way to play


void
SudokuView::Invalidate()
{
	_UpdateScene();
	BView::Invalidate();
}


void
SudokuView::Invalidate(BRect rect)
{
	_UpdateScene();
	BView::Invalidate(rect);
}


BRect
SudokuView::_ClassicBounds() const
{
	float side = floorf(fScene.Layout().BoardSide());
	if (side < 100)
		side = 400;
	return BRect(0, 0, side - 1, side - 1);
}


void
SudokuView::_UpdateScene()
{
	if (fField == NULL)
		return;

	SudokuSnapshot snapshot;
	memset(&snapshot, 0, sizeof(snapshot));
	uint32 size = std::min(fField->Size(), (uint32)SudokuPlay::kMaxSize);
	snapshot.size = size;
	snapshot.blockSize = fField->BlockSize();
	for (uint32 y = 0; y < size; y++) {
		for (uint32 x = 0; x < size; x++) {
			uint32 cell = y * size + x;
			uint32 value = fField->ValueAt(x, y);
			snapshot.values[cell] = value;
			snapshot.notes[cell] = fField->HintMaskAt(x, y);
			snapshot.validMasks[cell] = fField->ValidMaskAt(x, y);
			if (fField->IsInitialValue(x, y))
				snapshot.flags[cell] |= kSquareGiven;
			else if (value != 0 && (fHintFlags & kMarkInvalid) != 0
				&& !fField->IsValid(x, y, value))
				snapshot.flags[cell] |= kSquareWrong;
		}
	}
	snapshot.selected = -1;
	if (fShowKeyboardFocus && fKeyboardX < size && fKeyboardY < size) {
		snapshot.selected = fKeyboardY * size + fKeyboardX;
		snapshot.sameDigit = snapshot.values[snapshot.selected];
	}
	snapshot.pickedDigit = fPickedDigit;
	snapshot.markValidNotes = (fHintFlags & kMarkValidHints) != 0;

	LockScene();
	fScene.SetSnapshot(snapshot);
	UnlockScene();
	WakeScene();
}


SceneState
SudokuView::BuildScene(bigtime_t now, Atlas& atlas, std::vector<Quad>& quads)
{
	return fScene.Build(now, atlas, quads);
}


void
SudokuView::SceneSizeChanged(float width, float height)
{
	fScene.SetSize(width, height);
}


void
SudokuView::SceneColorsChanged(bool dark, rgb_color /*panel*/)
{
	fScene.SetDark(dark);
}


void
SudokuView::_ValuePlaced(uint32 x, uint32 y, uint32 value)
{
	// A wrong digit shakes on the red tile, only with "Mark invalid
	// values"; a correct one swells, and a full and correct row, column
	// or box gets a streak of light (docs/design/SUDOKU.md, choice 3).
	uint32 size = fField->Size();
	if (size > SudokuPlay::kMaxSize)
		return;
	int32 cell = y * size + x;
	bool wrong = (fHintFlags & kMarkInvalid) != 0
		&& !fField->IsValid(x, y, value);
	uint32 groups = 0;
	if (!wrong) {
		uint32 values[SudokuPlay::kMaxCells];
		for (uint32 i = 0; i < size * size; i++)
			values[i] = fField->ValueAt(i % size, i / size);
		groups = SudokuPlay::completed_groups(values, size,
			fField->BlockSize(), x, y);
	}

	bigtime_t now = system_time();
	LockScene();
	if (wrong)
		fScene.Shake(cell, now);
	else {
		fScene.Swell(cell, now);
		if (groups != 0)
			fScene.Streak(groups, x, y, now);
	}
	UnlockScene();
	WakeScene();

	if (Looper() != NULL) {
		BMessage placed(kMsgSudokuPlaced);
		placed.AddBool("correct", !wrong);
		placed.AddInt32("groups", (int32)groups);
		Looper()->PostMessage(&placed);
	}
}


void
SudokuView::_Notify(uint32 what)
{
	if (Looper() == NULL)
		return;
	BMessage message(what);
	if (what == kMsgSudokuNotesChanged)
		message.AddBool("notes", fNotesMode);
	Looper()->PostMessage(&message);
}


void
SudokuView::SetNotesMode(bool notes)
{
	fNotesMode = notes;
}


void
SudokuView::PlaceDigit(uint32 value)
{
	if (!fEditable || !fShowKeyboardFocus || value > fField->Size()
		|| fField->IsInitialValue(fKeyboardX, fKeyboardY))
		return;

	if (fNotesMode && value != 0) {
		// A note goes on or off; a digit in the square makes way for it,
		// as Shift with a digit does in Haiku.
		_PushUndo();
		uint32 hintMask = fField->HintMaskAt(fKeyboardX, fKeyboardY);
		hintMask ^= 1UL << (value - 1);
		fField->SetValueAt(fKeyboardX, fKeyboardY, 0);
		fField->SetHintMaskAt(fKeyboardX, fKeyboardY, hintMask);
		Invalidate();
		return;
	}

	if (value != 0 && fField->ValueAt(fKeyboardX, fKeyboardY) == value)
		return;
	_PushUndo();
	_SetValue(fKeyboardX, fKeyboardY, value);
	Invalidate();
}


void
SudokuView::MoveSelection(int32 dx, int32 dy)
{
	if (fShowKeyboardFocus) {
		SudokuPlay::move_selection(fKeyboardX, fKeyboardY, dx, dy,
			fField->Size());
	}
	fShowKeyboardFocus = true;
	Invalidate();
}


void
SudokuView::SetPickedDigit(uint32 digit)
{
	if (digit > fField->Size())
		digit = 0;
	fPickedDigit = digit;
	_UpdateScene();
}


namespace {

// A hint searches the solution on a thread of its own: a sparse puzzle
// from a file can take the brute-force solver a long time.
struct HintJob {
	SudokuField*	puzzle;
	BMessenger		target;
};

}	// namespace


/*static*/ status_t
SudokuView::_HintThread(void* data)
{
	HintJob* job = static_cast<HintJob*>(data);
	SudokuSolver solver;
	solver.SetTo(job->puzzle);
	solver.ComputeSolutions();

	BMessage reply(kMsgHintSolved);
	if (solver.CountSolutions() > 0) {
		SudokuField* solution = solver.SolutionAt(0);
		uint32 size = solution->Size();
		for (uint32 i = 0; i < size * size; i++)
			reply.AddInt32("solution", solution->ValueAt(i % size, i / size));
	}
	// The view may be gone; then the message goes nowhere.
	job->target.SendMessage(&reply);
	delete job->puzzle;
	delete job;
	return B_OK;
}


void
SudokuView::Hint()
{
	// The solution comes from the given digits alone, so a wrong digit of
	// the player's does not hide it. A Blank game has no given digits:
	// there the digits on the board are the puzzle.
	if (!fEditable || fHintRunning)
		return;
	uint32 size = fField->Size();
	if (size > SudokuPlay::kMaxSize || fField->IsSolved()) {
		beep();
		return;
	}
	bool blank = true;
	for (uint32 i = 0; i < size * size && blank; i++) {
		if (fField->IsInitialValue(i % size, i / size))
			blank = false;
	}

	HintJob* job = new(std::nothrow) HintJob;
	if (job == NULL)
		return;
	job->puzzle = new(std::nothrow) SudokuField(*fField);
	job->target = BMessenger(this);
	if (job->puzzle == NULL) {
		delete job;
		return;
	}
	if (!blank) {
		for (uint32 y = 0; y < size; y++) {
			for (uint32 x = 0; x < size; x++) {
				if (!job->puzzle->IsInitialValue(x, y))
					job->puzzle->SetValueAt(x, y, 0);
			}
		}
	}

	thread_id thread = spawn_thread(_HintThread, "sudoku hint",
		B_LOW_PRIORITY, job);
	if (thread < B_OK) {
		delete job->puzzle;
		delete job;
		beep();
		return;
	}
	fHintRunning = true;
	resume_thread(thread);
}


void
SudokuView::_HintSolved(BMessage* message)
{
	fHintRunning = false;
	uint32 size = fField->Size();
	if (!fEditable || size > SudokuPlay::kMaxSize)
		return;

	uint32 values[SudokuPlay::kMaxCells];
	uint32 solution[SudokuPlay::kMaxCells];
	bool initial[SudokuPlay::kMaxCells];
	bool blank = true;
	for (uint32 i = 0; i < size * size; i++) {
		if (fField->IsInitialValue(i % size, i / size))
			blank = false;
	}
	bool fits = true;
	for (uint32 i = 0; i < size * size; i++) {
		int32 value;
		if (message->FindInt32("solution", i, &value) != B_OK) {
			fits = false;
			break;
		}
		solution[i] = value;
		values[i] = fField->ValueAt(i % size, i / size);
		initial[i] = blank ? values[i] != 0
			: fField->IsInitialValue(i % size, i / size);
		// A new game came while the solver ran.
		if (initial[i] && values[i] != solution[i])
			fits = false;
	}
	if (!fits) {
		beep();
		return;
	}

	int32 picked = fShowKeyboardFocus ? fKeyboardY * size + fKeyboardX : -1;
	int32 cell = SudokuPlay::hint_square(values, solution, initial,
		size * size, picked);
	if (cell < 0) {
		beep();
		return;
	}

	fKeyboardX = cell % size;
	fKeyboardY = cell / size;
	fShowKeyboardFocus = true;
	_PushUndo();
	_SetValue(fKeyboardX, fKeyboardY, solution[cell]);
	Invalidate();
	_Notify(kMsgSudokuHelped);
}


void
SudokuView::ClearUndo()
{
	fUndos.MakeEmpty();
	fRedos.MakeEmpty();
	SendNotices(kUndoRedoChanged);
}


void
SudokuView::FadeBoard(bool out)
{
	LockScene();
	fScene.FadeBoard(out, system_time());
	UnlockScene();
	WakeScene();
}


BSize
SudokuView::MinSize()
{
	return BSize(299, SudokuPlay::Layout::HeightForWidth(300) - 1);
}


BSize
SudokuView::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, B_SIZE_UNLIMITED);
}


BSize
SudokuView::PreferredSize()
{
	// The board of the sketch, 440 at font size 12.
	float side = roundf(be_plain_font->Size() / 12 * 440);
	return BSize(side - 1, SudokuPlay::Layout::HeightForWidth(side) - 1);
}


bool
SudokuView::HasHeightForWidth()
{
	return true;
}


void
SudokuView::GetHeightForWidth(float width, float* min, float* max,
	float* preferred)
{
	// The board stays square, with the number bar under it.
	float height = SudokuPlay::Layout::HeightForWidth(width + 1) - 1;
	if (min != NULL)
		*min = height;
	if (max != NULL)
		*max = height;
	if (preferred != NULL)
		*preferred = height;
}
// SPDX-SnippetEnd
