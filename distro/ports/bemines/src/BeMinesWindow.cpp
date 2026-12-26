/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of BeMines.
 */


#include "BeMinesWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MenuItem.h>
#include <MessageRunner.h>
#include <Notification.h>
#include <PopUpMenu.h>
#include <StringFormat.h>

#include <GameController.h>
#include <GameTime.h>
#include <HighScoreList.h>
#include <HighScoreView.h>
#include <R5Icons.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <math.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include <BestTimesCard.h>
#include <GameSettings.h>
#include <ScoreView.h>

#include "SideWindows.h"
#include "TopViews.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "BeMinesWindow"


using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;


namespace {


enum {
	kMsgNewGame = 'bmnw',
	kMsgMarking = 'bmmk',
	kMsgBestTimes = 'bmbt',
	kMsgMore = 'bmmr',
	kMsgLevel = 'bmlv',
		// "level": int32
	kMsgAskCustom = 'bmac',
	kMsgTiles = 'bmtl',
		// "tiles": string
	kMsgSounds = 'bmsn',
	kMsgPause = 'bmps',
	kMsgAchievements = 'bmah',
	kMsgHelp = 'bmhl',
	kMsgBestTimesFaded = 'bmbf',
	kMsgShowList = 'bmsl',
	kMsgClockTick = 'bmck',
	kMsgPoll = 'bmpl',
	kMsgSave = 'bmsv'
};

enum {
	kSoundClick = 0,
	kSoundWin,
	kSoundLose,
	kSoundCount
};
// In the folder of BeMines' own picture set, for every set.
const char* const kSoundFolder = "themes/Default";
const char* const kSoundFiles[kSoundCount] = { "click.ogg", "win.ogg",
	"lose.ogg" };

const char* const kSettingsName = "BeMines";
	// ~/config/settings/BeMines, the file of earlier versions too, shared
	// with BHighScoreList
const char* const kOwnedSettings[] = { "window frame", "level", "tiles",
	"playsounds", "customwidth", "customheight", "customcount", "beg0",
	"beg1", "int0", "int1", "exp0", "exp1", "gen0", "gen1", "gameswon",
	"game width", "game height", "game tiles", "game time", "game sonar",
	// of BeMines 1.2.1; the best times are taken over once
	"theme", "scale", "begbest", "intbest", "expbest", "begname", "intame",
	"intname", "expname" };

struct Level {
	int32		width;
	int32		height;
	int32		mines;
	const char*	variant;
		// the name of its list of best times
};
const Level kLevels[kLevelCustom] = {
	{ 8, 8, 10, "beginner" },
	{ 16, 16, 40, "intermediate" },
	{ 30, 16, 99, "expert" }
};

const bigtime_t kSaveDelay = 1000000;
const bigtime_t kListDelay = 900000;
	// the won field stays in view this long before the best times
const bigtime_t kSonarCost = 20000000;

const float kInset = 14;
const float kSpacing = 10;
	// as Patience's window
const float kFirstSide = 40;
const float kSmallestSide = 14;
	// a tile, at 12 points


float
font_unit()
{
	return be_plain_font->Size() / 12;
}


}	// namespace


