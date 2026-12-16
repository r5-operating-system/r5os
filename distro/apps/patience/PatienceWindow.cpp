/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the window, the game around the table, the best times, the
 * settings and the game controller.
 */


#include "PatienceWindow.h"

#include <Alert.h>
#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <DataIO.h>
#include <Deskbar.h>
#include <File.h>
#include <FindDirectory.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Path.h>
#include <PopUpMenu.h>
#include <Screen.h>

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

#include "ScoreView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "PatienceWindow"


using namespace Klondike;
using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;
using BGameKit::BRumblePlayer;


namespace {

enum {
	kMsgNewGame = 'pnew',
	kMsgUndo = 'pund',
	kMsgRedo = 'prdo',
	kMsgHint = 'phnt',
	kMsgBestTimes = 'pbst',
	kMsgMore = 'pmor',
	kMsgDrawCount = 'pdrw',
		// "count": int32, 1 or 3
	kMsgDrawCountAnswer = 'pdra',
		// from the BAlert: "which", and "count"
	kMsgNoMovesAnswer = 'pnma',
		// from the BAlert: "which"
	kMsgBestTimesFaded = 'pbtf',
	kMsgClockTick = 'pclk',
	kMsgPoll = 'ppol',
	kMsgSave = 'psav',
	kMsgReportFrame = 'prep'
};

const char* kSettingsName = "Patience";
	// ~/config/settings/Patience, shared with BHighScoreList

const bigtime_t kClockTick = 250000;
const bigtime_t kFadeLength = 190000;
const bigtime_t kSaveDelay = 1000000;
const bigtime_t kReportDelay = 500000;

const float kInset = 14;
const float kSpacing = 10;
	// the window's layout: insets and the space between its rows

const int32 kPileCount = 2 + kFoundationCount + kColumnCount;
	// as the game in progress is saved: the stock, the waste, the
	// foundations, the columns
const int32 kFaceUpFlag = 64;


Pile
saved_pile(int32 index)
{
	if (index == 0)
		return Pile(kPileStock);
	if (index == 1)
		return Pile(kPileWaste);
	if (index < 2 + kFoundationCount)
		return Pile(kPileFoundation, index - 2);
	return Pile(kPileColumn, index - 2 - kFoundationCount);
}


std::vector<Slot>&
state_pile(State& state, int32 index)
{
	if (index == 0)
		return state.stock;
	if (index == 1)
		return state.waste;
	if (index < 2 + kFoundationCount)
		return state.foundations[index - 2];
	return state.columns[index - 2 - kFoundationCount];
}


const char*
draw_variant(int32 count)
{
	return count == 3 ? "draw three" : "draw one";
}


}	// namespace


