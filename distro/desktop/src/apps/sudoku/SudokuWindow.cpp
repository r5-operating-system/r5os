/*
 * Copyright 2007-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */


#include "SudokuWindow.h"

#include <stdio.h>

#include <Alert.h>
#include <Application.h>
#include <Catalog.h>
#include <File.h>
#include <FilePanel.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <Menu.h>
#include <MenuBar.h>
#include <MenuItem.h>
#include <Path.h>
#include <Roster.h>

#include <be_apps/Tracker/RecentItems.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <CardLayout.h>
#include <DataIO.h>
#include <GameTime.h>
#include <MessageRunner.h>
#include <PopUpMenu.h>

#include <GameController.h>
#include <HighScoreList.h>
#include <HighScoreView.h>
#include <R5Icons.h>
#include <R5UI.h>
#include <RumblePlayer.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <algorithm>
#include <string.h>

#include "ScoreView.h"
#include "SudokuPlay.h"
// SPDX-SnippetEnd

#include "ProgressWindow.h"
#include "Sudoku.h"
#include "SudokuField.h"
#include "SudokuGenerator.h"
#include "SudokuView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SudokuWindow"


const uint32 kMsgOpenFilePanel = 'opfp';
const uint32 kMsgGenerateSudoku = 'gnsu';
const uint32 kMsgAbortSudokuGenerator = 'asgn';
const uint32 kMsgSudokuGenerated = 'sugn';
const uint32 kMsgMarkInvalid = 'minv';
const uint32 kMsgMarkValidHints = 'mvht';
const uint32 kMsgStoreState = 'stst';
const uint32 kMsgRestoreState = 'rest';
const uint32 kMsgNewBlank = 'new ';
const uint32 kMsgStartAgain = 'stag';
const uint32 kMsgExportAs = 'expt';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const uint32 kMsgNotes = 'r5no';
const uint32 kMsgHint = 'r5hi';
const uint32 kMsgBestTimes = 'r5bt';
const uint32 kMsgMore = 'r5mo';
const uint32 kMsgClockTick = 'r5ck';
const uint32 kMsgSolvedList = 'r5sl';
const uint32 kMsgBestTimesFaded = 'r5bf';
const uint32 kMsgPoll = 'r5po';

const bigtime_t kClockTick = 250000;
const bigtime_t kSolvedPause = 600000;
	// the streak of light plays before the best times come
const bigtime_t kFadeLength = 190000;
	// as Doubles' board fade

using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;
// SPDX-SnippetEnd


enum sudoku_level {
	kEasyLevel		= 0,
	kAdvancedLevel	= 2,
	kHardLevel		= 4,
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The best times are kept per level, in "Sudoku settings" next to Haiku's
// own fields (BHighScoreList writes "high scores easy" and so on).
static int32
level_index(int32 level)
{
	switch (level) {
		case kEasyLevel:
			return 0;
		case kAdvancedLevel:
			return 1;
		case kHardLevel:
			return 2;
	}
	return -1;
}


static const char*
level_variant(int32 index)
{
	static const char* kVariants[] = { "easy", "advanced", "hard" };
	return kVariants[index];
}
// SPDX-SnippetEnd


class GenerateSudoku {
public:
								GenerateSudoku(SudokuField& field, int32 level,
									BMessenger progress, BMessenger target);
								~GenerateSudoku();

			void				Abort();

private:
			void				_Generate();
	static	status_t			_GenerateThread(void* self);