BeMinesWindow::BeMinesWindow(bool cheat)
	:
	BWindow(BRect(0, 0, 399, 499), B_TRANSLATE_SYSTEM_NAME("BeMines"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fLevel(kLevelBeginner),
	fCheat(cheat),
	fListed(false),
	fNewGameAfterList(false),
	fPausedByHand(false),
	fActive(false),
	fMinimized(false),
	fClosing(false),
	fNewTime(0),
	fWantedSide(kFirstSide * font_unit()),
	fGivenSide(0),
	fSounds(kSoundFolder, kSoundFiles, kSoundCount),
	fTopWidth(0),
	fBestTimes(NULL),
	fSaveRunner(NULL),
	fListRunner(NULL)
{
	fCustom[0] = kLevels[kLevelBeginner].width;
	fCustom[1] = kLevels[kLevelBeginner].height;
	fCustom[2] = kLevels[kLevelBeginner].mines;
	fClock.SetTarget(BMessenger(this), kMsgClockTick);
	for (int32 i = 0; i < kLevelCustom; i++) {
		fLists[i] = new BHighScoreList(kSettingsName, kLevels[i].variant);
		fLists[i]->SetOrder(BGameKit::B_HIGH_SCORE_LOWER_FIRST);
	}

	BAppearanceKit::set_window_glass(this, true);

	fMinesView = new MinesView();
	fFace = new FaceButton(fTiles, new BMessage(kMsgNewGame));
	fFace->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	fScoreView = new ScoreView();
	// The two sides are as wide as each other, so the face is in the
	// middle (_UpdateTop()).
	const BAlignment kTop(B_ALIGN_USE_FULL_WIDTH, B_ALIGN_TOP);
	fMinesView->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
	fMinesView->SetExplicitAlignment(kTop);
	fScoreView->SetExplicitAlignment(kTop);

	fField = new FieldView(this, fTiles);
	fField->SetShowMines(cheat);
	fBestTimesView = new BHighScoreView("best times");
	fBestTimesView->SetTarget(BMessenger(this));
	fBestTimesView->SetScoreFormat(BGameKit::B_HIGH_SCORE_DETAIL_TIME,
		B_TRANSLATE_COMMENT("TIME",
			"Column head of the best times, in capitals A to Z only"));
	fBestTimesView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NONE, "");

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fField);
	fCards->AddView(fBestTimesView);
	fCards->SetVisibleItem((int32)0);
	fBestTimes = new BestTimesCard(fCards, fBestTimesView, BMessenger(this),
		kMsgBestTimesFaded);

	fButtons[0] = new BToolButton("flag", R5_GLYPH_FLAG,
		new BMessage(kMsgMarking));
	fButtons[0]->SetToggle(true);
	fButtons[0]->SetToolTip(B_TRANSLATE("A click sets a flag"));
	fButtons[1] = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	fButtons[1]->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	fButtons[2] = new BToolButton("best times button", R5_GLYPH_TROPHY,
		new BMessage(kMsgBestTimes));
	fButtons[2]->SetToolTip(B_TRANSLATE("Best times (Alt+H)"));
	fButtons[3] = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	fButtons[3]->SetToolTip(B_TRANSLATE("More: level, tiles, sound, help"));

	BLayoutBuilder::Group<>(this, B_VERTICAL, kSpacing)
		.SetInsets(kInset)
		.AddGroup(B_HORIZONTAL, 0)
			// As wide as the score, so that the face is in the middle.
			.AddGroup(B_HORIZONTAL, 0, 1)
				.Add(fMinesView)
				.AddGlue()
				.End()
			.Add(fFace, 0)
			.Add(fScoreView, 1)
			.End()
		.Add(cards)
		.AddGroup(B_HORIZONTAL, kSpacing)
			.AddGlue()
			.Add(fButtons[0])
			.Add(fButtons[1])
			.Add(fButtons[2])
			.Add(fButtons[3])
			.AddGlue()
			.End();

	// Alt is R5's command key.
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('P', B_COMMAND_KEY, new BMessage(kMsgPause));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgBestTimes));
	AddShortcut('S', B_COMMAND_KEY, new BMessage(kMsgSounds));
	AddShortcut('?', B_COMMAND_KEY, new BMessage(B_ABOUT_REQUESTED));
	AddShortcut('/', B_COMMAND_KEY | B_SHIFT_KEY,
		new BMessage(B_ABOUT_REQUESTED));

	const bool placed = _LoadSettings();
	fField->SetGame(&fGame);
	_UpdateTop();
	const float smallest = std::min(kSmallestSide * font_unit(),
		_LargestSide());
	fField->SetExplicitMinSize(fField->SizeFor(smallest));
	if (placed)
		keep_game_window_on_screen(this);
	else {
		_FitWindow(fWantedSide);
		BSize room;
		CenterIn(game_window_room(this, room));
	}
	fField->MakeFocus(true);
}


BeMinesWindow::~BeMinesWindow()
{
	delete fSaveRunner;
	delete fListRunner;
	delete fBestTimes;
	fController.Close();
	for (int32 i = 0; i < kLevelCustom; i++)
		delete fLists[i];
}