PatienceWindow::PatienceWindow()
	:
	BWindow(BRect(0, 0, 899, 739), B_TRANSLATE_SYSTEM_NAME("Patience"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fStarted(false),
	fWon(false),
	fHinted(false),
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
	fSaveRunner(NULL)
{
	for (int32 i = 0; i < 2; i++) {
		fLists[i] = new BHighScoreList(kSettingsName,
			draw_variant(i == 0 ? 1 : 3));
		// The fastest first; of two equal times, fewer moves first.
		fLists[i]->SetOrder(BGameKit::B_HIGH_SCORE_FASTEST_FEWEST);
	}
	fGame.Deal((uint32)(system_time() ^ real_time_clock_usecs()), 1);

	BAppearanceKit::set_window_glass(this, true);

	fScoreView = new ScoreView();
	fTable = new TableView(this);
	// The table's sizes come from its card width, not from the layout.
	fTable->SetExplicitMinSize(TableView::SizeForCard(
		TableView::MinCardWidth()));
	fTable->SetExplicitPreferredSize(TableView::SizeForCard(
		TableView::PreferredCardWidth()));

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
	fCards->AddView(fTable);
	fCards->AddView(fBestTimesView);
	fCards->SetVisibleItem((int32)0);

	// The glyph row under the table: no words, a tooltip with the name
	// and the key (docs/design/PATIENCE.md, "Look").
	BToolButton* undo = new BToolButton("undo", R5_GLYPH_UNDO,
		new BMessage(kMsgUndo));
	undo->SetToolTip(B_TRANSLATE("Undo (Alt+Z)"));
	BToolButton* hint = new BToolButton("hint", R5_GLYPH_LIGHT_BULB,
		new BMessage(kMsgHint));
	hint->SetToolTip(B_TRANSLATE("Hint (H)"));
	BToolButton* newGame = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	newGame->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	BToolButton* best = new BToolButton("best times button",
		R5_GLYPH_TROPHY, new BMessage(kMsgBestTimes));
	best->SetToolTip(B_TRANSLATE("Best times (Alt+H)"));
	BToolButton* more = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	more->SetToolTip(B_TRANSLATE("More: draw one or three, redo, About"));
	fGlyphButtons[0] = undo;
	fGlyphButtons[1] = hint;
	fGlyphButtons[2] = newGame;
	fGlyphButtons[3] = best;
	fGlyphButtons[4] = more;

	BLayoutBuilder::Group<>(this, B_VERTICAL, kSpacing)
		.SetInsets(kInset)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fScoreView)
			.End()
		.Add(cards)
		.AddGroup(B_HORIZONTAL, kSpacing)
			.AddGlue()
			.Add(undo)
			.Add(hint)
			.Add(newGame)
			.Add(best)
			.Add(more)
			.AddGlue()
			.End();

	// Alt is R5's command key.
	AddShortcut('Z', B_COMMAND_KEY, new BMessage(kMsgUndo));
	AddShortcut('Z', B_COMMAND_KEY | B_SHIFT_KEY, new BMessage(kMsgRedo));
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgBestTimes));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	bool placed = _LoadSettings();
	fTable->SetGame(&fGame);
	_UpdateClock();
	_UpdateButtons();

	// The room for the window: the screen without a Deskbar across its
	// top or bottom, less the tab and the border.
	BRect usable = _UsableFrame();
	BRect frame = Frame();
	BRect decorator = DecoratorFrame();
	float extraWidth = 0;
	float extraHeight = 0;
	if (decorator.IsValid() && decorator.Contains(frame)) {
		extraWidth = decorator.Width() - frame.Width();
		extraHeight = decorator.Height() - frame.Height();
	}
	float maxWidth = usable.Width() - extraWidth;
	float maxHeight = usable.Height() - extraHeight;

	if (!placed || frame.Width() < 400) {
		// First start, or a frame too small to play in: the size for
		// cards 104 wide at 12 points, counted here from the table's own
		// geometry and the rows around it. Neither ResizeToPreferred() nor
		// the layout's PreferredSize() gave it: both opened the window
		// about 450 high.
		BSize size = _FirstSize();
		ResizeTo(std::min(size.width, maxWidth),
			std::min(size.height, maxHeight));
		CenterIn(usable);
		// For the log: what was asked, the room, and what the window got.
		printf("Patience: first size %dx%d, room %dx%d, got %dx%d\n",
			(int)size.width + 1, (int)size.height + 1, (int)maxWidth + 1,
			(int)maxHeight + 1, (int)Frame().Width() + 1,
			(int)Frame().Height() + 1);
	} else {
		// The size the person chose, smaller only when the screen became
		// smaller; back on the screen, tab and border included.
		if (frame.Width() > maxWidth || frame.Height() > maxHeight) {
			ResizeTo(std::min(frame.Width(), maxWidth),
				std::min(frame.Height(), maxHeight));
		}
		MoveOnScreen(B_MOVE_IF_PARTIALLY_OFFSCREEN);
	}
	fTable->MakeFocus(true);
}


BSize
PatienceWindow::_FirstSize()
{
	// The insets, the clock row, the table, the glyph row and the space
	// between them.
	BSize table = TableView::SizeForCard(TableView::PreferredCardWidth());
	BSize clock = fScoreView->PreferredSize();
	float bar = 0;
	float barWidth = 0;
	for (int32 i = 0; i < 5; i++) {
		BSize button = fGlyphButtons[i]->PreferredSize();
		bar = std::max(bar, button.height);
		barWidth += button.width + 1 + kSpacing;
	}
	float width = std::max(std::max(table.width, clock.width), barWidth)
		+ 2 * kInset;
	float height = clock.height + 1 + kSpacing + table.height + 1
		+ kSpacing + bar + 1 + 2 * kInset;
	return BSize(ceilf(width), ceilf(height));
}


