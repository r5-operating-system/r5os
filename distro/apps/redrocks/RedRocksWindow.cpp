/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the window: its parts and the messages.
 */


#include "RedRocksWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <LayoutBuilder.h>
#include <MessageRunner.h>

#include <GameController.h>
#include <HighScoreList.h>
#include <HighScoreView.h>
#include <R5Icons.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <algorithm>

#include "BestTimesCard.h"
#include "GameSettings.h"
#include "GameView.h"
#include "MessageCard.h"
#include "StatusView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksWindow"


using namespace RedRocks;
using BAppearanceKit::BToolButton;
using BGameKit::BHighScoreList;
using BGameKit::BHighScoreView;


static const char* const kListName = "episode 1";


RedRocksWindow::RedRocksWindow(GameData* data)
	:
	BWindow(BRect(0, 0, 667, 479), B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TITLED_WINDOW,
		B_ASYNCHRONOUS_CONTROLS | B_AUTO_UPDATE_SIZE_LIMITS),
	fData(data),
	fSound(data->tones),
	fGame(*data, fSound, (uint32)system_time()),
	fRunner(NULL),
	fLastTime(0),
	fTimeLeft(0),
	fPadHeld(0),
	fPadPressed(0),
	fCard(kNoCard),
	fEnded(false),
	fWon(false),
	fListed(false),
	fPlaced(false),
	fFullScreen(false),
	fFinished(false)
{
	fList = new BHighScoreList(kRedRocksSettings, kListName);
	fSaves.Load();
	fSound.SetEnabled(fSaves.sound);

	BAppearanceKit::set_window_glass(this, true);
	_BuildLayout();

	// Alt is R5's command key.
	AddShortcut('N', B_COMMAND_KEY, new BMessage(kMsgNewGame));
	AddShortcut('H', B_COMMAND_KEY, new BMessage(kMsgHighScores));
	AddShortcut('P', B_COMMAND_KEY, new BMessage(kMsgPause));
	AddShortcut(B_ENTER, B_COMMAND_KEY, new BMessage(kMsgFullScreen));

	_PlaceWindow();
	fView->MakeFocus(true);
	_ShowTitle();
}


RedRocksWindow::~RedRocksWindow()
{
	delete fRunner;
	delete fScores;
	fController.Close();
	fSound.Stop();
	fScoresView->SetList(NULL);
	delete fList;

	// The view draws from the files, and the views go after this.
	BView* root = ChildAt(0);
	root->RemoveSelf();
	delete root;
	delete fData;
}


void
RedRocksWindow::_BuildLayout()
{
	fStatus = new StatusView();
	fView = new GameView(fGame);
	fScoresView = new BHighScoreView("high scores");
	fScoresView->SetTarget(BMessenger(this));
	fScoresView->SetDetail(BGameKit::B_HIGH_SCORE_DETAIL_NUMBER,
		B_TRANSLATE_COMMENT("LEVELS",
			"Column head of the high scores, in capitals A to Z only"));

	BView* cards = new BView("cards", 0);
	cards->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	fCards->AddView(fView);
	fCards->AddView(fScoresView);
	fCards->SetVisibleItem((int32)0);
	fScores = new BestTimesCard(fCards, fScoresView, BMessenger(this),
		kMsgScoresFaded);

	BToolButton* newGame = new BToolButton("new game", R5_GLYPH_RELOAD,
		new BMessage(kMsgNewGame));
	newGame->SetToolTip(B_TRANSLATE("New game (Alt+N)"));
	BToolButton* scores = new BToolButton("high scores button",
		R5_GLYPH_TROPHY, new BMessage(kMsgHighScores));
	scores->SetToolTip(B_TRANSLATE("High scores (Alt+H)"));
	BToolButton* more = new BToolButton("more", R5_GLYPH_MORE,
		new BMessage(kMsgMore));
	more->SetToolTip(B_TRANSLATE("More: pause, full screen, saved games, "
		"sound, game files"));
	fButtons[0] = newGame;
	fButtons[1] = scores;
	fButtons[2] = more;

	fButtonRow = new BView("buttons", 0);
	fButtonRow->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BLayoutBuilder::Group<>(fButtonRow, B_HORIZONTAL, 10)
		.AddGlue()
		.Add(newGame)
		.Add(scores)
		.Add(more)
		.AddGlue();

	// One view over the whole window, so that the destructor can take
	// everything out at once.
	BView* root = new BView("root", 0);
	root->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	BLayoutBuilder::Group<>(root, B_VERTICAL, kWindowSpacing)
		.SetInsets(kWindowInset)
		.Add(fStatus)
		.Add(cards)
		.Add(fButtonRow);
	SetLayout(new BGroupLayout(B_VERTICAL, 0));
	AddChild(root);
}


void
RedRocksWindow::_PlaceWindow()
{
	if (fSaves.windowFrame.IsValid()) {
		MoveTo(fSaves.windowFrame.LeftTop());
		ResizeTo(fSaves.windowFrame.Width(), fSaves.windowFrame.Height());
		keep_game_window_on_screen(this);
		fPlaced = true;
		return;
	}
	// The first time: the picture twice its size, in the middle of the room
	// on the screen, as Memory.
	ResizeToPreferred();
	BSize maxSize;
	BRect room = game_window_room(this, maxSize);
	ResizeTo(std::min(Frame().Width(), maxSize.width),
		std::min(Frame().Height(), maxSize.height));
	CenterIn(room);
}


