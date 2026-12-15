/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the window, the game around the board, the settings and the
 * game controller.
 */


#include "DoublesWindow.h"

#include <Alert.h>
#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
#include <GroupLayout.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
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
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "BoardView.h"
#include "DoublesApp.h"
#include "ScoreView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DoublesWindow"


using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;
using BGameKit::BRumblePlayer;


namespace {

enum {
	kMsgNewGame = 'dnew',
	kMsgToggleSize = 'dtsz',
	kMsgSize = 'dsiz',
		// "size": int32
	kMsgSizeAnswer = 'dsza',
		// from the BAlert: "which", and "size"
	kMsgHighScores = 'dhsc',
	kMsgMore = 'dmor',
	kMsgWinCard = 'dwin',
	kMsgGameOverCard = 'dlos',
	kMsgGameOverList = 'dgol',
	kMsgHighScoresFaded = 'dhsf',
	kMsgPoll = 'dpol',
	kMsgSave = 'dsav'
};

const char* kSettingsName = "Doubles";
	// ~/config/settings/Doubles, shared with BHighScoreList

const bigtime_t kPartyLength = 2650000;
	// the 2048 party, then the "You won" card
const bigtime_t kGameOverPause = 500000;
const bigtime_t kFadeLength = 190000;
const bigtime_t kPollInterval = 16000;
const bigtime_t kSaveDelay = 1000000;
const int16 kStickOn = 20000;
const int16 kStickOff = 12000;


int32
size_index(int32 size)
{
	return size == 5 ? 1 : 0;
}


const char*
size_variant(int32 size)
{
	return size == 5 ? "5x5" : "4x4";
}


}	// namespace


DoublesWindow::DoublesWindow()
	:
	BWindow(BRect(0, 0, 469, 599), B_TRANSLATE_SYSTEM_NAME("Doubles"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS | B_QUIT_ON_WINDOW_CLOSE),
	fBoard(4, (uint32)(system_time() ^ real_time_clock_usecs())),
	fOver(false),
	fHighScoresShown(false),
	fScoreListed(false),
	fNewGameAfterList(false),
	fClosing(false),
	fPendingSize(0),
	fDelayRunner(NULL),
	fSaveRunner(NULL),
	fController(NULL),
	fRumble(NULL),
	fPollRunner(NULL),
	fControllerButtons(0),
	fStickDirection(-1),
	fActive(false)
{
	fBest[0] = 0;
	fBest[1] = 0;
	fLists[0] = new BHighScoreList(kSettingsName, size_variant(4));
	fLists[1] = new BHighScoreList(kSettingsName, size_variant(5));

	BAppearanceKit::set_window_glass(this, true);

	fScoreView = new ScoreView();
	fBoardView = new BoardView();
	fBoardView->SetTarget(BMessenger(this));
	fBoardView->SetCardTexts(B_TRANSLATE("You won!"),
		B_TRANSLATE("No moves left"), B_TRANSLATE("Doubles, from R5"),
		B_TRANSLATE("Keep going"), B_TRANSLATE("New game"));

	fHighScoreView = new BHighScoreView("high scores");
	fHighScoreView->SetTarget(BMessenger(this));
	fHighScoreView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NUMBER,
		B_TRANSLATE_COMMENT("TILE",
			"The highest tile of a game, in capitals A to Z only"));

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fBoardView);
	fCards->AddView(fHighScoreView);
	fCards->SetVisibleItem((int32)0);

	// The glyph row under the board: no words, a tooltip with the name
	// and the key (docs/design/DOUBLES.md, "Look").
	BToolButton* undo = new BToolButton("undo", R5_GLYPH_UNDO,
		new BMessage(kMsgUndo));
	undo->SetToolTip(B_TRANSLATE("Undo (Alt+Z)"));
	BToolButton* newGame = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	newGame->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	BToolButton* size = new BToolButton("board size", R5_GLYPH_GRID,
		new BMessage(kMsgToggleSize));
	size->SetToolTip(B_TRANSLATE("Board 4 x 4 or 5 x 5 (Alt+4, Alt+5)"));
	BToolButton* scores = new BToolButton("high scores", R5_GLYPH_TROPHY,
		new BMessage(kMsgHighScores));
	scores->SetToolTip(B_TRANSLATE("High scores (Alt+H)"));
	BToolButton* more = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	more->SetToolTip(B_TRANSLATE("More"));
	fUndoButton = undo;
	fMoreButton = more;
	fGlyphButtons[0] = undo;
	fGlyphButtons[1] = newGame;
	fGlyphButtons[2] = size;
	fGlyphButtons[3] = scores;
	fGlyphButtons[4] = more;

	BLayoutBuilder::Group<>(this, B_VERTICAL, 10)
		.SetInsets(14)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fScoreView)
			.End()
		.Add(cards)
		.AddGroup(B_HORIZONTAL, 10)
			.AddGlue()
			.Add(undo)
			.Add(newGame)
			.Add(size)
			.Add(scores)
			.Add(more)
			.AddGlue()
			.End();

	// Alt is R5's command key.
	AddShortcut('Z', B_COMMAND_KEY, new BMessage(kMsgUndo));
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgHighScores));
	BMessage* four = new BMessage(kMsgSize);
	four->AddInt32("size", 4);
	AddShortcut('4', B_COMMAND_KEY, four);
	BMessage* five = new BMessage(kMsgSize);
	five->AddInt32("size", 5);
	AddShortcut('5', B_COMMAND_KEY, five);
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	bool placed = _LoadSettings();
	fBoardView->ShowBoard(fBoard);
	_UpdateScores();
	_UpdateButtons();

	if (!placed || Frame().Width() < 300) {
		// First start, or a frame too small to play in: the preferred
		// size, in the middle of the screen.
		ResizeToPreferred();
		CenterOnScreen();
	} else {
		// A saved place on a screen that has since become smaller: back
		// on the screen, tab and border included.
		MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	}
	fBoardView->MakeFocus(true);
}