			SudokuField			fField;
			BMessenger			fTarget;
			BMessenger			fProgress;
			thread_id			fThread;
			int32				fLevel;
			bool				fQuit;
};


GenerateSudoku::GenerateSudoku(SudokuField& field, int32 level,
		BMessenger progress, BMessenger target)
	:
	fField(field),
	fTarget(target),
	fProgress(progress),
	fLevel(level),
	fQuit(false)
{
	fThread = spawn_thread(_GenerateThread, "sudoku generator",
		B_LOW_PRIORITY, this);
	if (fThread >= B_OK)
		resume_thread(fThread);
	else
		_Generate();
}


GenerateSudoku::~GenerateSudoku()
{
	Abort();
}


void
GenerateSudoku::Abort()
{
	fQuit = true;

	status_t status;
	wait_for_thread(fThread, &status);
}


void
GenerateSudoku::_Generate()
{
	SudokuGenerator generator;

	bigtime_t start = system_time();
	generator.Generate(&fField, 40 - fLevel * 5, fProgress, &fQuit);
	printf("generated in %g msecs\n", (system_time() - start) / 1000.0);

	BMessage done(kMsgSudokuGenerated);
	if (!fQuit) {
		BMessage field;
		if (fField.Archive(&field, true) == B_OK)
			done.AddMessage("field", &field);
	}

	fTarget.SendMessage(&done);
}


/*static*/ status_t
GenerateSudoku::_GenerateThread(void* _self)
{
	GenerateSudoku* self = (GenerateSudoku*)_self;
	self->_Generate();
	return B_OK;
}


//	#pragma mark -


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SudokuWindow::SudokuWindow()
	:
	BWindow(BRect(0, 0, 467, 621), B_TRANSLATE_SYSTEM_NAME("Sudoku"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fGenerator(NULL),
	fStoredState(NULL),
	fExportFormat(kExportAsText),
	fElapsed(0),
	fRunningSince(0),
	fClockRunner(NULL),
	fDelayRunner(NULL),
	fRankedLevel(-1),
	fHelped(false),
	fSolved(false),
	fGenerating(false),
	fActive(false),
	fMinimized(false),
	fBestTimesShown(false),
	fTimeListed(false),
	fListPending(false),
	fClosing(false),
	fNewTime(0),
	fControllerPlaced(false)
{
	BMessage settings;
	_LoadSettings(settings);

	for (int32 i = 0; i < 3; i++) {
		fLists[i] = new BHighScoreList("Sudoku settings", level_variant(i));
		fLists[i]->SetOrder(BGameKit::B_HIGH_SCORE_LOWER_FIRST);
	}

	if (settings.HasMessage("stored state")) {
		fStoredState = new BMessage;
		if (settings.FindMessage("stored state", fStoredState) != B_OK) {
			delete fStoredState;
			fStoredState = NULL;
		}
	}

	int32 level = 0;
	settings.FindInt32("level", &level);

	// The game in progress keeps its time; a game saved by Haiku's Sudoku
	// has none, and does not count for the best times.
	int64 seconds = 0;
	if (settings.FindInt64("r5 time", &seconds) == B_OK)
		fElapsed = seconds * 1000000;
	if (settings.FindInt32("r5 ranked level", &fRankedLevel) != B_OK
		|| level_index(fRankedLevel) < 0)
		fRankedLevel = -1;
	settings.FindBool("r5 helped", &fHelped);
	settings.FindBool("r5 solved", &fSolved);
	settings.FindBool("r5 listed", &fTimeListed);

	// Doubles' window: glass, the clock at the top right, the board with
	// the number bar, and the glyph row under it (docs/design/SUDOKU.md).
	BAppearanceKit::set_window_glass(this, true);

	fClockView = new ScoreView();
	fSudokuView = new SudokuView("sudoku view", settings);
	fSudokuView->SetRendererTarget(BMessenger(this));

	fBestTimesView = new BHighScoreView("best times");
	fBestTimesView->SetTarget(BMessenger(this));
	fBestTimesView->SetScoreFormat(BGameKit::B_HIGH_SCORE_DETAIL_TIME,
		B_TRANSLATE_COMMENT("TIME", "In capitals A to Z only"));
	fBestTimesView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NONE, NULL);

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fSudokuView);
	fCards->AddView(fBestTimesView);
	fCards->SetVisibleItem((int32)0);

	fUndoButton = new BToolButton("undo", R5_GLYPH_UNDO,
		new BMessage(B_UNDO));
	fUndoButton->SetToolTip(B_TRANSLATE("Undo (Alt+Z)"));
	fNotesButton = new BToolButton("notes", R5_GLYPH_PENCIL,
		new BMessage(kMsgNotes));
	fNotesButton->SetToggle(true);
	fNotesButton->SetToolTip(B_TRANSLATE("Notes (N)"));
	BToolButton* hint = new BToolButton("hint", R5_GLYPH_LIGHT_BULB,
		new BMessage(kMsgHint));
	hint->SetToolTip(B_TRANSLATE("Hint (H)"));
	BToolButton* newGame = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgGenerateSudoku));
	newGame->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	BToolButton* bestTimes = new BToolButton("best times button",
		R5_GLYPH_TROPHY, new BMessage(kMsgBestTimes));
	bestTimes->SetToolTip(B_TRANSLATE("Best times (Alt+H)"));
	fMoreButton = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fMoreButton->SetToolTip(B_TRANSLATE("More"));
	fGlyphButtons[0] = fUndoButton;
	fGlyphButtons[1] = fNotesButton;
	fGlyphButtons[2] = hint;
	fGlyphButtons[3] = newGame;
	fGlyphButtons[4] = bestTimes;
	fGlyphButtons[5] = fMoreButton;

	BLayoutBuilder::Group<>(this, B_VERTICAL, 10)
		.SetInsets(14)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fClockView)
			.End()
		.Add(cards)
		.AddGroup(B_HORIZONTAL, 10)
			.AddGlue()
			.Add(fUndoButton)
			.Add(fNotesButton)
			.Add(hint)
			.Add(newGame)
			.Add(bestTimes)
			.Add(fMoreButton)
			.AddGlue()
			.End();
	fUndoButton->SetTarget(fSudokuView);

	_BuildMoreMenu();

	// Alt is R5's command key. The items of the more menu show these keys,
	// but a pop-up menu does not take them itself.
	AddShortcut('Z', B_COMMAND_KEY, new BMessage(B_UNDO), fSudokuView);
	AddShortcut('Z', B_COMMAND_KEY | B_SHIFT_KEY, new BMessage(B_REDO),
		fSudokuView);
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgGenerateSudoku));
	AddShortcut('O', B_COMMAND_KEY, new BMessage(kMsgOpenFilePanel));
	AddShortcut('C', B_COMMAND_KEY, new BMessage(B_COPY));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgBestTimes));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	fOpenPanel = new BFilePanel(B_OPEN_PANEL);
	fOpenPanel->SetTarget(this);
	fSavePanel = new BFilePanel(B_SAVE_PANEL);
	fSavePanel->SetTarget(this);

	_SetLevel(level);

	fSudokuView->StartWatching(this, kUndoRedoChanged);
		// we like to know whenever the undo/redo state changes

	fProgressWindow = new ProgressWindow(this,
		new BMessage(kMsgAbortSudokuGenerator));

	// A frame that Haiku's Sudoku saved is too small for the new window.
	BRect frame;
	bool placed = settings.HasInt64("r5 time")
		&& settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid();
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
	if (!placed || Frame().Width() < 300) {
		// First start, or a frame too small to play in: the preferred
		// size, in the middle of the screen, as Doubles.
		ResizeToPreferred();
		CenterOnScreen();
	} else {
		// A saved place on a screen that has since become smaller: back
		// on the screen, tab and border included.
		MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	}

	_UpdateUndo();
	_UpdateClock();

	if (fSudokuView->Field()->IsEmpty())
		PostMessage(kMsgGenerateSudoku);
}
// SPDX-SnippetEnd