void
BeMinesWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// Every view lets the window's glass show through. Each keeps the
		// panel colour as its view colour, so it is erased (at alpha 0)
		// before it draws again.
		BView* glass[] = { fCards->Owner(), fField, fBestTimesView,
			fMinesView, fFace, fScoreView, fButtons[0], fButtons[1],
			fButtons[2], fButtons[3] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


bool
BeMinesWindow::QuitRequested()
{
	if (!fClosing) {
		fClosing = true;
		BGameController::StopWatching(BMessenger(this));
		// A name being typed is kept as it was typed.
		if (fBestTimesView->IsEnteringName())
			fBestTimesView->FinishNameEntry();
		_ListWinQuietly();
		_UpdateRunning();
		_SaveSettings();
		fController.StopRumble();
		// Closing the window ends BeMines; this also finishes a quit that
		// came from the application (Alt+Q, shut down).
		be_app->PostMessage(B_QUIT_REQUESTED);
	}
	return true;
}


void
BeMinesWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		fController.StopRumble();
		fController.Reset();
	}
	_UpdateRunning();
	BWindow::WindowActivated(active);
}


void
BeMinesWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	_UpdateRunning();
	BWindow::Minimize(minimize);
}


// #pragma mark - the field


void
BeMinesWindow::FieldOpen(int32 x, int32 y)
{
	if (fGame.Open(x, y))
		_AfterChange();
}


void
BeMinesWindow::FieldMark(int32 x, int32 y)
{
	if (fGame.Mark(x, y))
		_AfterChange();
}


void
BeMinesWindow::FieldOpenAround(int32 x, int32 y)
{
	if (fGame.OpenAround(x, y))
		_AfterChange();
}


void
BeMinesWindow::FieldSonar(int32 x, int32 y)
{
	if (!fGame.Sonar(x, y))
		return;
	fClock.Reset(fClock.Elapsed() + kSonarCost);
	_AfterChange();
}


void
BeMinesWindow::FieldNewGame()
{
	_NewGame();
}


void
BeMinesWindow::FieldResume()
{
	_SetByHand(false);
}


void
BeMinesWindow::FieldHeld(bool held)
{
	if (held)
		fSounds.Play(kSoundClick);
	_UpdateFace(held);
}


// #pragma mark - the game


void
BeMinesWindow::_StartGame()
{
	const uint32 seed = (uint32)(system_time() ^ real_time_clock_usecs());
	if (fLevel == kLevelCustom)
		fGame.Start(fCustom[0], fCustom[1], fCustom[2], seed);
	else {
		const Level& level = kLevels[fLevel];
		fGame.Start(level.width, level.height, level.mines, seed);
	}
	fListed = false;
	fPausedByHand = false;
	fClock.Reset();
}


void
BeMinesWindow::_NewGame()
{
	// A game won just now still gets its place.
	_ListWinQuietly();
	fNewGameAfterList = false;
	_CloseBestTimes();
	_StartGame();
	fField->SetGame(&fGame);
	fField->MakeFocus(true);
	_UpdateFace();
	_UpdateRunning();
	_SaveSoon();
}


void
BeMinesWindow::_SetLevel(int32 level)
{
	// Before the level changes: a won game goes on the list of the level
	// it was played at.
	_ListWinQuietly();
	if (fabsf(fField->Side() - fGivenSide) > 1)
		fWantedSide = fField->Side();
	fLevel = level;
	_NewGame();
	_FitWindow(fWantedSide);
}


void
BeMinesWindow::_AfterChange()
{
	fField->Sync(fGame.IsLost());
	if (fGame.IsWon())
		_Won();
	else if (fGame.IsLost())
		_Lost();
	_UpdateFace();
	_UpdateRunning();
	_SaveSoon();
}