DoublesWindow::~DoublesWindow()
{
	delete fDelayRunner;
	delete fSaveRunner;
	_CloseController();
	delete fLists[0];
	delete fLists[1];
}


void
DoublesWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view but the board lets the window's glass show through.
		// Each keeps the panel colour as its view colour, so it is erased
		// (at alpha 0) before it draws again. The buttons are named by
		// pointer: FindView("high scores") found the high score view, not
		// the trophy button, which then stayed an opaque square.
		BView* glass[] = { fCards->Owner(), fHighScoreView, fScoreView,
			fGlyphButtons[0], fGlyphButtons[1], fGlyphButtons[2],
			fGlyphButtons[3], fGlyphButtons[4] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		fBoardView->StartRendering();
		Unlock();
	}
	_OpenController();
	BGameController::StartWatching(BMessenger(this));
}


bool
DoublesWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		// A name being typed: the row is saved under the name it started
		// with, not lost.
		if (fHighScoreView->IsEnteringName())
			fHighScoreView->CancelNameEntry();
		delete fSaveRunner;
		fSaveRunner = NULL;
		_SaveSettings();
		if (fRumble != NULL)
			fRumble->Stop();
	}
	// The render thread lets go of the window surface first, as WavePebble
	// 3D does; it sends kMsgRendererStopped, and that closes the window.
	return fBoardView->StopRendering();
}


void
DoublesWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		// The rumble stops when the window loses the focus.
		if (fRumble != NULL)
			fRumble->Stop();
		fControllerButtons = 0;
		fStickDirection = -1;
	}
	BWindow::WindowActivated(active);
}


void
DoublesWindow::Minimize(bool minimize)
{
	fBoardView->SetMinimized(minimize);
	BWindow::Minimize(minimize);
}


// #pragma mark - the game