SudokuWindow::~SudokuWindow()
{
	delete fOpenPanel;
	delete fSavePanel;
	delete fGenerator;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	delete fClockRunner;
	delete fDelayRunner;
	fController.Close();
	delete fMoreMenu;
	for (int32 i = 0; i < 3; i++)
		delete fLists[i];
// SPDX-SnippetEnd

	if (fProgressWindow->Lock())
		fProgressWindow->Quit();
}


status_t
SudokuWindow::_OpenSettings(BFile& file, uint32 mode)
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return B_ERROR;

	path.Append("Sudoku settings");

	return file.SetTo(path.Path(), mode);
}


status_t
SudokuWindow::_LoadSettings(BMessage& settings)
{
	BFile file;
	status_t status = _OpenSettings(file, B_READ_ONLY);
	if (status != B_OK)
		return status;

	return settings.Unflatten(&file);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
SudokuWindow::_SaveSettings()
{
	// The best times live in the same file: keep their fields.
	BMessage previous;
	_LoadSettings(previous);

	BPath path;
	status_t status = find_directory(B_USER_SETTINGS_DIRECTORY, &path);
	if (status == B_OK)
		status = path.Append("Sudoku settings");
	if (status != B_OK)
		return status;

	BMessage settings('sudo');
	status = settings.AddRect("window frame", Frame());
	if (status == B_OK)
		status = fSudokuView->SaveState(settings);
	if (status == B_OK && fStoredState != NULL)
		status = settings.AddMessage("stored state", fStoredState);
	if (status == B_OK)
		status = settings.AddInt32("level", _Level());
	if (status == B_OK)
		status = settings.AddInt64("r5 time", _Elapsed() / 1000000);
	if (status == B_OK)
		status = settings.AddInt32("r5 ranked level", fRankedLevel);
	if (status == B_OK)
		status = settings.AddBool("r5 helped", fHelped);
	if (status == B_OK)
		status = settings.AddBool("r5 solved", fSolved);
	if (status == B_OK)
		status = settings.AddBool("r5 listed", fTimeListed);

	char* name;
	type_code type;
	int32 count;
	for (int32 i = 0; status == B_OK && previous.GetInfo(B_MESSAGE_TYPE, i,
			&name, &type, &count) == B_OK; i++) {
		if (strncmp(name, "high scores ", 12) != 0)
			continue;
		BMessage list;
		if (previous.FindMessage(name, &list) == B_OK)
			status = settings.AddMessage(name, &list);
	}

	// A new file beside it, renamed over it (libr5ui), so a crash never
	// leaves half a file.
	BMallocIO data;
	if (status == B_OK)
		status = settings.Flatten(&data);
	if (status == B_OK)
		status = r5_replace_file(path.Path(), data.Buffer(),
			data.BufferLength());

	return status;
}
// SPDX-SnippetEnd


void
SudokuWindow::_ResetStoredState()
{
	delete fStoredState;
	fStoredState = NULL;
	fRestoreStateItem->SetEnabled(false);
}


void
SudokuWindow::_MessageDropped(BMessage* message)
{
	status_t status = B_MESSAGE_NOT_UNDERSTOOD;
	bool hasRef = false;

	entry_ref ref;
	if (message->FindRef("refs", &ref) != B_OK) {
		const void* data;
		ssize_t size;
		if (message->FindData("text/plain", B_MIME_TYPE, &data,
				&size) == B_OK) {
			status = fSudokuView->SetTo((const char*)data);
		} else
			return;
	} else {
		status = fSudokuView->SetTo(ref);
		if (status == B_OK)
			be_roster->AddToRecentDocuments(&ref, kSignature);

		BEntry entry(&ref);
		entry_ref parent;
		if (entry.GetParent(&entry) == B_OK
			&& entry.GetRef(&parent) == B_OK)
			fSavePanel->SetPanelDirectory(&parent);

		hasRef = true;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK)
		_StartGame(-1);
// SPDX-SnippetEnd

	if (status < B_OK) {
		char buffer[1024];
		if (hasRef) {
			snprintf(buffer, sizeof(buffer),
				B_TRANSLATE("Could not open \"%s\":\n%s\n"), ref.name,
				strerror(status));
		} else {
			snprintf(buffer, sizeof(buffer),
				B_TRANSLATE("Could not set Sudoku:\n%s\n"),
				strerror(status));
		}

		BAlert* alert = new BAlert(B_TRANSLATE("Sudoku request"),
			buffer, B_TRANSLATE("OK"), NULL, NULL,
			B_WIDTH_AS_USUAL, B_STOP_ALERT);
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
	}
}


void
SudokuWindow::_Generate(int32 level)
{
	if (fGenerator != NULL)
		delete fGenerator;

	fSudokuView->SetEditable(false);
	fProgressWindow->Start(this);
	_ResetStoredState();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fBestTimesShown)
		_CloseBestTimes();
	fGenerating = true;
	_UpdateClock();
// SPDX-SnippetEnd

	fGenerator = new GenerateSudoku(*fSudokuView->Field(), level,
		fProgressWindow, this);
}


