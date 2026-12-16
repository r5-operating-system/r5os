/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the window, the game around the board, the best times, the
 * settings and the game controller.
 */


#include "MemoryWindow.h"

#include <Alert.h>
#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <DataIO.h>
#include <File.h>
#include <FindDirectory.h>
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
#include <stdio.h>
#include <string.h>

#include "GameClock.h"
#include "MemoryIcons.h"
#include "ScoreView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "MemoryWindow"


using namespace MemoryPlay;
using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;
using BGameKit::BRumblePlayer;


namespace {

enum {
	kMsgNewGame = 'mnew',
	kMsgBestTimes = 'mbst',
	kMsgMore = 'mmor',
	kMsgSize = 'msiz',
		// "side": int32, 4, 6 or 8
	kMsgSizeAnswer = 'msza',
		// from the BAlert: "which", and "side"
	kMsgCloseMiss = 'mcls',
		// "moves": int32, the move of the miss
	kMsgWonList = 'mwon',
	kMsgBestTimesFaded = 'mbtf',
	kMsgClockTick = 'mclk',
	kMsgPoll = 'mpol'
};

const char* kSettingsName = "Memory";
	// ~/config/settings/Memory, shared with BHighScoreList

const bigtime_t kClockTick = 250000;
const bigtime_t kMissTime = 900000;
	// a miss stays open this long, then turns back (the sketch's 900 ms)
const bigtime_t kWonPause = 1800000;
	// the party plays before the best times come (the sketch's 1.6 s,
	// after the last card has turned over)
const bigtime_t kFadeLength = 190000;
	// as Doubles' board fade

const uint32 kSides[] = { kBeginnerSide, kIntermediateSide, kExpertSide };


int32
side_index(uint32 side)
{
	for (int32 i = 0; i < 3; i++) {
		if (kSides[i] == side)
			return i;
	}
	return -1;
}


const char*
side_variant(int32 index)
{
	static const char* kVariants[] = { "4x4", "6x6", "8x8" };
	if (index < 0 || index > 2)
		index = 0;
	return kVariants[index];
}


}	// namespace


MemoryWindow::MemoryWindow(const MemoryIcons* icons)
	:
	BWindow(BRect(0, 0, 519, 639), B_TRANSLATE_SYSTEM_NAME("Memory"),
		B_TITLED_WINDOW, B_ASYNCHRONOUS_CONTROLS | B_QUIT_ON_WINDOW_CLOSE
			| B_AUTO_UPDATE_SIZE_LIMITS),
	fIcons(icons),
	fSide(kBeginnerSide),
	fStarted(false),
	fWon(false),
	fListed(false),
	fBestTimesShown(false),
	fNewGameAfterList(false),
	fClosing(false),
	fActive(false),
	fMinimized(false),
	fNewTime(0),
	fElapsed(0),
	fRunningSince(0),
	fClockRunner(NULL),
	fDelayRunner(NULL),
	fMissRunner(NULL)
{
	for (int32 i = 0; i < 3; i++) {
		fLists[i] = new BHighScoreList(kSettingsName, side_variant(i));
		// The fastest first; of two equal times, fewer moves first
		// (docs/design/PAIRS.md, choice 3).
		fLists[i]->SetOrder(BGameKit::B_HIGH_SCORE_FASTEST_FEWEST);
	}

	// Doubles' window: glass, the clock at the top right, the board, and
	// the glyph row under it (docs/design/PAIRS.md, "Look").
	BAppearanceKit::set_window_glass(this, true);

	fScoreView = new ScoreView();
	fBoard = new MemoryView(this, fIcons);
	fBoard->SetRendererTarget(BMessenger(this));

	fBestTimesView = new BHighScoreView("best times");
	fBestTimesView->SetTarget(BMessenger(this));
	fBestTimesView->SetScoreFormat(BGameKit::B_HIGH_SCORE_DETAIL_TIME,
		B_TRANSLATE_COMMENT("TIME",
			"Column head of the best times, in capitals A to Z only"));
	fBestTimesView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NUMBER,
		B_TRANSLATE_COMMENT("MOVES",
			"Column head of the best times, in capitals A to Z only"));

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fBoard);
	fCards->AddView(fBestTimesView);
	fCards->SetVisibleItem((int32)0);

	// The glyph row under the board: no words, a tooltip with the name and
	// the key. Memory has no undo and no hint.
	BToolButton* newGame = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	newGame->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	BToolButton* best = new BToolButton("best times button",
		R5_GLYPH_TROPHY, new BMessage(kMsgBestTimes));
	best->SetToolTip(B_TRANSLATE("Best times (Alt+H)"));
	BToolButton* more = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	more->SetToolTip(B_TRANSLATE("More: size of a new game, About Memory"));
	fGlyphButtons[0] = newGame;
	fGlyphButtons[1] = best;
	fGlyphButtons[2] = more;

	BLayoutBuilder::Group<>(this, B_VERTICAL, 10)
		.SetInsets(14)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fScoreView)
			.End()
		.Add(cards)
		.AddGroup(B_HORIZONTAL, 10)
			.AddGlue()
			.Add(newGame)
			.Add(best)
			.Add(more)
			.AddGlue()
			.End();

	// Alt is R5's command key.
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgBestTimes));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	bool placed = _LoadSettings();
	_NewGame();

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
}