void
DoublesWindow::_NewGame(int32 size)
{
	delete fDelayRunner;
	fDelayRunner = NULL;
	fNewGameAfterList = false;
	if (fHighScoresShown)
		_CloseHighScores();
	fScoreListed = false;
	fBoard.SetSeed((uint32)(system_time() ^ real_time_clock_usecs()));
	fBoard.NewGame(size);
	fOver = false;
	fBoardView->ShowCard(kCardNone);
	fBoardView->ShowBoard(fBoard);
	fBoardView->MakeFocus(true);
	_UpdateScores();
	_UpdateButtons();
	_SaveSettings();
}


void
DoublesWindow::_Move(Direction direction, bool controller)
{
	if (fHighScoresShown || fOver || fBoardView->Card() != kCardNone
		|| fBoardView->IsPartying())
		return;

	Board::MoveResult result;
	if (!fBoard.Move(direction, &result)) {
		fBoardView->Nudge(direction);
		if (controller)
			_Rumble(BGameKit::B_RUMBLE_BUMP, 1);
		return;
	}
	TileSpawn spawn;
	bool spawned = fBoard.AddTile(&spawn);
	fBoardView->AnimateMove(fBoard, direction, result,
		spawned ? &spawn : NULL);

	if (controller) {
		// One tick for the move, with the strength of the biggest merge.
		int32 biggest = 0;
		for (int32 i = 0; i < result.mergeCount; i++)
			biggest = std::max(biggest, (int32)result.merges[i].value);
		if (biggest > 0 && !result.reachedWin) {
			float strength = std::min(1.0f,
				(log2f((float)biggest) - 2) / 9);
			_Rumble(BGameKit::B_RUMBLE_TICK, strength);
		}
		// Xbox controllers: a light tap in the trigger on that side.
		if (fController != NULL && fController->HasTriggerRumble()
			&& (direction == kDirectionLeft
				|| direction == kDirectionRight)) {
			fController->SetTriggerRumble(
				direction == kDirectionLeft ? 0.35f : 0,
				direction == kDirectionRight ? 0.35f : 0, 50000);
		}
	}

	_UpdateScores();
	_UpdateButtons();
	_SaveSoon();

	if (result.reachedWin) {
		int32 x = 0;
		int32 y = 0;
		int32 value = Board::kWinValue;
		for (int32 i = 0; i < result.mergeCount; i++) {
			if (result.merges[i].value >= Board::kWinValue) {
				x = result.merges[i].x;
				y = result.merges[i].y;
				value = result.merges[i].value;
				break;
			}
		}
		fBoardView->StartParty(x, y, value);
		if (controller) {
			// A hit at the jump, then the wave on both motors.
			BGameKit::rumble_step steps[BRumblePlayer::B_RUMBLE_MAX_STEPS];
			int32 count = BRumblePlayer::GetPattern(BGameKit::B_RUMBLE_HIT,
				1, steps, BRumblePlayer::B_RUMBLE_MAX_STEPS);
			count += BRumblePlayer::GetPattern(BGameKit::B_RUMBLE_WAVE, 1,
				steps + count, BRumblePlayer::B_RUMBLE_MAX_STEPS - count);
			if (fRumble != NULL)
				fRumble->Play(steps, count);
		}
		delete fDelayRunner;
		BMessage card(kMsgWinCard);
		fDelayRunner = new BMessageRunner(BMessenger(this), &card,
			kPartyLength, 1);
		return;
	}

	if (!fBoard.CanMove()) {
		fOver = true;
		if (controller)
			_Rumble(BGameKit::B_RUMBLE_DOUBLE_PULSE, 1);
		_GameOver();
	}
}


void
DoublesWindow::_GameOver()
{
	// A score that makes the list opens it with a new row; otherwise the
	// "No moves left" card.
	bool makesList = _MakesList();
	_UpdateButtons();
	delete fDelayRunner;
	BMessage next(makesList ? kMsgGameOverList : kMsgGameOverCard);
	fDelayRunner = new BMessageRunner(BMessenger(this), &next,
		kGameOverPause, 1);
	_SaveSettings();
}