void
RedRocksWindow::_MakeRoomForPicture()
{
	// The first time the window fits the picture without a border: a whole
	// number of times its size in pixels of the screen, twice its size or
	// the nearest below that. What the layout gives the other parts counts,
	// so that is measured.
	if (fPlaced)
		return;
	fPlaced = true;
	Layout(true);
	const float otherWidth = Frame().Width() - fView->Bounds().Width();
	const float otherHeight = Frame().Height() - fView->Bounds().Height();
	BSize maxSize;
	BRect room = game_window_room(this, maxSize);
	int32 times = (int32)(fView->ScreenScale() * 2);
	BSize size = fView->SizeFor(times);
	while (times > 1 && (size.width + otherWidth > maxSize.width
			|| size.height + otherHeight > maxSize.height)) {
		size = fView->SizeFor(--times);
	}
	ResizeTo(size.width + otherWidth, size.height + otherHeight);
	CenterIn(room);
}


void
RedRocksWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		// The window's glass shows round the picture; the picture itself is
		// solid.
		BView* glass[] = { ChildAt(0), fCards->Owner(), fScoresView, fStatus,
			fButtonRow, fButtons[0], fButtons[1], fButtons[2] };
		for (size_t i = 0; i < sizeof(glass) / sizeof(glass[0]); i++)
			BAppearanceKit::set_view_glass(glass[i], true);
		_MakeRoomForPicture();
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
}


void
RedRocksWindow::Finish()
{
	if (fFinished)
		return;
	fFinished = true;
	_UpdateRunner();
	BGameController::StopWatching(BMessenger(this));
	// A name being typed is kept as it was typed.
	if (fScoresView->IsEnteringName())
		fScoresView->FinishNameEntry();
	_ListScoreQuietly();
	_KeepCurrentGame();
	_SaveSettings();
}


bool
RedRocksWindow::QuitRequested()
{
	Finish();
	be_app->PostMessage(B_QUIT_REQUESTED);
	return true;
}


void
RedRocksWindow::WindowActivated(bool active)
{
	BWindow::WindowActivated(active);
	if (!active) {
		fController.Reset();
		_Pause();
	}
}


void
RedRocksWindow::Minimize(bool minimize)
{
	if (minimize)
		_Pause();
	BWindow::Minimize(minimize);
}


void
RedRocksWindow::_SaveSettings()
{
	fSaves.windowFrame = fFullScreen ? fFrame : Frame();
	fSaves.sound = fSound.IsEnabled();
	fSaves.Save();
}


// #pragma mark - messages


void
RedRocksWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgFrame:
			_Frame();
			break;
		case kMsgPoll:
			_PollController();
			break;

		case kMsgPause:
			if (fCard != kPauseCard)
				_Pause();
			else if (!message->GetBool("stay", false))
				_Continue();
			break;
		case kMsgCardKey:
			// Escape does not start a game.
			if (fCard != kNoCard && !(fCard == kTitleCard
					&& message->GetBool("escape", false)))
				PostMessage(fView->Card()->FirstMessage());
			break;
		case kMsgContinue:
			_Continue();
			break;
		case kMsgGiveUp:
			fView->HideCard();
			fCard = kNoCard;
			_HandleEvent(fGame.GiveUpLevel());
			break;
		case kMsgEndSeen:
			_EndSeen();
			break;

		case kMsgNewGame:
			if (_HasGame() && !message->GetBool("sure", false)) {
				BMessage then(kMsgNewGame);
				then.AddBool("sure", true);
				_Pause();
				_Ask(B_TRANSLATE("Start a new game? The game in progress "
					"ends. Games you saved stay."), B_TRANSLATE("New game"),
					then);
			} else
				_StartGame(Progress());
			break;
		case kMsgOpenGame:
		{
			int32 slot = message->GetInt32("slot", -1);
			if (!fSaves.Has(slot))
				break;
			if (_HasGame() && !message->GetBool("sure", false)) {
				BMessage then(*message);
				then.AddBool("sure", true);
				_Ask(B_TRANSLATE("Open this game? The game in progress ends. "
					"Games you saved stay."), B_TRANSLATE("Open"), then);
			} else
				_StartGame(fSaves.At(slot));
			break;
		}
		case kMsgSaveGame:
			if (!fGame.IsOnTitle() && !fEnded) {
				fSaves.Put(message->GetInt32("slot", -1),
					fGame.ProgressToSave());
				_SaveSettings();
			}
			break;
		case kMsgAnswer:
		{
			BMessage then;
			if (message->GetInt32("which", 0) == 1
				&& message->FindMessage("then", &then) == B_OK)
				PostMessage(&then);
			break;
		}

		case kMsgHighScores:
			if (!fScores->IsShown())
				_ShowScores();
			else if (!fScoresView->IsEnteringName())
				_CloseScores();
			break;
		case kMsgScoresFaded:
			fScores->Faded();
			break;
		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseScores();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_CloseScores();
			PostMessage(kMsgNewGame);
			break;
		case BGameKit::B_HIGH_SCORE_NAME_ENTERED:
			// BHighScoreView saved the list; it stays open until Escape.
			break;

		case kMsgMore:
			_ShowMoreMenu();
			break;
		case kMsgFullScreen:
			_ToggleFullScreen();
			break;
		case kMsgSound:
			fSound.SetEnabled(!fSound.IsEnabled());
			_SaveSettings();
			break;

		case B_GAME_CONTROLLER_ADDED:
			fController.Open(BMessenger(this), kMsgPoll);
			break;
		case B_GAME_CONTROLLER_REMOVED:
			if (fController.IsOpen() && fController.DeviceName()
					== BString(message->GetString("device", ""))) {
				fController.Close();
				fPadHeld = 0;
				fController.Open(BMessenger(this), kMsgPoll);
			}
			break;

		default:
			BWindow::MessageReceived(message);
			break;
	}
}