void
SudokuWindow::MessageReceived(BMessage* message)
{
	if (message->WasDropped()) {
		_MessageDropped(message);
		return;
	}

	switch (message->what) {
		case kMsgOpenFilePanel:
			fOpenPanel->Show();
			break;

		case B_REFS_RECEIVED:
		case B_SIMPLE_DATA:
			_MessageDropped(message);
			break;

		case kMsgGenerateSudoku:
		{
			int32 level;
			if (message->FindInt32("level", &level) != B_OK)
				level = _Level();

			_SetLevel(level);
			_Generate(level);
			break;
		}
		case kMsgAbortSudokuGenerator:
			if (fGenerator != NULL)
				fGenerator->Abort();
			break;
		case kMsgSudokuGenerated:
		{
			BMessage archive;
			if (message->FindMessage("field", &archive) == B_OK) {
				SudokuField* field = new SudokuField(&archive);
				fSudokuView->SetTo(field);
			}
			fSudokuView->SetEditable(true);
			fProgressWindow->Stop();

			delete fGenerator;
			fGenerator = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fGenerating = false;
			if (message->HasMessage("field"))
				_StartGame(level_index(_Level()) >= 0 ? _Level() : -1);
			else
				_UpdateClock();
// SPDX-SnippetEnd
			break;
		}

		case kMsgExportAs:
		{
			if (message->FindInt32("as", (int32 *)&fExportFormat) < B_OK)
				fExportFormat = kExportAsText;
			fSavePanel->Show();
			break;
		}

		case B_COPY:
			fSudokuView->CopyToClipboard();
			break;

		case B_SAVE_REQUESTED:
		{
			entry_ref directoryRef;
			const char* name;
			if (message->FindRef("directory", &directoryRef) != B_OK
				|| message->FindString("name", &name) != B_OK)
				break;

			BDirectory directory(&directoryRef);
			BEntry entry(&directory, name);

			entry_ref ref;
			if (entry.GetRef(&ref) == B_OK)
				fSudokuView->SaveTo(ref, fExportFormat);
			break;
		}

		case kMsgNewBlank:
			_ResetStoredState();
			fSudokuView->ClearAll();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			_StartGame(-1);
// SPDX-SnippetEnd
			break;

		case kMsgStartAgain:
			fSudokuView->ClearChanged();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fSolved = false;
			fListPending = false;
			_UpdateClock();
// SPDX-SnippetEnd
			break;

		case kMsgMarkInvalid:
		case kMsgMarkValidHints:
		{
			BMenuItem* item;
			if (message->FindPointer("source", (void**)&item) != B_OK)
				return;

			uint32 flag = message->what == kMsgMarkInvalid
				? kMarkInvalid : kMarkValidHints;

			item->SetMarked(!item->IsMarked());
			if (item->IsMarked())
				fSudokuView->SetHintFlags(fSudokuView->HintFlags() | flag);
			else
				fSudokuView->SetHintFlags(fSudokuView->HintFlags() & ~flag);
			break;
		}

		case kMsgStoreState:
			delete fStoredState;
			fStoredState = new BMessage;
			fSudokuView->Field()->Archive(fStoredState, true);
			fRestoreStateItem->SetEnabled(true);
			break;

		case kMsgRestoreState:
		{
			if (fStoredState == NULL)
				break;

			SudokuField* field = new SudokuField(fStoredState);
			fSudokuView->SetTo(field);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fSolved = false;
			fListPending = false;
			_UpdateClock();
// SPDX-SnippetEnd
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kMsgSudokuSolved:
			// No alert: the clock stops, and a time that makes the list
			// of its level opens it (docs/design/SUDOKU.md, choice 2).
			_Solved();
			break;

		case kMsgNotes:
			fSudokuView->SetNotesMode(fNotesButton->Value() == B_CONTROL_ON);
			fSudokuView->MakeFocus(true);
			break;
		case kMsgSudokuNotesChanged:
		{
			bool notes;
			if (message->FindBool("notes", &notes) == B_OK)
				fNotesButton->SetValue(notes ? B_CONTROL_ON : B_CONTROL_OFF);
			break;
		}
		case kMsgHint:
			if (!fBestTimesShown)
				fSudokuView->Hint();
			fSudokuView->MakeFocus(true);
			break;
		case kMsgSudokuHelped:
			// A helped game does not count, also when it was solved just
			// before and its list still waits.
			fHelped = true;
			fListPending = false;
			break;
		case kMsgSudokuPlaced:
		{
			bool correct = true;
			int32 groups = 0;
			message->FindBool("correct", &correct);
			message->FindInt32("groups", &groups);
			if (!correct)
				_Rumble(BGameKit::B_RUMBLE_BUMP, 1);
			else
				_Rumble(BGameKit::B_RUMBLE_TICK, groups != 0 ? 0.7f : 0.3f);
			if (fSolved && !fSudokuView->Field()->IsSolved()) {
				// A digit was taken back after the end: play on.
				fSolved = false;
				fListPending = false;
				_UpdateClock();
			}
			break;
		}

		case kMsgBestTimes:
			if (fBestTimesShown) {
				if (!fBestTimesView->IsEnteringName())
					_CloseBestTimes();
			} else
				_ShowBestTimes(false);
			break;
		case kMsgSolvedList:
			delete fDelayRunner;
			fDelayRunner = NULL;
			fListPending = false;
			// An undo or a hint during the pause takes the game back.
			if (!fSolved || fHelped || fTimeListed)
				break;
			if (fBestTimesShown)
				_CloseBestTimes();
			_ShowBestTimes(true);
			break;
		case kMsgBestTimesFaded:
			delete fDelayRunner;
			fDelayRunner = NULL;
			if (fBestTimesShown) {
				fCards->SetVisibleItem((int32)1);
				fBestTimesView->MakeFocus(true);
			}
			break;
		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseBestTimes();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_CloseBestTimes();
			PostMessage(kMsgGenerateSudoku);
			break;
		case BGameKit::B_HIGH_SCORE_NAME_ENTERED:
			// BHighScoreView saved the list; it stays open until Escape.
			_UpdateClock();
			break;

		case kMsgMore:
			_ShowMoreMenu();
			break;
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
			break;
		case kMsgClockTick:
			_UpdateClock();
			break;

		case kMsgPoll:
			_PollController();
			break;
		case B_GAME_CONTROLLER_ADDED:
			fController.Open(BMessenger(this), kMsgPoll);
			break;
		case B_GAME_CONTROLLER_REMOVED:
		{
			const char* device;
			if (fController.IsOpen()
				&& message->FindString("device", &device) == B_OK
				&& strcmp(device, fController.DeviceName()) == 0) {
				fController.Close();
				fController.Open(BMessenger(this), kMsgPoll);
			}
			break;
		}

		case kMsgRendererStopped:
			fSudokuView->JoinRenderThread();
			// The surface is let go: now the application may quit, which
			// asks this window again, as in Doubles. This also finishes a
			// quit that came from the application (Alt+Q, shut down).
			if (fClosing)
				be_app->PostMessage(B_QUIT_REQUESTED);
			break;
// SPDX-SnippetEnd

		case B_OBSERVER_NOTICE_CHANGE:
		{
			int32 what;
			if (message->FindInt32(B_OBSERVE_WHAT_CHANGE, &what) != B_OK)
				break;

			if (what == kUndoRedoChanged) {
				fUndoItem->SetEnabled(fSudokuView->CanUndo());
				fRedoItem->SetEnabled(fSudokuView->CanRedo());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				fUndoButton->SetEnabled(fSudokuView->CanUndo());
				// An undo out of a solved board: play on, the clock runs.
				if (fSolved && !fSudokuView->Field()->IsSolved()) {
					fSolved = false;
					fListPending = false;
					_UpdateClock();
				}
// SPDX-SnippetEnd
			}
			break;
		}

		default:
			BWindow::MessageReceived(message);
			break;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
SudokuWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		// A name being typed: the row is saved under the name it started
		// with, not lost.
		if (fBestTimesView->IsEnteringName())
			fBestTimesView->CancelNameEntry();
		// Solved just before quitting: the time goes on the list anyway.
		if (fListPending)
			_ListTimeQuietly();
		_SaveSettings();
		fController.StopRumble();
	}
	// The render thread lets go of the window surface first, as in
	// Doubles; it sends kMsgRendererStopped, and that closes the window.
	return fSudokuView->StopRendering();
}
// SPDX-SnippetEnd


int32
SudokuWindow::_Level() const
{
	BMenuItem* item = fNewMenu->FindMarked();
	if (item == NULL)
		return 0;

	BMessage* message = item->Message();
	if (message == NULL)
		return 0;

	return message->FindInt32("level");
}


void
SudokuWindow::_SetLevel(int32 level)
{
	for (int32 i = 0; i < fNewMenu->CountItems(); i++) {
		BMenuItem* item = fNewMenu->ItemAt(i);

		BMessage* message = item->Message();
		if (message != NULL && message->HasInt32("level")
			&& message->FindInt32("level") == level)
			item->SetMarked(true);
		else
			item->SetMarked(false);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - R5: the window around the glass board


void
SudokuWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view lets the window's glass show through, the board too
		// (#5613: its corners and the strip of the number bar). Each keeps
		// the panel colour as its view colour, so it is erased (at alpha
		// 0) before it draws again; the buttons are named by pointer, as
		// in Doubles.
		BView* glass[] = { fCards->Owner(), fBestTimesView, fClockView,
			fGlyphButtons[0], fGlyphButtons[1], fGlyphButtons[2],
			fGlyphButtons[3], fGlyphButtons[4], fGlyphButtons[5],
			fSudokuView };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		fSudokuView->StartRendering();
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


void
SudokuWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		fController.StopRumble();
		fController.Reset();
	}
	_UpdateClock();
	BWindow::WindowActivated(active);
}


void
SudokuWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	fSudokuView->SetMinimized(minimize);
	_UpdateClock();
	BWindow::Minimize(minimize);
}