BRect
PatienceWindow::_UsableFrame()
{
	BRect usable = BScreen(this).Frame();
	// A Deskbar across the top or the bottom takes that strip; one in a
	// corner leaves the width to the window.
	BDeskbar deskbar;
	BRect bar = deskbar.Frame();
	if (bar.IsValid() && bar.Width() >= usable.Width() * 0.9f) {
		if (deskbar.Location() == B_DESKBAR_TOP)
			usable.top = std::max(usable.top, bar.bottom + 1);
		else if (deskbar.Location() == B_DESKBAR_BOTTOM)
			usable.bottom = std::min(usable.bottom, bar.top - 1);
	}
	return usable;
}


PatienceWindow::~PatienceWindow()
{
	delete fClockRunner;
	delete fDelayRunner;
	delete fSaveRunner;
	fController.Close();
	delete fLists[0];
	delete fLists[1];
}


void
PatienceWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view lets the window's glass show through, the table too:
		// the cards lie straight on the glass. Each keeps the panel colour
		// as its view colour, so it is erased (at alpha 0) before it draws
		// again. The buttons are named by pointer, as in Doubles.
		BView* glass[] = { fCards->Owner(), fTable, fBestTimesView,
			fScoreView, fGlyphButtons[0], fGlyphButtons[1],
			fGlyphButtons[2], fGlyphButtons[3], fGlyphButtons[4] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));

	// One line for the log, once the first layout has settled: the size
	// the window opened at and the card width it gives.
	BMessage report(kMsgReportFrame);
	BMessageRunner::StartSending(BMessenger(this), &report, kReportDelay, 1);
}


bool
PatienceWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		// A name being typed is kept as it was typed.
		if (fBestTimesView->IsEnteringName())
			fBestTimesView->FinishNameEntry();
		delete fSaveRunner;
		fSaveRunner = NULL;
		// A game won while the cards still fly reaches the list now, with
		// the name of the last entry.
		if (fWon && !fListed && !fHinted) {
			char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
			_ListWin(name, sizeof(name));
		}
		_UpdateClock();
		_SaveSettings();
		fController.StopRumble();
		// Closing the window ends Patience; this also finishes a quit that
		// came from the application (Alt+Q, shut down).
		be_app->PostMessage(B_QUIT_REQUESTED);
	}
	return true;
}


void
PatienceWindow::WindowActivated(bool active)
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
PatienceWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	_UpdateClock();
	BWindow::Minimize(minimize);
}


// #pragma mark - the table


void
PatienceWindow::TableTurnStock()
{
	if (fWon || fBestTimesShown)
		return;
	// Lifted cards go back first: the game changes under them.
	fTable->CancelPick();
	if (!fGame.TurnStock())
		return;
	_AfterChange();
}


void
PatienceWindow::TableMove(Pile from, int32 index, Pile to)
{
	if (fWon || fBestTimesShown || !fGame.Move(from, index, to))
		return;
	if (to.kind == kPileFoundation)
		_Rumble(BGameKit::B_RUMBLE_TICK, 0.5f);
	_AfterChange();
}


void
PatienceWindow::TableRefused()
{
	_Rumble(BGameKit::B_RUMBLE_BUMP, 1);
}


void
PatienceWindow::TableHint()
{
	_Hint();
}


void
PatienceWindow::TableWaveDone()
{
	// The pixel list after the wave and the firework. A game won with a
	// hint, or one that was already listed, does not get a new row. A
	// message that was on its way when a new game was dealt is late.
	if (!fWon || fBestTimesShown)
		return;
	BHighScoreList* list = _List();
	bool entry = false;
	if (list != NULL && !fHinted && !fListed) {
		list->Load();
		entry = list->PlaceFor(fNewTime, fGame.Moves()) >= 0;
	}
	fNewGameAfterList = true;
	_ShowBestTimes(entry);
}