void
BeMinesWindow::_Won()
{
	fClock.Run(false);
	fNewTime = std::max((int64)1, (int64)(fClock.Elapsed() / 1000000));
	fSounds.Play(kSoundWin);
	if (fActive)
		fController.Rumble(BGameKit::B_RUMBLE_WAVE, 1);
	// A game with the sonar can always be won (upstream issue 49), so it
	// stays out of the best times and the achievements, as a game with a
	// hint does in Patience.
	if (fCheat || fGame.UsedSonar())
		return;

	BStringList unlocked;
	fAchievements.AddWin(fLevel, fNewTime, unlocked);
	if (!unlocked.IsEmpty()) {
		BNotification notification(B_INFORMATION_NOTIFICATION);
		notification.SetGroup(B_TRANSLATE_SYSTEM_NAME("BeMines"));
		BStringFormat format(B_TRANSLATE("{0, plural,"
			"=1{New achievement unlocked!}"
			"other{New achievements unlocked!}}"));
		BString title;
		format.Format(title, unlocked.CountStrings());
		notification.SetTitle(title);
		notification.SetContent(unlocked.Join(", "));
		notification.Send();
	}

	BHighScoreList* list = _List();
	if (list == NULL)
		return;
	list->Load();
	if (list->PlaceFor(fNewTime) < 0)
		return;
	BMessage show(kMsgShowList);
	delete fListRunner;
	fListRunner = new BMessageRunner(BMessenger(this), &show, kListDelay, 1);
}


void
BeMinesWindow::_Lost()
{
	fSounds.Play(kSoundLose);
	if (fActive)
		fController.Rumble(BGameKit::B_RUMBLE_BUMP, 1);
}


void
BeMinesWindow::_SetByHand(bool paused)
{
	if (!fGame.IsStarted() || fGame.IsOver() || fBestTimes->IsShown())
		paused = false;
	fPausedByHand = paused;
	_UpdateRunning();
}


// #pragma mark - the best times


BHighScoreList*
BeMinesWindow::_List() const
{
	return fLevel < kLevelCustom ? fLists[fLevel] : NULL;
}


int32
BeMinesWindow::_ListWin(char* name, size_t size)
{
	// The won game on the list, once, with the name of this account.
	if (fListed || !fGame.IsWon() || fGame.UsedSonar() || fCheat)
		return -1;
	fListed = true;
	return BestTimesCard::ListWin(_List(), fNewTime, 0, name, size);
}


void
BeMinesWindow::_ListWinQuietly()
{
	// Without the list on the screen; Add() alone keeps it only until
	// BeMines ends.
	delete fListRunner;
	fListRunner = NULL;
	char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	if (_ListWin(name, sizeof(name)) >= 0)
		_List()->Save();
}


void
BeMinesWindow::_ShowBestTimes(bool newEntry)
{
	if (fBestTimes->IsShown())
		return;
	// A field of the person's own size has no list: the easiest level's.
	int32 level = std::min(fLevel, (int32)kLevelExpert);
	if (fLevel == kLevelCustom)
		level = kLevelBeginner;
	const char* titles[kLevelCustom] = {
		B_TRANSLATE_COMMENT("BEST TIMES BEGINNER",
			"In capitals A to Z only"),
		B_TRANSLATE_COMMENT("BEST TIMES INTERMEDIATE",
			"In capitals A to Z only"),
		B_TRANSLATE_COMMENT("BEST TIMES EXPERT",
			"In capitals A to Z only") };
	fBestTimes->Show(fLists[level], titles[level]);
	_UpdateRunning();

	if (newEntry) {
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		const int32 index = _ListWin(name, sizeof(name));
		if (index >= 0)
			fBestTimesView->StartNameEntry(index, name);
	}
	fField->Fade(true);
}


void
BeMinesWindow::_CloseBestTimes()
{
	if (!fBestTimes->Close())
		return;
	fField->Fade(false);
	fField->MakeFocus(true);
	if (fNewGameAfterList) {
		// The list was shown for a won game: the next field.
		fNewGameAfterList = false;
		_NewGame();
		return;
	}
	_UpdateRunning();
}


// #pragma mark - the clock and the top


void
BeMinesWindow::_UpdateRunning()
{
	const bool playing = fGame.IsStarted() && !fGame.IsOver();
	if (!playing)
		fPausedByHand = false;
	const bool away = !fActive || fMinimized || fClosing;
	const bool paused = playing && (fPausedByHand || away);
	fClock.Run(playing && !paused && !fBestTimes->IsShown());
	if (paused)
		_UpdateFace();
	fField->SetPaused(paused);
	_UpdateTop();
}