void
DoublesWindow::_Undo()
{
	// Not after the game is over: the score may already be on the high
	// score list, and the same game must not get there twice.
	if (fOver || fHighScoresShown || fBoardView->IsPartying()
		|| !fBoard.CanUndo())
		return;
	delete fDelayRunner;
	fDelayRunner = NULL;
	fBoard.Undo();
	fOver = false;
	fBoardView->ShowCard(kCardNone);
	fBoardView->ShowBoard(fBoard);
	_UpdateScores();
	_UpdateButtons();
}


BHighScoreList*
DoublesWindow::_List(int32 size) const
{
	return fLists[size_index(size)];
}


void
DoublesWindow::_ShowHighScores(bool newEntry)
{
	if (fHighScoresShown)
		return;
	fHighScoresShown = true;
	BHighScoreList* list = _List(fBoard.Size());
	list->Load();
	fHighScoreView->SetList(list);
	BString title(B_TRANSLATE_COMMENT("HIGH SCORES %size%",
		"Shown in capitals A to Z only; %size% is 4x4 or 5x5"));
	title.ReplaceFirst("%size%", size_variant(fBoard.Size()));
	fHighScoreView->SetTitle(title.String());

	if (newEntry && !fScoreListed) {
		fScoreListed = true;
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		BHighScoreList::GetDefaultName(name, sizeof(name));
		int32 index = list->Add(name, fBoard.Score(), fBoard.HighestTile());
		if (index >= 0)
			fHighScoreView->StartNameEntry(index, name);
	}

	// The tiles, the empty squares and the board fade out first; then the
	// pixels stand on the window's glass in the place of the board.
	fBoardView->FadeBoard(true);
	delete fDelayRunner;
	BMessage faded(kMsgHighScoresFaded);
	fDelayRunner = new BMessageRunner(BMessenger(this), &faded, kFadeLength,
		1);
}


void
DoublesWindow::_CloseHighScores()
{
	if (!fHighScoresShown)
		return;
	if (fHighScoreView->IsEnteringName())
		fHighScoreView->CancelNameEntry();
	fHighScoresShown = false;
	fCards->SetVisibleItem((int32)0);
	fBoardView->FadeBoard(false);
	fBoardView->MakeFocus(true);
	if (fNewGameAfterList) {
		// The list was shown for a won game the player ended.
		fNewGameAfterList = false;
		_NewGame(fBoard.Size());
		return;
	}
	if (fOver)
		fBoardView->ShowCard(kCardLost);
}


bool
DoublesWindow::_MakesList() const
{
	BHighScoreList* list = _List(fBoard.Size());
	return !fScoreListed && list != NULL
		&& list->PlaceFor(fBoard.Score()) >= 0;
}