void
SudokuWindow::_BuildMoreMenu()
{
	// Haiku's other commands, under the more button (docs/design/
	// SUDOKU.md, choice 4).
	fMoreMenu = new BPopUpMenu("more", false, false);

	fMoreMenu->AddItem(fUndoItem = new BMenuItem(B_TRANSLATE("Undo"),
		new BMessage(B_UNDO), 'Z'));
	fMoreMenu->AddItem(fRedoItem = new BMenuItem(B_TRANSLATE("Redo"),
		new BMessage(B_REDO), 'Z', B_SHIFT_KEY));
	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Start again"),
		new BMessage(kMsgStartAgain)));
	fMoreMenu->AddSeparatorItem();

	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Snapshot current"),
		new BMessage(kMsgStoreState)));
	fMoreMenu->AddItem(fRestoreStateItem = new BMenuItem(
		B_TRANSLATE("Restore snapshot"), new BMessage(kMsgRestoreState)));
	fRestoreStateItem->SetEnabled(fStoredState != NULL);
	fMoreMenu->AddSeparatorItem();

	BMenu* recentsMenu = BRecentFilesList::NewFileListMenu(
		B_TRANSLATE("Open file" B_UTF8_ELLIPSIS), NULL, NULL, this, 10, false,
		NULL, kSignature);
	BMenuItem* item = new BMenuItem(recentsMenu,
		new BMessage(kMsgOpenFilePanel));
	item->SetShortcut('O', B_COMMAND_KEY);
	fMoreMenu->AddItem(item);

	BMenu* subMenu = new BMenu(B_TRANSLATE("Export as" B_UTF8_ELLIPSIS));
	BMessage* message = new BMessage(kMsgExportAs);
	message->AddInt32("as", kExportAsText);
	subMenu->AddItem(new BMenuItem(B_TRANSLATE("Text"), message));
	message = new BMessage(kMsgExportAs);
	message->AddInt32("as", kExportAsHTML);
	subMenu->AddItem(new BMenuItem(B_TRANSLATE("HTML"), message));
	subMenu->SetTargetForItems(this);
	fMoreMenu->AddItem(subMenu);
	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Copy"),
		new BMessage(B_COPY), 'C'));
	fMoreMenu->AddSeparatorItem();

	fMoreMenu->AddItem(fMarkInvalidItem = new BMenuItem(
		B_TRANSLATE("Mark invalid values"), new BMessage(kMsgMarkInvalid)));
	fMarkInvalidItem->SetMarked((fSudokuView->HintFlags() & kMarkInvalid)
		!= 0);
	fMoreMenu->AddItem(fMarkValidHintsItem = new BMenuItem(
		B_TRANSLATE("Mark valid hints"), new BMessage(kMsgMarkValidHints)));
	fMarkValidHintsItem->SetMarked(
		(fSudokuView->HintFlags() & kMarkValidHints) != 0);
	fMoreMenu->AddSeparatorItem();

	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Set all hints"),
		new BMessage(kMsgSetAllHints)));
	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Solve single field"),
		new BMessage(kMsgSolveSingle)));
	fMoreMenu->AddItem(new BMenuItem(B_TRANSLATE("Solve"),
		new BMessage(kMsgSolveSudoku)));
	fMoreMenu->AddSeparatorItem();

	fNewMenu = new BMenu(B_TRANSLATE("New game"));
	message = new BMessage(kMsgGenerateSudoku);
	message->AddInt32("level", kEasyLevel);
	fNewMenu->AddItem(new BMenuItem(B_TRANSLATE("Easy"), message));
	message = new BMessage(kMsgGenerateSudoku);
	message->AddInt32("level", kAdvancedLevel);
	fNewMenu->AddItem(new BMenuItem(B_TRANSLATE("Advanced"), message));
	message = new BMessage(kMsgGenerateSudoku);
	message->AddInt32("level", kHardLevel);
	fNewMenu->AddItem(new BMenuItem(B_TRANSLATE("Hard"), message));
	fNewMenu->AddSeparatorItem();
	fNewMenu->AddItem(new BMenuItem(B_TRANSLATE("Blank"),
		new BMessage(kMsgNewBlank)));
	fNewMenu->SetTargetForItems(this);
	fMoreMenu->AddItem(new BMenuItem(fNewMenu,
		new BMessage(kMsgGenerateSudoku)));
	fMoreMenu->AddSeparatorItem();

	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Sudoku" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED));
	about->SetShortcut('?', B_COMMAND_KEY);
	fMoreMenu->AddItem(about);

	fMoreMenu->SetTargetForItems(this);
	// Undo, the hints and the solver are the board's.
	const uint32 kBoardCommands[] = { B_UNDO, B_REDO, kMsgSetAllHints,
		kMsgSolveSingle, kMsgSolveSudoku };
	for (int32 i = 0; i < fMoreMenu->CountItems(); i++) {
		BMenuItem* boardItem = fMoreMenu->ItemAt(i);
		for (size_t j = 0; j < sizeof(kBoardCommands) / sizeof(uint32); j++) {
			if (boardItem->Command() == kBoardCommands[j])
				boardItem->SetTarget(fSudokuView);
		}
	}
	about->SetTarget(be_app);
}