MemoryWindow::~MemoryWindow()
{
	delete fClockRunner;
	delete fDelayRunner;
	delete fMissRunner;
	fController.Close();
	for (int32 i = 0; i < 3; i++)
		delete fLists[i];
}


void
MemoryWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view but the board lets the window's glass show through.
		// Each keeps the panel colour as its view colour, so it is erased
		// (at alpha 0) before it draws again; the buttons are named by
		// pointer, as in Doubles.
		BView* glass[] = { fCards->Owner(), fBestTimesView, fScoreView,
			fGlyphButtons[0], fGlyphButtons[1], fGlyphButtons[2] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		fBoard->StartRendering();
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


bool
MemoryWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		// A name being typed is kept as it was typed.
		if (fBestTimesView->IsEnteringName())
			fBestTimesView->FinishNameEntry();
		// A game won while the party still plays reaches the list now,
		// with the name of the last entry.
		if (fWon && !fListed) {
			char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
			if (_ListWin(name, sizeof(name)) >= 0)
				_List(fGame.Side())->Save();
		}
		_UpdateClock();
		_SaveSettings();
		fController.StopRumble();
	}
	// The render thread lets go of the window surface first, as in
	// Doubles; it sends kMsgRendererStopped, and that ends Memory.
	return fBoard->StopRendering();
}


void
MemoryWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		// The rumble stops when the window loses the focus.
		fController.StopRumble();
		fController.Reset();
	}
	_UpdateClock();
	BWindow::WindowActivated(active);
}


void
MemoryWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	fBoard->SetMinimized(minimize);
	_UpdateClock();
	BWindow::Minimize(minimize);
}


// #pragma mark - the game


void
MemoryWindow::BoardChoose(int32 card)
{
	if (fWon || fBestTimesShown || card < 0)
		return;
	TurnResult result = fGame.Turn(card);
	if (result.closed[0] >= 0) {
		// A miss was turned back by this tap.
		delete fMissRunner;
		fMissRunner = NULL;
	}
	if (result.result == kTurnIgnored && result.closed[0] < 0)
		return;

	fStarted = true;
	fBoard->Sync(true);
	switch (result.result) {
		case kTurnMatch:
			// A pair: a short tick (docs/design/PAIRS.md, "Effects").
			fBoard->Match(result.other, card);
			_Rumble(BGameKit::B_RUMBLE_TICK, 0.5f);
			break;
		case kTurnMiss:
		{
			// A miss shakes, waits a moment and turns back.
			fBoard->Miss(result.other, card);
			_Rumble(BGameKit::B_RUMBLE_BUMP, 1);
			delete fMissRunner;
			BMessage close(kMsgCloseMiss);
			close.AddInt32("moves", (int32)fGame.Moves());
			fMissRunner = new BMessageRunner(BMessenger(this), &close,
				kMissTime, 1);
			break;
		}
	}
	_UpdateClock();
	if (fGame.IsWon())
		_Won(card);
}