// #pragma mark - the game


void
PatienceWindow::_NewGame()
{
	delete fDelayRunner;
	fDelayRunner = NULL;
	fNewGameAfterList = false;
	if (fBestTimesShown)
		_CloseBestTimes();
	fTable->CancelPick();
	fTable->StopWave();
	fGame.Deal((uint32)(system_time() ^ real_time_clock_usecs()),
		fGame.DrawCount());
	fStarted = false;
	fWon = false;
	fHinted = false;
	fListed = false;
	fElapsed = 0;
	fRunningSince = 0;
	fTable->Sync(false);
	fTable->MakeFocus(true);
	_UpdateClock();
	_UpdateButtons();
	_SaveSettings();
}


void
PatienceWindow::_AfterChange()
{
	fStarted = true;
	fTable->Sync(true);
	_UpdateClock();
	_UpdateButtons();
	_SaveSoon();
	if (fGame.IsWon())
		_Won();
}


void
PatienceWindow::_Undo()
{
	// Not after the game is won: it may already be on the list, and the
	// same game must not get there twice.
	if (fWon || fBestTimesShown)
		return;
	fTable->CancelPick();
	if (!fGame.Undo())
		return;
	fTable->Sync(true);
	_UpdateClock();
	_UpdateButtons();
	_SaveSoon();
}


void
PatienceWindow::_Redo()
{
	if (fWon || fBestTimesShown)
		return;
	fTable->CancelPick();
	if (!fGame.Redo())
		return;
	_AfterChange();
}


void
PatienceWindow::_Hint()
{
	if (fWon || fBestTimesShown)
		return;
	Pile from;
	int32 index;
	Pile to;
	if (!fGame.FindHint(from, index, to)) {
		// Not a hint: the game stays eligible for the list.
		TableRefused();
		_NoMoves();
		return;
	}
	// A hinted game stays out of the best times (docs/design/PATIENCE.md,
	// choice 5).
	fHinted = true;
	fTable->ShowHint(from, index);
	_SaveSoon();
}


void
PatienceWindow::_NoMoves()
{
	BAlert* alert = new BAlert(B_TRANSLATE("No moves"),
		B_TRANSLATE("There are no more moves. Every card of the stock was "
			"seen without one."),
		B_TRANSLATE("Keep playing"), B_TRANSLATE("New game"), NULL,
		B_WIDTH_AS_USUAL, B_INFO_ALERT);
	alert->SetShortcut(0, B_ESCAPE);
	alert->Go(new BInvoker(new BMessage(kMsgNoMovesAnswer), this));
}


void
PatienceWindow::_Won()
{
	fWon = true;
	_UpdateClock();
	fNewTime = std::max((int64)1, (int64)(_Elapsed() / 1000000));
	_UpdateButtons();
	fTable->StartWave();
	if (fActive) {
		// A long swell while the cards fly.
		BGameKit::rumble_step steps[BRumblePlayer::B_RUMBLE_MAX_STEPS];
		int32 count = BRumblePlayer::GetPattern(BGameKit::B_RUMBLE_WAVE, 1,
			steps, BRumblePlayer::B_RUMBLE_MAX_STEPS);
		count += BRumblePlayer::GetPattern(BGameKit::B_RUMBLE_WAVE, 0.7f,
			steps + count, BRumblePlayer::B_RUMBLE_MAX_STEPS - count);
		fController.Rumble(steps, count);
	}
	_SaveSettings();
}