void
SudokuWindow::_ShowMoreMenu()
{
	BRect frame = fMoreButton->ConvertToScreen(fMoreButton->Bounds());
	fMoreMenu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame,
		true);
}


void
SudokuWindow::_UpdateUndo()
{
	fUndoItem->SetEnabled(fSudokuView->CanUndo());
	fRedoItem->SetEnabled(fSudokuView->CanRedo());
	fUndoButton->SetEnabled(fSudokuView->CanUndo());
}


// #pragma mark - the clock


void
SudokuWindow::_StartGame(int32 rankedLevel)
{
	// A time solved just before (a new game during the pause before its
	// list) still gets its place.
	if (fListPending)
		_ListTimeQuietly();
	fElapsed = 0;
	fRunningSince = 0;
	fRankedLevel = level_index(rankedLevel) >= 0 ? rankedLevel : -1;
	fHelped = false;
	fSolved = false;
	fTimeListed = false;
	fListPending = false;
	fControllerPlaced = false;
	fSudokuView->ClearUndo();
	fSudokuView->SetPickedDigit(0);
	_UpdateClock();
}


bool
SudokuWindow::_ClockShouldRun() const
{
	// It stops while the window is in the background, minimized, while a
	// game is made and while the best times are shown.
	return !fSolved && !fGenerating && fActive && !fMinimized
		&& !fBestTimesShown && !fClosing;
}