void
MemoryWindow::_CloseMiss(uint32 moves)
{
	delete fMissRunner;
	fMissRunner = NULL;
	// Only the miss this runner was made for, if it is still open.
	if (moves != fGame.Moves() || !fGame.CloseMiss())
		return;
	fBoard->Sync(true);
}


void
MemoryWindow::_NewGame()
{
	delete fDelayRunner;
	fDelayRunner = NULL;
	delete fMissRunner;
	fMissRunner = NULL;
	fNewGameAfterList = false;
	if (fBestTimesShown)
		_CloseBestTimes();

	// New pictures out of the installed icons, as Haiku's Pairs chooses
	// them, on new places.
	uint32 seed = (uint32)(system_time() ^ real_time_clock_usecs());
	uint32 pairs = fSide * fSide / 2;
	uint32 faces[kMaxPairs];
	uint32 available = fIcons != NULL ? (uint32)fIcons->CountIcons() : 0;
	if (!pick_faces(available, pairs, seed, faces)) {
		// Not enough icons (Memory checked at its start): the first ones.
		for (uint32 i = 0; i < pairs; i++)
			faces[i] = i;
	}
	fGame.Deal(fSide, faces, seed * 2654435761u + 1);

	fStarted = false;
	fWon = false;
	fListed = false;
	fElapsed = 0;
	fRunningSince = 0;
	fBoard->SetGame(&fGame);
	fBoard->MakeFocus(true);
	_UpdateClock();
}


void
MemoryWindow::_Won(int32 lastCard)
{
	fWon = true;
	_UpdateClock();
	fNewTime = std::max((int64)1, (int64)(_Elapsed() / 1000000));
	fBoard->StartParty(lastCard);
	if (fActive) {
		// Doubles' win pattern.
		BGameKit::rumble_step steps[BRumblePlayer::B_RUMBLE_MAX_STEPS];
		int32 count = BRumblePlayer::GetPattern(BGameKit::B_RUMBLE_WAVE, 1,
			steps, BRumblePlayer::B_RUMBLE_MAX_STEPS);
		fController.Rumble(steps, count);
	}

	// A time that makes the list of its size opens it after the party.
	BHighScoreList* list = _List(fGame.Side());
	if (list != NULL) {
		list->Load();
		if (list->PlaceFor(fNewTime, fGame.Moves()) >= 0) {
			delete fDelayRunner;
			BMessage show(kMsgWonList);
			fDelayRunner = new BMessageRunner(BMessenger(this), &show,
				kWonPause, 1);
		}
	}
	_SaveSettings();
}