void
BeMinesWindow::_UpdateTop()
{
	char time[32];
	BGameKit::format_game_time(fClock.Elapsed() / 1000000, time,
		sizeof(time));
	char best[32] = "-";
	BGameKit::high_score_entry entry;
	if (_List() != NULL && _List()->GetEntry(0, &entry) == B_OK)
		BGameKit::format_game_time(entry.score, best, sizeof(best));
	BString label(B_TRANSLATE("Time %time%, best time %best%"));
	label.ReplaceFirst("%time%", time);
	label.ReplaceFirst("%best%", best);
	fScoreView->SetTexts(time, best, label.String());
	fMinesView->SetCount(fGame.MineCount() - fGame.CountFlags());

	const float width = std::max(fMinesView->PreferredSize().width,
		fScoreView->PreferredSize().width);
	if (width != fTopWidth) {
		fTopWidth = width;
		fMinesView->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
		fScoreView->SetExplicitMinSize(BSize(width, B_SIZE_UNSET));
	}
}


void
BeMinesWindow::_UpdateFace(bool held)
{
	Face face = held ? kFaceWorried : kFacePlain;
	if (fGame.IsWon())
		face = kFaceWon;
	else if (fGame.IsLost())
		face = kFaceLost;
	fFace->SetFace(face);
}


// #pragma mark - the size


BSize
BeMinesWindow::_Chrome()
{
	const float top = std::max(std::max(fMinesView->PreferredSize().height,
		fFace->PreferredSize().height), fScoreView->PreferredSize().height);
	float bar = 0;
	for (int32 i = 0; i < 4; i++)
		bar = std::max(bar, fButtons[i]->PreferredSize().height);
	return BSize(2 * kInset, 2 * kInset + top + 1 + bar + 1 + 2 * kSpacing);
}


float
BeMinesWindow::_LargestSide()
{
	BSize room;
	game_window_room(this, room);
	const BSize chrome = _Chrome();
	const BSize empty = fField->SizeFor(0);
	return std::max(1.0f, floorf(std::min(
		(room.width - chrome.width - empty.width) / fGame.Width(),
		(room.height - chrome.height - empty.height) / fGame.Height())));
}


void
BeMinesWindow::_FitWindow(float side)
{
	// Tiles of `side` where the screen has the room for them.
	const float largest = _LargestSide();
	side = std::min(side, largest);
	fField->SetExplicitMinSize(fField->SizeFor(
		std::min(kSmallestSide * font_unit(), largest)));
	UpdateSizeLimits();
	const BSize chrome = _Chrome();
	const BSize field = fField->SizeFor(side);
	ResizeTo(ceilf(field.width + chrome.width),
		ceilf(field.height + chrome.height));
	fGivenSide = side;
		// the field takes it down to whole pixels
	keep_game_window_on_screen(this);
}


void
BeMinesWindow::_MaxField(int32& width, int32& height)
{
	// The largest field with tiles that can still be read.
	BSize room;
	game_window_room(this, room);
	const BSize chrome = _Chrome();
	const BSize empty = fField->SizeFor(0);
	const float side = kSmallestSide * font_unit();
	width = std::max((int32)MineGame::kMinSide, std::min(
		(int32)MineGame::kMaxSide,
		(int32)((room.width - chrome.width - empty.width) / side)));
	height = std::max((int32)MineGame::kMinSide, std::min(
		(int32)MineGame::kMaxSide,
		(int32)((room.height - chrome.height - empty.height) / side)));
}


// #pragma mark - the menu and the controller


void
BeMinesWindow::_UseTiles(const char* key)
{
	if (fTiles.Use(key) != B_OK)
		return;
	fField->TilesChanged();
	fFace->TilesChanged();
	_SaveSoon();
}