bigtime_t
SudokuWindow::_Elapsed() const
{
	if (fRunningSince == 0)
		return fElapsed;
	return fElapsed + system_time() - fRunningSince;
}


void
SudokuWindow::_UpdateClock()
{
	bool run = _ClockShouldRun();
	if (run && fRunningSince == 0) {
		fRunningSince = system_time();
		delete fClockRunner;
		BMessage tick(kMsgClockTick);
		fClockRunner = new BMessageRunner(BMessenger(this), &tick,
			kClockTick);
	} else if (!run && fRunningSince != 0) {
		fElapsed += system_time() - fRunningSince;
		fRunningSince = 0;
		delete fClockRunner;
		fClockRunner = NULL;
	}

	// The time at the top right, and the best time of this level behind
	// the crown (docs/design/SUDOKU.md, "Look").
	char time[32];
	BGameKit::format_game_time(_Elapsed() / 1000000, time, sizeof(time));
	char best[32];
	strlcpy(best, "-", sizeof(best));
	int32 level = fRankedLevel >= 0 ? fRankedLevel : _Level();
	BHighScoreList* list = _List(level);
	BGameKit::high_score_entry entry;
	if (list != NULL && list->GetEntry(0, &entry) == B_OK)
		BGameKit::format_game_time(entry.score, best, sizeof(best));

	// The tooltip names the best time only, so it stays the same while
	// the clock runs.
	BString label(B_TRANSLATE("Your time; the best time of this level is "
		"%best%"));
	label.ReplaceFirst("%best%", best);
	fClockView->SetTexts(time, best, label.String());
}


void
SudokuWindow::_Solved()
{
	if (fSolved)
		return;
	fSolved = true;
	_UpdateClock();

	if (fControllerPlaced) {
		BGameKit::rumble_step steps[
			BGameKit::BRumblePlayer::B_RUMBLE_MAX_STEPS];
		int32 count = BGameKit::BRumblePlayer::GetPattern(
			BGameKit::B_RUMBLE_WAVE, 1, steps,
			BGameKit::BRumblePlayer::B_RUMBLE_MAX_STEPS);
		if (fActive)
			fController.Rumble(steps, count);
	}

	// Only a generated game played without help counts.
	BHighScoreList* list = _List(fRankedLevel);
	if (list != NULL && !fHelped && !fTimeListed) {
		list->Load();
		fNewTime = std::max((int64)1, (int64)(_Elapsed() / 1000000));
		if (list->PlaceFor(fNewTime) >= 0) {
			fListPending = true;
			delete fDelayRunner;
			BMessage show(kMsgSolvedList);
			fDelayRunner = new BMessageRunner(BMessenger(this), &show,
				kSolvedPause, 1);
		}
	}
	_SaveSettings();
}


// #pragma mark - the best times


BHighScoreList*
SudokuWindow::_List(int32 level) const
{
	int32 index = level_index(level);
	return index >= 0 ? fLists[index] : NULL;
}