void
MemoryWindow::_AskSize(uint32 side)
{
	if (side_index(side) < 0)
		return;
	if (side == fSide && side == fGame.Side())
		return;
	// A game in progress ends: the best times are kept per size.
	if (fStarted && !fWon) {
		BAlert* alert = new BAlert(B_TRANSLATE("New game"),
			B_TRANSLATE("Start a new game of this size? The game in progress "
				"ends."),
			B_TRANSLATE("Cancel"), B_TRANSLATE("New game"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* answer = new BMessage(kMsgSizeAnswer);
		answer->AddInt32("side", (int32)side);
		alert->Go(new BInvoker(answer, this));
		return;
	}
	fSide = side;
	_NewGame();
	_SaveSettings();
}


// #pragma mark - the best times


BHighScoreList*
MemoryWindow::_List(uint32 side) const
{
	int32 index = side_index(side);
	return index >= 0 ? fLists[index] : NULL;
}


void
MemoryWindow::_ShowBestTimes(bool newEntry)
{
	if (fBestTimesShown)
		return;
	BHighScoreList* list = _List(fGame.Side());
	if (list == NULL)
		return;
	fBestTimesShown = true;
	_UpdateClock();
	list->Load();
	fBestTimesView->SetList(list);
	BString title(B_TRANSLATE_COMMENT("BEST TIMES %size%",
		"In capitals A to Z only; %size% is 4x4, 6x6 or 8x8"));
	title.ReplaceFirst("%size%", side_variant(side_index(fGame.Side())));
	fBestTimesView->SetTitle(title.String());

	if (newEntry && !fListed) {
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		int32 index = _ListWin(name, sizeof(name));
		if (index >= 0)
			fBestTimesView->StartNameEntry(index, name);
	}

	// As in Doubles: the board fades out, then the pixels stand on the
	// window's glass in its place.
	fBoard->FadeBoard(true);
	delete fDelayRunner;
	BMessage faded(kMsgBestTimesFaded);
	fDelayRunner = new BMessageRunner(BMessenger(this), &faded, kFadeLength,
		1);
}


int32
MemoryWindow::_ListWin(char* name, size_t size)
{
	// The won game on the list, once, with the name of the last entry.
	BHighScoreList* list = _List(fGame.Side());
	if (list == NULL || fListed || !fWon)
		return -1;
	fListed = true;
	list->Load();
	BHighScoreList::GetDefaultName(name, size);
	return list->Add(name, fNewTime, fGame.Moves());
}


void
MemoryWindow::_CloseBestTimes()
{
	if (!fBestTimesShown)
		return;
	if (fBestTimesView->IsEnteringName())
		fBestTimesView->FinishNameEntry();
	fBestTimesShown = false;
	fCards->SetVisibleItem((int32)0);
	fBoard->FadeBoard(false);
	fBoard->MakeFocus(true);
	if (fNewGameAfterList) {
		// The list was shown for a won game: the next deal.
		fNewGameAfterList = false;
		_NewGame();
		return;
	}
	_UpdateClock();
}


// #pragma mark - the clock


bool
MemoryWindow::_ClockShouldRun() const
{
	// It starts with the first card and stops while the window is in the
	// background or minimized, while the best times are shown, and when
	// the game is won.
	return fStarted && !fWon && fActive && !fMinimized && !fBestTimesShown
		&& !fClosing;
}


bigtime_t
MemoryWindow::_Elapsed() const
{
	if (fRunningSince == 0)
		return fElapsed;
	return fElapsed + system_time() - fRunningSince;
}


void
MemoryWindow::_UpdateClock()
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

	// The time at the top right; under it the best time of this size
	// behind the crown, and the moves behind the card glyph
	// (docs/design/PAIRS.md, choice 3).
	char time[32];
	format_game_time(_Elapsed() / 1000000, time, sizeof(time));
	char best[32];
	strlcpy(best, "-", sizeof(best));
	BHighScoreList* list = _List(fGame.Side());
	BGameKit::high_score_entry entry;
	if (list != NULL && list->GetEntry(0, &entry) == B_OK)
		format_game_time(entry.score, best, sizeof(best));
	BString moves;
	moves << fGame.Moves();

	BString label(B_TRANSLATE("Time %time%, best time %best%, "
		"%moves% moves"));
	label.ReplaceFirst("%time%", time);
	label.ReplaceFirst("%best%", best);
	label.ReplaceFirst("%moves%", moves.String());
	fScoreView->SetTexts(time, best, label.String());
	fScoreView->SetExtra(moves.String());
}


// #pragma mark - the more menu


void
MemoryWindow::_ShowMoreMenu()
{
	// The size of a new game and About Memory (docs/design/PAIRS.md,
	// "Look"), with Haiku Pairs' names for the sizes.
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	const char* names[] = { B_TRANSLATE("Beginner (4x4)"),
		B_TRANSLATE("Intermediate (6x6)"), B_TRANSLATE("Expert (8x8)") };
	for (int32 i = 0; i < 3; i++) {
		BMessage* message = new BMessage(kMsgSize);
		message->AddInt32("side", (int32)kSides[i]);
		BMenuItem* item = new BMenuItem(names[i], message);
		item->SetMarked(kSides[i] == fSide);
		menu->AddItem(item);
	}
	menu->AddSeparatorItem();
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Memory" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	menu->AddItem(about);
	menu->SetTargetForItems(this);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	BView* button = fGlyphButtons[2];
	BRect frame = button->ConvertToScreen(button->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


// #pragma mark - settings


bool
MemoryWindow::_LoadSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return false;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return false;

	int32 side = settings.GetInt32("size", kBeginnerSide);
	if (side_index(side) >= 0)
		fSide = side;

	BRect frame;
	bool placed = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid();
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
	return placed;
}


void
MemoryWindow::_SaveSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path, true) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return;

	// The best times live in the same file: keep their fields.
	BMessage settings;
	{
		BFile file(path.Path(), B_READ_ONLY);
		if (file.InitCheck() == B_OK)
			settings.Unflatten(&file);
	}
	settings.RemoveName("window frame");
	settings.RemoveName("size");
	settings.AddRect("window frame", Frame());
	settings.AddInt32("size", (int32)fSide);

	// A new file beside it, renamed over it (libr5ui), so a crash never
	// leaves half a file.
	BMallocIO data;
	if (settings.Flatten(&data) == B_OK)
		r5_replace_file(path.Path(), data.Buffer(), data.BufferLength());
}