void
DoublesWindow::_AskSize(int32 size)
{
	if (size != 4 && size != 5)
		return;
	if (size == fBoard.Size()) {
		if (fOver)
			_NewGame(size);
		return;
	}
	// A game in progress is lost: ask first.
	if (fBoard.Score() > 0 && !fOver) {
		BString text(size == 5
			? B_TRANSLATE("Start a new game on a 5 x 5 board? The game in "
				"progress ends.")
			: B_TRANSLATE("Start a new game on a 4 x 4 board? The game in "
				"progress ends."));
		BAlert* alert = new BAlert(B_TRANSLATE("Board size"), text.String(),
			B_TRANSLATE("Cancel"), B_TRANSLATE("New game"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* answer = new BMessage(kMsgSizeAnswer);
		answer->AddInt32("size", size);
		alert->Go(new BInvoker(answer, this));
		return;
	}
	_NewGame(size);
}


void
DoublesWindow::_UpdateScores()
{
	int32 index = size_index(fBoard.Size());
	if (fBoard.Score() > fBest[index])
		fBest[index] = fBoard.Score();
	fScoreView->SetScores(fBoard.Score(), fBest[index]);
}


void
DoublesWindow::_UpdateButtons()
{
	BControl* undo = dynamic_cast<BControl*>(fUndoButton);
	if (undo != NULL)
		undo->SetEnabled(fBoard.CanUndo() && !fOver);
}


void
DoublesWindow::_ShowMoreMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Doubles" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	about->SetTarget(be_app);
	menu->AddItem(about);
	menu->SetAsyncAutoDestruct(true);
	BRect frame = fMoreButton->ConvertToScreen(fMoreButton->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


// #pragma mark - settings


bool
DoublesWindow::_LoadSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return false;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return false;

	settings.FindInt64("best 4x4", &fBest[0]);
	settings.FindInt64("best 5x5", &fBest[1]);
	BRect frame;
	bool placed = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid();
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}

	// The game in progress, as it was left.
	int32 size;
	if (settings.FindInt32("game size", &size) == B_OK
		&& (size == 4 || size == 5)) {
		int32 values[Board::kMaxCells];
		bool complete = true;
		for (int32 i = 0; i < size * size; i++) {
			if (settings.FindInt32("game values", i, &values[i]) != B_OK)
				complete = false;
		}
		int64 score = 0;
		bool won = false;
		bool keepGoing = false;
		settings.FindInt64("game score", &score);
		settings.FindBool("game won", &won);
		settings.FindBool("game keep going", &keepGoing);
		if (complete
			&& fBoard.Restore(size, values, score, won, keepGoing)) {
			fOver = !fBoard.CanMove();
			if (fOver)
				fBoardView->ShowCard(kCardLost);
			return placed;
		}
	}
	int32 lastSize;
	if (settings.FindInt32("size", &lastSize) == B_OK
		&& (lastSize == 4 || lastSize == 5))
		fBoard.NewGame(lastSize);
	return placed;
}


void
DoublesWindow::_SaveSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path, true) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return;

	// The high score lists live in the same file: keep their fields.
	BMessage settings;
	{
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK)
			settings.Unflatten(&file);
	}
	settings.RemoveName("size");
	settings.RemoveName("best 4x4");
	settings.RemoveName("best 5x5");
	settings.RemoveName("window frame");
	settings.RemoveName("game size");
	settings.RemoveName("game values");
	settings.RemoveName("game score");
	settings.RemoveName("game won");
	settings.RemoveName("game keep going");

	settings.AddInt32("size", fBoard.Size());
	settings.AddInt64("best 4x4", fBest[0]);
	settings.AddInt64("best 5x5", fBest[1]);
	settings.AddRect("window frame", Frame());
	if (!fOver && fBoard.CountTiles() > 0) {
		int32 values[Board::kMaxCells];
		fBoard.GetValues(values);
		settings.AddInt32("game size", fBoard.Size());
		for (int32 i = 0; i < fBoard.Size() * fBoard.Size(); i++)
			settings.AddInt32("game values", values[i]);
		settings.AddInt64("game score", fBoard.Score());
		settings.AddBool("game won", fBoard.HasWon());
		settings.AddBool("game keep going", fBoard.KeepsGoing());
	}

	// A new file beside it, renamed over it (libr5ui), so a crash never
	// leaves half a file.
	BMallocIO data;
	if (settings.Flatten(&data) == B_OK)
		r5_replace_file(path.Path(), data.Buffer(), data.BufferLength());
}


void
DoublesWindow::_SaveSoon()
{
	// The game in progress is saved a second after the last move, so a
	// crash or a power cut loses at most that.
	if (fSaveRunner != NULL)
		return;
	BMessage save(kMsgSave);
	fSaveRunner = new BMessageRunner(BMessenger(this), &save, kSaveDelay, 1);
	if (fSaveRunner->InitCheck() != B_OK) {
		delete fSaveRunner;
		fSaveRunner = NULL;
		_SaveSettings();
	}
}