void
BeMinesWindow::_ShowMoreMenu()
{
	BPopUpMenu* menu = new BPopUpMenu("more", false, false);
	const char* const kNames[kLevelCount] = { B_TRANSLATE("Beginner"),
		B_TRANSLATE("Intermediate"), B_TRANSLATE("Expert"),
		B_TRANSLATE("Custom" B_UTF8_ELLIPSIS) };
	for (int32 i = 0; i < kLevelCount; i++) {
		BMessage* message = new BMessage(i == kLevelCustom
			? kMsgAskCustom : kMsgLevel);
		message->AddInt32("level", i);
		BMenuItem* item = new BMenuItem(kNames[i], message);
		item->SetMarked(fLevel == i);
		menu->AddItem(item);
	}
	menu->AddSeparatorItem();

	BMenu* tiles = new BMenu(B_TRANSLATE("Tiles"));
	for (int32 i = 0; i < TileSet::CountSets(); i++) {
		const TileSet::Name set = TileSet::SetAt(i);
		BMessage* message = new BMessage(kMsgTiles);
		message->AddString("tiles", set.key);
		BMenuItem* item = new BMenuItem(
			BLocaleRoster::Default()->GetCatalog()->GetString(set.label,
				"TileSet"), message);
		item->SetMarked(strcmp(set.key, fTiles.Key()) == 0);
		tiles->AddItem(item);
	}
	tiles->SetTargetForItems(this);
	menu->AddItem(tiles);
	BMenuItem* sounds = new BMenuItem(B_TRANSLATE("Sound effects"),
		new BMessage(kMsgSounds), 'S');
	sounds->SetMarked(fSounds.IsEnabled());
	menu->AddItem(sounds);
	menu->AddSeparatorItem();

	BMenuItem* pause = new BMenuItem(B_TRANSLATE("Pause"),
		new BMessage(kMsgPause), 'P');
	pause->SetMarked(fPausedByHand);
	pause->SetEnabled(fGame.IsStarted() && !fGame.IsOver()
		&& !fBestTimes->IsShown());
	menu->AddItem(pause);
	menu->AddItem(new BMenuItem(B_TRANSLATE("Achievements"),
		new BMessage(kMsgAchievements)));
	menu->AddItem(new BMenuItem(B_TRANSLATE("Help"),
		new BMessage(kMsgHelp)));
	menu->AddSeparatorItem();
	BMenuItem* about = new BMenuItem(
		B_TRANSLATE("About BeMines" B_UTF8_ELLIPSIS),
		new BMessage(B_ABOUT_REQUESTED), '?');
	menu->AddItem(about);
	menu->SetTargetForItems(this);
	about->SetTarget(be_app);
	menu->SetAsyncAutoDestruct(true);
	const BRect frame = fButtons[3]->ConvertToScreen(fButtons[3]->Bounds());
	menu->Go(frame.LeftBottom() + BPoint(0, 2), true, false, frame, true);
}