// #pragma mark - the game controller


void
MemoryWindow::_Rumble(int32 pattern, float strength)
{
	if (fActive)
		fController.Rumble((BGameKit::rumble_pattern)pattern, strength);
}


void
MemoryWindow::_PollController()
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
		if (buttonA)
			_NewGame();
		else if (buttonB)
			_CloseBestTimes();
		return;
	}
	if (fWon)
		return;

	// The d-pad or the left stick move the yellow ring, A turns the card
	// (docs/design/PAIRS.md, "Controls").
	int32 dx = 0;
	int32 dy = 0;
	if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_LEFT)) != 0
		|| stick == kStickLeft)
		dx = -1;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_RIGHT)) != 0
		|| stick == kStickRight)
		dx = 1;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_UP)) != 0
		|| stick == kStickUp)
		dy = -1;
	else if ((pressed & (1u << B_CONTROLLER_BUTTON_DPAD_DOWN)) != 0
		|| stick == kStickDown)
		dy = 1;
	if (dx != 0 || dy != 0)
		fBoard->MoveRing(dx, dy);
	if (buttonA)
		fBoard->ChooseRing();
}


// #pragma mark - messages


void
MemoryWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNewGame:
			_NewGame();
			break;
		case kMsgSize:
		{
			int32 side;
			if (message->FindInt32("side", &side) == B_OK)
				_AskSize(side);
			break;
		}
		case kMsgSizeAnswer:
		{
			int32 which;
			int32 side;
			if (message->FindInt32("which", &which) == B_OK && which == 1
				&& message->FindInt32("side", &side) == B_OK
				&& side_index(side) >= 0) {
				fSide = side;
				_NewGame();
				_SaveSettings();
			}
			break;
		}
		case kMsgCloseMiss:
		{
			int32 moves;
			if (message->FindInt32("moves", &moves) == B_OK)
				_CloseMiss(moves);
			break;
		}
		case kMsgWonList:
			delete fDelayRunner;
			fDelayRunner = NULL;
			// A message that was on its way when a new game was dealt is
			// late.
			if (!fWon || fListed)
				break;
			// Best times opened by hand during the party close first,
			// without a new deal.
			if (fBestTimesShown)
				_CloseBestTimes();
			fNewGameAfterList = true;
			_ShowBestTimes(true);
			break;
		case kMsgBestTimes:
			if (fBestTimesShown) {
				if (!fBestTimesView->IsEnteringName())
					_CloseBestTimes();
			} else
				_ShowBestTimes(false);
			break;
		case kMsgMore:
			_ShowMoreMenu();
			break;
		case kMsgBestTimesFaded:
			delete fDelayRunner;
			fDelayRunner = NULL;
			if (fBestTimesShown) {
				fCards->SetVisibleItem((int32)1);
				fBestTimesView->MakeFocus(true);
			}
			break;
		case kMsgClockTick:
			_UpdateClock();
			break;

		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseBestTimes();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_NewGame();
			break;
		case BGameKit::B_HIGH_SCORE_NAME_ENTERED:
			// BHighScoreView saved the list; it stays open until Escape.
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
			fBoard->JoinRenderThread();
			// The surface is let go: now the application may quit, which
			// asks this window again, as in Doubles. This also finishes a
			// quit that came from the application (Alt+Q, shut down).
			if (fClosing)
				be_app->PostMessage(B_QUIT_REQUESTED);
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