// #pragma mark - the game controller


void
DoublesWindow::_OpenController()
{
	if (fController != NULL)
		return;
	BGameController* controller = new BGameController();
	if (controller->CountDevices() == 0)
		controller->RescanDevices();
	char name[B_OS_NAME_LENGTH];
	bool opened = false;
	for (int32 i = 0; i < controller->CountDevices() && !opened; i++) {
		if (controller->GetDeviceName(i, name, sizeof(name)) == B_OK
			&& controller->Open(name) == B_OK)
			opened = true;
	}
	if (!opened) {
		delete controller;
		return;
	}
	fController = controller;
	fControllerButtons = 0;
	fStickDirection = -1;
	if (fController->CanRumble())
		fRumble = new BRumblePlayer(fController);
	BMessage poll(kMsgPoll);
	fPollRunner = new BMessageRunner(BMessenger(this), &poll, kPollInterval);
}


void
DoublesWindow::_CloseController()
{
	delete fPollRunner;
	fPollRunner = NULL;
	// The player goes before the controller (RumblePlayer.h).
	delete fRumble;
	fRumble = NULL;
	if (fController != NULL)
		fController->Close();
	delete fController;
	fController = NULL;
}


void
DoublesWindow::_Rumble(int32 pattern, float strength)
{
	if (fRumble != NULL && fActive)
		fRumble->Play((BGameKit::rumble_pattern)pattern, strength);
}


void
DoublesWindow::_PollController()
{
	if (fController == NULL || !fActive)
		return;
	if (fController->Update() != B_OK) {
		_CloseController();
		return;
	}
	uint32 buttons = fController->ButtonValues();
	uint32 pressed = buttons & ~fControllerButtons;
	fControllerButtons = buttons;

	// The left stick works like the d-pad: one move per push.
	int16 stickX = fController->AxisValue(B_CONTROLLER_AXIS_LEFT_X);
	int16 stickY = fController->AxisValue(B_CONTROLLER_AXIS_LEFT_Y);
	int32 stick = -1;
	if (std::max(abs(stickX), abs(stickY)) >= kStickOn) {
		if (abs(stickX) > abs(stickY))
			stick = stickX < 0 ? kDirectionLeft : kDirectionRight;
		else
			stick = stickY < 0 ? kDirectionUp : kDirectionDown;
	}
	int32 stickPushed = -1;
	if (stick >= 0 && fStickDirection < 0)
		stickPushed = stick;
	if (stick >= 0)
		fStickDirection = stick;
	else if (std::max(abs(stickX), abs(stickY)) < kStickOff)
		fStickDirection = -1;

	int32 direction = stickPushed;
	if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_LEFT)) != 0)
		direction = kDirectionLeft;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_RIGHT)) != 0)
		direction = kDirectionRight;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_UP)) != 0)
		direction = kDirectionUp;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_DOWN)) != 0)
		direction = kDirectionDown;
	bool buttonA = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	bool buttonB = (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0;

	if (fHighScoresShown) {
		if (fHighScoreView->IsEnteringName())
			return;
		if (buttonA)
			_NewGame(fBoard.Size());
		else if (buttonB)
			_CloseHighScores();
		return;
	}

	if (fBoardView->Card() != kCardNone) {
		if (direction == kDirectionLeft || direction == kDirectionUp)
			fBoardView->MoveCardSelection(-1);
		else if (direction == kDirectionRight || direction == kDirectionDown)
			fBoardView->MoveCardSelection(1);
		if (buttonA) {
			// A takes the highlighted choice; on "No moves left" that is
			// New game.
			fBoardView->ChooseCard();
		} else if (buttonB)
			_Undo();
		return;
	}

	if (direction >= 0)
		_Move((Direction)direction, true);
	else if (buttonB)
		_Undo();
}