void
BeMinesWindow::_PollController()
{
	if (!fController.IsOpen() || !fActive)
		return;
	uint32 pressed;
	int32 stick;
	if (!fController.Poll(pressed, stick))
		return;
	const bool buttonA = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	const bool buttonB = (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0;
	const bool buttonX = (pressed & (1u << B_CONTROLLER_BUTTON_X)) != 0;

	if (fBestTimes->IsShown()) {
		if (fBestTimesView->IsEnteringName())
			return;
		if (buttonA)
			_NewGame();
		else if (buttonB)
			_CloseBestTimes();
		return;
	}
	if (fPausedByHand || fGame.IsOver()) {
		if (buttonA && fPausedByHand)
			_SetByHand(false);
		else if (buttonA)
			_NewGame();
		return;
	}
	switch (ControllerInput::Direction(pressed, stick)) {
		case kStickLeft:
			fField->MoveCursor(-1, 0);
			break;
		case kStickRight:
			fField->MoveCursor(1, 0);
			break;
		case kStickUp:
			fField->MoveCursor(0, -1);
			break;
		case kStickDown:
			fField->MoveCursor(0, 1);
			break;
	}
	int32 x;
	int32 y;
	if ((!buttonA && !buttonB && !buttonX) || !fField->GetCursor(x, y))
		return;
	if (buttonA && fGame.StateAt(x, y) == kTileOpen)
		FieldOpenAround(x, y);
	else if (buttonA)
		FieldOpen(x, y);
	else if (buttonB)
		FieldMark(x, y);
	else
		FieldSonar(x, y);
}


// #pragma mark - settings


bool
BeMinesWindow::_LoadSettings()
{
	BMessage settings;
	if (load_game_settings(kSettingsName, settings) != B_OK) {
		_StartGame();
		return false;
	}

	BRect frame;
	const bool placed = settings.FindRect("window frame", &frame) == B_OK
		&& frame.IsValid();
	if (placed) {
		MoveTo(frame.LeftTop());
		ResizeTo(frame.Width(), frame.Height());
	}
	fLevel = settings.GetInt32("level", kLevelBeginner);
	if (fLevel < 0 || fLevel >= kLevelCount)
		fLevel = kLevelBeginner;
	fSounds.SetEnabled(settings.GetBool("playsounds", true));
	fAchievements.Load(settings);

	// The numbers of a field of the person's own, within what the screen
	// has room for.
	int32 maxWidth;
	int32 maxHeight;
	_MaxField(maxWidth, maxHeight);
	fCustom[0] = std::max((int32)MineGame::kMinSide, std::min(maxWidth,
		(int32)settings.GetInt16("customwidth", fCustom[0])));
	fCustom[1] = std::max((int32)MineGame::kMinSide, std::min(maxHeight,
		(int32)settings.GetInt16("customheight", fCustom[1])));
	fCustom[2] = std::max((int32)1, std::min(fCustom[0] * fCustom[1] - 1,
		(int32)settings.GetInt16("customcount", fCustom[2])));

	// Earlier versions always wrote a theme; one that is not the default
	// was a choice.
	const char* tiles;
	if (settings.FindString("tiles", &tiles) == B_OK)
		fTiles.Use(tiles);
	else if (settings.FindString("theme", &tiles) == B_OK
		&& strcmp(tiles, "Default") != 0)
		fTiles.Use(tiles);
	_TakeOldBestTimes(settings);

	// The game in progress, as it was left.
	_StartGame();
	const void* data;
	ssize_t size;
	const int32 width = settings.GetInt32("game width", 0);
	const int32 height = settings.GetInt32("game height", 0);
	const int32 startWidth = fGame.Width();
	const int32 startHeight = fGame.Height();
	const int32 startMines = fGame.MineCount();
	if (width == startWidth && height == startHeight
		&& settings.FindData("game tiles", B_RAW_TYPE, &data, &size) == B_OK
		&& fGame.Restore(width, height, (const uint8*)data, size,
			settings.GetBool("game sonar", false))) {
		if (fGame.MineCount() == startMines)
			fClock.Reset(settings.GetInt64("game time", 0));
		else {
			// not a field of this level
			_StartGame();
		}
	}
	return placed;
}


void
BeMinesWindow::_TakeOldBestTimes(const BMessage& settings)
{
	// BeMines 1.2.1 kept one time per level. It wrote the name of the
	// second as "intame" and read "intname", so that name was lost.
	const char* const kTimes[kLevelCustom] = { "begbest", "intbest",
		"expbest" };
	const char* const kNames[kLevelCustom] = { "begname", "intame",
		"expname" };
	for (int32 i = 0; i < kLevelCustom; i++) {
		const int16 seconds = settings.GetInt16(kTimes[i], 0);
		if (seconds <= 0 || seconds >= 999 || fLists[i]->CountEntries() > 0)
			continue;
		char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
		BHighScoreList::CleanName(settings.GetString(kNames[i], ""), name,
			sizeof(name));
		if (name[0] == '\0')
			BHighScoreList::GetDefaultName(name, sizeof(name));
		if (fLists[i]->Add(name, seconds, 0) >= 0)
			fLists[i]->Save();
	}
}


void
BeMinesWindow::_SaveSettings()
{
	delete fSaveRunner;
	fSaveRunner = NULL;
	BMessage settings;
	settings.AddRect("window frame", Frame());
	settings.AddInt32("level", fLevel);
	settings.AddString("tiles", fTiles.Key());
	settings.AddBool("playsounds", fSounds.IsEnabled());
	settings.AddInt16("customwidth", fCustom[0]);
	settings.AddInt16("customheight", fCustom[1]);
	settings.AddInt16("customcount", fCustom[2]);
	fAchievements.Save(settings);
	if (fGame.IsStarted() && !fGame.IsOver() && !fCheat) {
		std::vector<uint8> tiles;
		fGame.Save(tiles);
		settings.AddInt32("game width", fGame.Width());
		settings.AddInt32("game height", fGame.Height());
		settings.AddData("game tiles", B_RAW_TYPE, tiles.data(),
			tiles.size());
		settings.AddInt64("game time", fClock.Elapsed());
		settings.AddBool("game sonar", fGame.UsedSonar());
	}
	// The best times in the same file stay.
	save_game_settings(kSettingsName, settings, kOwnedSettings,
		sizeof(kOwnedSettings) / sizeof(kOwnedSettings[0]));
}


void
BeMinesWindow::_SaveSoon()
{
	// A second after a change, so a crash or a power cut loses at most
	// that.
	if (fSaveRunner != NULL || fClosing)
		return;
	BMessage save(kMsgSave);
	fSaveRunner = new BMessageRunner(BMessenger(this), &save, kSaveDelay, 1);
	if (fSaveRunner->InitCheck() != B_OK)
		_SaveSettings();
}


// #pragma mark - messages


void
BeMinesWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgNewGame:
			_NewGame();
			break;
		case kMsgMarking:
			fField->SetMarking(fButtons[0]->Value() == B_CONTROL_ON);
			break;
		case kMsgLevel:
		{
			int32 level;
			if (message->FindInt32("level", &level) == B_OK && level >= 0
				&& level < kLevelCustom)
				_SetLevel(level);
			break;
		}
		case kMsgAskCustom:
		{
			int32 maxWidth;
			int32 maxHeight;
			_MaxField(maxWidth, maxHeight);
			(new CustomWindow(this, fCustom[0], fCustom[1], fCustom[2],
				maxWidth, maxHeight))->Show();
			break;
		}
		case kMsgCustomLevel:
			if (message->FindInt32("width", &fCustom[0]) == B_OK
				&& message->FindInt32("height", &fCustom[1]) == B_OK
				&& message->FindInt32("mines", &fCustom[2]) == B_OK)
				_SetLevel(kLevelCustom);
			break;
		case kMsgTiles:
		{
			const char* tiles;
			if (message->FindString("tiles", &tiles) == B_OK)
				_UseTiles(tiles);
			break;
		}
		case kMsgSounds:
			fSounds.SetEnabled(!fSounds.IsEnabled());
			_SaveSoon();
			break;
		case kMsgPause:
			_SetByHand(!fPausedByHand);
			break;
		case kMsgAchievements:
			(new AchievementsWindow(this, fAchievements))->Show();
			break;
		case kMsgResetAchievements:
			fAchievements.Reset();
			_SaveSoon();
			(new AchievementsWindow(this, fAchievements))->Show();
			break;
		case kMsgHelp:
			(new HelpWindow(this))->Show();
			break;
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
			break;
		case kMsgMore:
			_ShowMoreMenu();
			break;

		case kMsgBestTimes:
			if (!fBestTimes->IsShown()) {
				// A win that waits for its list gets it now.
				const bool waiting = fListRunner != NULL;
				delete fListRunner;
				fListRunner = NULL;
				fNewGameAfterList = waiting;
				_ShowBestTimes(waiting);
			} else if (!fBestTimesView->IsEnteringName())
				_CloseBestTimes();
			break;
		case kMsgShowList:
			if (fListRunner == NULL)
				break;
				// a new game was started just before
			delete fListRunner;
			fListRunner = NULL;
			if (!fBestTimes->IsShown()) {
				fNewGameAfterList = true;
				_ShowBestTimes(true);
			}
			break;
		case kMsgBestTimesFaded:
			fBestTimes->Faded();
			break;
		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseBestTimes();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_NewGame();
			break;
		case BGameKit::B_HIGH_SCORE_NAME_ENTERED:
			_UpdateTop();
			break;

		case kMsgClockTick:
			_UpdateTop();
			break;
		case kMsgSave:
			_SaveSettings();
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

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