void
PatienceWindow::_AskDrawCount(int32 count)
{
	if (count != 1 && count != 3)
		return;
	if (count == fGame.DrawCount())
		return;
	// A game in progress ends: the best times are kept per mode.
	if (fStarted && !fWon) {
		BString text(count == 3
			? B_TRANSLATE("Start a new game that draws three cards at a "
				"time? The game in progress ends.")
			: B_TRANSLATE("Start a new game that draws one card at a time? "
				"The game in progress ends."));
		BAlert* alert = new BAlert(B_TRANSLATE("Draw"), text.String(),
			B_TRANSLATE("Cancel"), B_TRANSLATE("New game"), NULL,
			B_WIDTH_AS_USUAL, B_WARNING_ALERT);
		alert->SetShortcut(0, B_ESCAPE);
		BMessage* answer = new BMessage(kMsgDrawCountAnswer);
		answer->AddInt32("count", count);
		alert->Go(new BInvoker(answer, this));
		return;
	}
	_SetDrawCount(count);
}


void
PatienceWindow::_SetDrawCount(int32 count)
{
	fGame.SetDrawCount(count);
	_NewGame();
}


// #pragma mark - the best times


BHighScoreList*
PatienceWindow::_List() const
{
	return fLists[fGame.DrawCount() == 3 ? 1 : 0];
}


void
PatienceWindow::_ShowBestTimes(bool newEntry)
{
	if (fBestTimesShown)
		return;
	BHighScoreList* list = _List();
	fBestTimesShown = true;
	_UpdateClock();
	list->Load();
	fBestTimesView->SetList(list);
	fBestTimesView->SetTitle(fGame.DrawCount() == 3
		? B_TRANSLATE_COMMENT("BEST TIMES DRAW THREE",
			"In capitals A to Z only")
		: B_TRANSLATE_COMMENT("BEST TIMES DRAW ONE",
			"In capitals A to Z only"));

	if (newEntry && !fListed) {
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		int32 index = _ListWin(name, sizeof(name));
		if (index >= 0)
			fBestTimesView->StartNameEntry(index, name);
	}

	// As in Doubles: the table fades out, then the pixels stand on the
	// window's glass in its place.
	fTable->FadeTable(true);
	delete fDelayRunner;
	BMessage faded(kMsgBestTimesFaded);
	fDelayRunner = new BMessageRunner(BMessenger(this), &faded, kFadeLength,
		1);
}


int32
PatienceWindow::_ListWin(char* name, size_t size)
{
	// The won game on the list, once, with the name of the last entry.
	BHighScoreList* list = _List();
	if (list == NULL || fListed || fHinted || !fWon)
		return -1;
	fListed = true;
	list->Load();
	BHighScoreList::GetDefaultName(name, size);
	int32 index = list->Add(name, fNewTime, fGame.Moves());
	_SaveSettings();
	return index;
}