// #pragma mark - messages


void
DoublesWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgMove:
		{
			int32 direction;
			if (message->FindInt32("direction", &direction) == B_OK)
				_Move((Direction)direction, false);
			break;
		}
		case kMsgUndo:
			_Undo();
			break;
		case kMsgNewGame:
			_NewGame(fBoard.Size());
			break;
		case kMsgToggleSize:
			_AskSize(fBoard.Size() == 4 ? 5 : 4);
			break;
		case kMsgSize:
		{
			int32 size;
			if (message->FindInt32("size", &size) == B_OK)
				_AskSize(size);
			break;
		}
		case kMsgSizeAnswer:
		{
			int32 which;
			int32 size;
			if (message->FindInt32("which", &which) == B_OK && which == 1
				&& message->FindInt32("size", &size) == B_OK)
				_NewGame(size);
			break;
		}
		case kMsgHighScores:
			if (fHighScoresShown) {
				if (!fHighScoreView->IsEnteringName())
					_CloseHighScores();
			} else if (!fBoardView->IsPartying())
				_ShowHighScores(false);
			break;
		case kMsgMore:
			_ShowMoreMenu();
			break;

		case kMsgCardChoice:
		{
			int32 choice;
			if (message->FindInt32("choice", &choice) != B_OK)
				break;
			if (fBoardView->Card() == kCardWon && choice == 0) {
				fBoard.SetKeepGoing(true);
				fBoardView->ShowCard(kCardNone);
				if (!fBoard.CanMove()) {
					// Won with the last move: the game ends here.
					fOver = true;
					_GameOver();
				} else
					_SaveSettings();
			} else if (fBoardView->Card() == kCardWon && _MakesList()) {
				// A won game ends here: its score goes on the list first,
				// then the new game starts.
				fOver = true;
				fNewGameAfterList = true;
				fBoardView->ShowCard(kCardNone);
				_UpdateButtons();
				_ShowHighScores(true);
			} else
				_NewGame(fBoard.Size());
			break;
		}
		case kMsgWinCard:
			delete fDelayRunner;
			fDelayRunner = NULL;
			fBoardView->ShowCard(kCardWon);
			break;
		case kMsgGameOverCard:
			delete fDelayRunner;
			fDelayRunner = NULL;
			fBoardView->ShowCard(kCardLost);
			break;
		case kMsgGameOverList:
			delete fDelayRunner;
			fDelayRunner = NULL;
			_ShowHighScores(true);
			break;
		case kMsgHighScoresFaded:
			delete fDelayRunner;
			fDelayRunner = NULL;
			if (fHighScoresShown) {
				fCards->SetVisibleItem((int32)1);
				fHighScoreView->MakeFocus(true);
			}
			break;

		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseHighScores();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_NewGame(fBoard.Size());
			break;
		case BGameKit::B_HIGH_SCORE_NAME_ENTERED:
			// BHighScoreView saved the list; it stays open until Escape.
			break;

		case kMsgPoll:
			_PollController();
			break;
		case kMsgSave:
			delete fSaveRunner;
			fSaveRunner = NULL;
			_SaveSettings();
			break;
		case B_GAME_CONTROLLER_ADDED:
			_OpenController();
			break;
		case B_GAME_CONTROLLER_REMOVED:
		{
			const char* device;
			if (fController != NULL
				&& message->FindString("device", &device) == B_OK
				&& strcmp(device, fController->DeviceName()) == 0) {
				_CloseController();
				_OpenController();
			}
			break;
		}

		case kMsgRendererStopped:
			fBoardView->JoinRenderThread();
			// The surface is let go: now the application may quit, which
			// asks this window again (as WavePebble 3D does). This also
			// finishes a quit that came from the application (Alt+Q, shut
			// down), which this window had to refuse the first time.
			if (fClosing)
				be_app->PostMessage(B_QUIT_REQUESTED);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