void
SudokuWindow::_ShowBestTimes(bool newEntry)
{
	if (fBestTimesShown)
		return;
	int32 level = fRankedLevel >= 0 ? fRankedLevel : _Level();
	BHighScoreList* list = _List(level);
	if (list == NULL)
		return;
	// The cup pressed during the pause before a solved game's list: this
	// is that list, with its new row, if the game still counts (not taken
	// back, not helped, not listed). Its delayed message is taken away
	// below by the fade.
	if (fListPending) {
		fListPending = false;
		if (fSolved && !fHelped && !fTimeListed)
			newEntry = true;
	}
	fBestTimesShown = true;
	_UpdateClock();

	list->Load();
	fBestTimesView->SetList(list);
	const char* title;
	switch (level) {
		case kAdvancedLevel:
			title = B_TRANSLATE_COMMENT("BEST TIMES ADVANCED",
				"In capitals A to Z only");
			break;
		case kHardLevel:
			title = B_TRANSLATE_COMMENT("BEST TIMES HARD",
				"In capitals A to Z only");
			break;
		default:
			title = B_TRANSLATE_COMMENT("BEST TIMES EASY",
				"In capitals A to Z only");
			break;
	}
	fBestTimesView->SetTitle(title);

	if (newEntry && !fTimeListed) {
		fTimeListed = true;
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		BHighScoreList::GetDefaultName(name, sizeof(name));
		int32 index = list->Add(name, fNewTime, 0);
		if (index >= 0)
			fBestTimesView->StartNameEntry(index, name);
	}

	// As in Doubles: the board fades out, then the pixels stand on the
	// window's glass in its place.
	fSudokuView->FadeBoard(true);
	delete fDelayRunner;
	BMessage faded(kMsgBestTimesFaded);
	fDelayRunner = new BMessageRunner(BMessenger(this), &faded, kFadeLength,
		1);
}


void
SudokuWindow::_ListTimeQuietly()
{
	fListPending = false;
	BHighScoreList* list = _List(fRankedLevel);
	if (list == NULL || !fSolved || fHelped || fTimeListed)
		return;
	fTimeListed = true;
	list->Load();
	char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	BHighScoreList::GetDefaultName(name, sizeof(name));
	if (list->Add(name, fNewTime, 0) >= 0)
		list->Save();
}


void
SudokuWindow::_CloseBestTimes()
{
	if (!fBestTimesShown)
		return;
	if (fBestTimesView->IsEnteringName())
		fBestTimesView->CancelNameEntry();
	fBestTimesShown = false;
	fCards->SetVisibleItem((int32)0);
	fSudokuView->FadeBoard(false);
	fSudokuView->MakeFocus(true);
	_UpdateClock();
}


// #pragma mark - the game controller


void
SudokuWindow::_Rumble(int32 pattern, float strength)
{
	if (fActive && fControllerPlaced)
		fController.Rumble((BGameKit::rumble_pattern)pattern, strength);
}


void
SudokuWindow::_PollController()
{
	if (!fController.IsOpen() || !fActive)
		return;
	uint32 pressed;
	int32 stick;
	if (!fController.Poll(pressed, stick))
		return;
	if (pressed == 0 && stick < 0)
		return;

	bool buttonA = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	bool buttonB = (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0;

	if (fBestTimesShown) {
		if (fBestTimesView->IsEnteringName())
			return;
		if (buttonA) {
			_CloseBestTimes();
			PostMessage(kMsgGenerateSudoku);
		} else if (buttonB)
			_CloseBestTimes();
		return;
	}

	// The d-pad or the left stick move, the shoulders pick a digit, A
	// puts it in, B undoes, X switches notes and Y gives a hint
	// (docs/design/SUDOKU.md, choice 1).
	fControllerPlaced = true;
	switch (ControllerInput::Direction(pressed, stick)) {
		case kStickLeft:
			fSudokuView->MoveSelection(-1, 0);
			break;
		case kStickRight:
			fSudokuView->MoveSelection(1, 0);
			break;
		case kStickUp:
			fSudokuView->MoveSelection(0, -1);
			break;
		case kStickDown:
			fSudokuView->MoveSelection(0, 1);
			break;
	}

	uint32 size = fSudokuView->Field()->Size();
	uint32 digit = fSudokuView->PickedDigit();
	if ((pressed & (1u << B_CONTROLLER_BUTTON_LEFT_SHOULDER)) != 0)
		fSudokuView->SetPickedDigit(SudokuPlay::next_digit(digit, -1, size));
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_RIGHT_SHOULDER)) != 0)
		fSudokuView->SetPickedDigit(SudokuPlay::next_digit(digit, 1, size));

	if (buttonA) {
		if (fSudokuView->PickedDigit() == 0)
			fSudokuView->SetPickedDigit(1);
		else {
			if (!fSudokuView->HasSelection())
				fSudokuView->MoveSelection(0, 0);
			fSudokuView->PlaceDigit(fSudokuView->PickedDigit());
		}
	} else if (buttonB)
		fSudokuView->Undo();
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_X)) != 0) {
		fNotesButton->SetValue(fSudokuView->NotesMode()
			? B_CONTROL_OFF : B_CONTROL_ON);
		fSudokuView->SetNotesMode(!fSudokuView->NotesMode());
	} else if ((pressed & (1u << B_CONTROLLER_BUTTON_Y)) != 0)
		fSudokuView->Hint();
}
// SPDX-SnippetEnd