void
PatienceWindow::_CloseBestTimes()
{
	if (!fBestTimesShown)
		return;
	if (fBestTimesView->IsEnteringName())
		fBestTimesView->FinishNameEntry();
	fBestTimesShown = false;
	fCards->SetVisibleItem((int32)0);
	fTable->FadeTable(false);
	fTable->MakeFocus(true);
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
PatienceWindow::_ClockShouldRun() const
{
	// It starts with the first move and stops while the window is in the
	// background or minimized, while the best times are shown, and when
	// the game is won.
	return fStarted && !fWon && fActive && !fMinimized && !fBestTimesShown
		&& !fClosing;
}


bigtime_t
PatienceWindow::_Elapsed() const
{
	if (fRunningSince == 0)
		return fElapsed;
	return fElapsed + system_time() - fRunningSince;
}


void
PatienceWindow::_UpdateClock()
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

	// The time at the top right; under it the best time of this mode
	// behind the crown, and the moves behind a small card (docs/design/
	// PATIENCE.md, choice 5).
	char time[32];
	format_time(_Elapsed() / 1000000, time, sizeof(time));
	char best[32];
	strlcpy(best, "-", sizeof(best));
	BHighScoreList* list = _List();
	BGameKit::high_score_entry entry;
	if (list != NULL && list->GetEntry(0, &entry) == B_OK)
		format_time(entry.score, best, sizeof(best));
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


void
PatienceWindow::_UpdateButtons()
{
	BControl* undo = dynamic_cast<BControl*>(fGlyphButtons[0]);
	if (undo != NULL)
		undo->SetEnabled(fGame.CanUndo() && !fWon);
	BControl* hint = dynamic_cast<BControl*>(fGlyphButtons[1]);
	if (hint != NULL)
		hint->SetEnabled(!fWon);
}


void
PatienceWindow::_ShowMoreMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	BMessage* one = new BMessage(kMsgDrawCount);
	one->AddInt32("count", 1);
	BMenuItem* drawOne = new BMenuItem(B_TRANSLATE("Draw one"), one);
	drawOne->SetMarked(fGame.DrawCount() == 1);
	menu->AddItem(drawOne);
	BMessage* three = new BMessage(kMsgDrawCount);
	three->AddInt32("count", 3);
	BMenuItem* drawThree = new BMenuItem(B_TRANSLATE("Draw three"), three);
	drawThree->SetMarked(fGame.DrawCount() == 3);
	menu->AddItem(drawThree);
	menu->AddSeparatorItem();
	BMenuItem* redo = new BMenuItem(B_TRANSLATE("Redo"),
		new BMessage(kMsgRedo), 'Z', B_SHIFT_KEY);
	redo->SetEnabled(fGame.CanRedo() && !fWon);
	menu->AddItem(redo);
	menu->AddSeparatorItem();
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About Patience" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	about->SetTarget(be_app);
	menu->AddItem(about);
	menu->SetTargetForItems(this);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	BView* button = fGlyphButtons[4];
	BRect frame = button->ConvertToScreen(button->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


// #pragma mark - settings


bool
PatienceWindow::_LoadSettings()
{
	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK
		|| path.Append(kSettingsName) != B_OK)
		return false;
	BFile file(path.Path(), B_READ_ONLY);
	BMessage settings;
	if (file.InitCheck() != B_OK || settings.Unflatten(&file) != B_OK)
		return false;

	BRect frame;
	bool placed = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid();
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
	int32 drawCount = settings.GetInt32("draw count", 1);
	if (drawCount != 3)
		drawCount = 1;

	// The game in progress, as it was left.
	State state;
	state.moves = settings.GetInt32("game moves", -1);
	state.passes = settings.GetInt32("game passes", 0);
	int32 total = 0;
	bool complete = state.moves >= 0;
	for (int32 p = 0; complete && p < kPileCount; p++) {
		int32 count;
		if (settings.FindInt32("game pile sizes", p, &count) != B_OK
			|| count < 0 || count > kCardCount) {
			complete = false;
			break;
		}
		std::vector<Slot>& pile = state_pile(state, p);
		for (int32 i = 0; i < count; i++) {
			int32 code;
			if (settings.FindInt32("game cards", total + i, &code) != B_OK) {
				complete = false;
				break;
			}
			int32 card = code & ~kFaceUpFlag;
			if (code < 0 || card >= kCardCount) {
				complete = false;
				break;
			}
			Slot slot = { (int8)card, (code & kFaceUpFlag) != 0 };
			pile.push_back(slot);
		}
		total += count;
	}
	if (complete && fGame.Restore(state, drawCount) && !fGame.IsWon()) {
		fStarted = settings.GetBool("game started", state.moves > 0);
		fHinted = settings.GetBool("game hinted", false);
		fElapsed = std::max((int64)0, settings.GetInt64("game time", 0));
	} else
		fGame.Deal((uint32)(system_time() ^ real_time_clock_usecs()),
			drawCount);
	return placed;
}


void
PatienceWindow::_SaveSettings()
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
	const char* names[] = { "window frame", "draw count", "game moves",
		"game passes", "game pile sizes", "game cards", "game started",
		"game hinted", "game time" };
	for (size_t i = 0; i < sizeof(names) / sizeof(names[0]); i++)
		settings.RemoveName(names[i]);

	settings.AddRect("window frame", Frame());
	settings.AddInt32("draw count", fGame.DrawCount());
	if (!fWon) {
		const State& state = fGame.GetState();
		settings.AddInt32("game moves", state.moves);
		settings.AddInt32("game passes", state.passes);
		for (int32 p = 0; p < kPileCount; p++) {
			const std::vector<Slot>& pile = fGame.PileCards(saved_pile(p));
			settings.AddInt32("game pile sizes", (int32)pile.size());
			for (size_t i = 0; i < pile.size(); i++) {
				settings.AddInt32("game cards",
					pile[i].card | (pile[i].faceUp ? kFaceUpFlag : 0));
			}
		}
		settings.AddBool("game started", fStarted);
		settings.AddBool("game hinted", fHinted);
		settings.AddInt64("game time", _Elapsed());
	}

	// A new file beside it, renamed over it (libr5ui), so a crash never
	// leaves half a file.
	BMallocIO data;
	if (settings.Flatten(&data) == B_OK)
		r5_replace_file(path.Path(), data.Buffer(), data.BufferLength());
}


void
PatienceWindow::_SaveSoon()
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
PatienceWindow::_Rumble(int32 pattern, float strength)
{
	if (fActive)
		fController.Rumble((BGameKit::rumble_pattern)pattern, strength);
}


void
PatienceWindow::_PollController()
{
	if (!fController.IsOpen() || !fActive)
		return;
	uint32 pressed;
	int32 stick;
	if (!fController.Poll(pressed, stick))
		return;

	int32 direction = -1;
	if (stick == kStickLeft
		|| (pressed & (1u << B_CONTROLLER_BUTTON_DPAD_LEFT)) != 0)
		direction = TableView::kLeft;
	else if (stick == kStickRight
		|| (pressed & (1u << B_CONTROLLER_BUTTON_DPAD_RIGHT)) != 0)
		direction = TableView::kRight;
	else if (stick == kStickUp
		|| (pressed & (1u << B_CONTROLLER_BUTTON_DPAD_UP)) != 0)
		direction = TableView::kUp;
	else if (stick == kStickDown
		|| (pressed & (1u << B_CONTROLLER_BUTTON_DPAD_DOWN)) != 0)
		direction = TableView::kDown;
	bool buttonA = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	bool buttonB = (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0;
	bool buttonX = (pressed & (1u << B_CONTROLLER_BUTTON_X)) != 0;
	bool buttonY = (pressed & (1u << B_CONTROLLER_BUTTON_Y)) != 0;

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

	// The d-pad or the stick moves the cursor, A picks up and puts down,
	// B puts back (or undoes), X turns the stock, Y gives a hint.
	if (direction >= 0)
		fTable->MoveCursor((TableView::Direction)direction);
	if (buttonA)
		fTable->Choose();
	else if (buttonB) {
		if (!fTable->CancelPick())
			_Undo();
	} else if (buttonX)
		TableTurnStock();
	else if (buttonY)
		_Hint();
}


// #pragma mark - messages


void
PatienceWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgUndo:
			_Undo();
			break;
		case kMsgRedo:
			_Redo();
			break;
		case kMsgHint:
			_Hint();
			break;
		case kMsgNewGame:
			_NewGame();
			break;
		case kMsgDrawCount:
		{
			int32 count;
			if (message->FindInt32("count", &count) == B_OK)
				_AskDrawCount(count);
			break;
		}
		case kMsgDrawCountAnswer:
		{
			int32 which;
			int32 count;
			if (message->FindInt32("which", &which) == B_OK && which == 1
				&& message->FindInt32("count", &count) == B_OK)
				_SetDrawCount(count);
			break;
		}
		case kMsgNoMovesAnswer:
		{
			int32 which;
			if (message->FindInt32("which", &which) == B_OK && which == 1)
				_NewGame();
			break;
		}
		case kMsgBestTimes:
			if (fBestTimesShown) {
				if (!fBestTimesView->IsEnteringName())
					_CloseBestTimes();
			} else if (!fTable->IsWaving())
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
		case kMsgReportFrame:
		{
			BRect frame = Frame();
			printf("Patience: frame %dx%d card %d\n",
				(int)frame.Width() + 1, (int)frame.Height() + 1,
				(int)fTable->CardWidth());
			fflush(stdout);
			break;
		}
		case kMsgSave:
			delete fSaveRunner;
			fSaveRunner = NULL;
			_SaveSettings();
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

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
