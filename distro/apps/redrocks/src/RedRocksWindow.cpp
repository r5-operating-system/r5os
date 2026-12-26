/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Red Rocks: the clock, what goes into the game, and the
 * messages. The cards are in WindowCards.cpp, the menu and the size in
 * WindowFrame.cpp.
 */


#include "RedRocksWindow.h"

#include <Application.h>
#include <CardLayout.h>
#include <Catalog.h>
#include <Message.h>

#include <GameController.h>
#include <HighScoreList.h>
#include <HighScoreView.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <stdlib.h>

#include <BestTimesCard.h>

#include "PictureView.h"
#include "StatusView.h"
#include "WindowMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksWindow"


using BGameKit::BHighScoreList;


namespace {


const int16 kStickOn = 14000;
	// how far the stick goes before it walks

const bigtime_t kUpdateTime = (bigtime_t)kTicksPerUpdate * kTimerPerTick
	* 1000000 / kTimerRate;


uint32
bit(int32 button)
{
	return (uint32)1 << button;
}


}	// namespace


RedRocksWindow::RedRocksWindow(std::unique_ptr<GameData> data,
	const Settings& settings)
	:
	BWindow(BRect(0, 0, 639, 479), B_TRANSLATE_SYSTEM_NAME("Red Rocks"),
		B_TITLED_WINDOW, B_AUTO_UPDATE_SIZE_LIMITS),
	fData(std::move(data)),
	fSettings(settings),
	fSession(*fData, (uint32)(system_time() ^ real_time_clock_usecs())),
	fSound(fData->sounds),
	fScores(NULL),
	fList(new BHighScoreList(kSettingsName, "episode 1")),
	fPressed(0),
	fIgnored(0),
	fPlace(-1),
	fShown(kNone),
	fActive(false),
	fMinimized(false),
	fClosing(false),
	fFullScreen(false),
	fPacer(-1),
	fPacing(1),
	fPending(0)
{
	fSound.SetEnabled(fSettings.sound);
	_BuildLayout();
	_FitWindow();
	_ShowCard(kStart);
	_Frame();
}


RedRocksWindow::~RedRocksWindow()
{
	fController.Close();
	delete fScores;
}


void
RedRocksWindow::Show()
{
	BWindow::Show();
	if (Lock()) {
		BView* glass[] = { fCards->Owner(), fScoresView, fStatus,
			fButtons[0], fButtons[1], fButtons[2] };
		for (BView* view : glass)
			BAppearanceKit::set_view_glass(view, true);
		Unlock();
	}
	fController.Open(BMessenger(this), kMsgPoll);
	BGameController::StartWatching(BMessenger(this));
	if (fPacer < 0) {
		fPacer = spawn_thread(_PaceEntry, "red rocks clock",
			B_DISPLAY_PRIORITY, this);
		if (fPacer >= 0)
			resume_thread(fPacer);
	}
}


bool
RedRocksWindow::QuitRequested()
{
	if (fClosing)
		return true;
	fClosing = true;
	BGameController::StopWatching(BMessenger(this));
	// A name being typed is kept as it was typed.
	if (fScoresView->IsEnteringName())
		fScoresView->FinishNameEntry();
	atomic_set(&fPacing, 0);
	if (fPacer >= 0) {
		status_t result;
		wait_for_thread(fPacer, &result);
	}
	_KeepGame();
	_Save();
	// Closing the window ends Red Rocks, also a quit that came from the
	// application. For other files the application opens the first window.
	const BMessage* message = CurrentMessage();
	be_app->PostMessage(message != NULL && message->what == kMsgOtherFiles
		? kMsgOtherFiles : (uint32)B_QUIT_REQUESTED);
	return true;
}


void
RedRocksWindow::WindowActivated(bool active)
{
	fActive = active;
	if (!active) {
		fController.Reset();
		_Pause();
	}
	_UpdatePlaying();
	BWindow::WindowActivated(active);
}


void
RedRocksWindow::Minimize(bool minimize)
{
	fMinimized = minimize;
	if (minimize)
		_Pause();
	_UpdatePlaying();
	BWindow::Minimize(minimize);
}


void
RedRocksWindow::MenusBeginning()
{
	_Pause();
	BWindow::MenusBeginning();
}


// #pragma mark - the clock


/*static*/ status_t
RedRocksWindow::_PaceEntry(void* self)
{
	((RedRocksWindow*)self)->_Pace();
	return B_OK;
}


void
RedRocksWindow::_Pace()
{
	const BMessenger window(this);
	bigtime_t next = system_time();
	while (atomic_get(&fPacing) != 0) {
		next += kUpdateTime;
		const bigtime_t now = system_time();
		if (next < now) {
			// The computer was busy: the game waits too, as one that is
			// slower.
			next = now;
		} else
			snooze_until(next, B_SYSTEM_TIMEBASE);
		if (atomic_test_and_set(&fPending, 1, 0) != 0)
			continue;
		BMessage tick(kMsgTick);
		if (window.SendMessage(&tick, (BHandler*)NULL, 0) != B_OK)
			atomic_set(&fPending, 0);
	}
}


void
RedRocksWindow::_UpdatePlaying()
{
	const bool playing = fActive && !fMinimized && !fClosing
		&& fShown == kNone && !fScores->IsShown();
	fPicture->SetPlaying(playing);
	fSound.SetPaused(!playing);
}


void
RedRocksWindow::_Tick()
{
	// Behind the start card the title goes on by itself.
	const bool still = fShown != kNone && fShown != kStart;
	if (still || fScores->IsShown() || fMinimized || fClosing) {
		fPressed = 0;
		return;
	}
	Input input;
	bool key = false;
	if (fShown == kNone && fActive) {
		fPicture->TakeInput(input, key);
		_ReadController(input, key);
	}
	fSession.Update(input, key, kTicksPerUpdate);
	fSound.Play(fSession.TakeSounds());
	if (fSession.TakeSaveNow()) {
		_KeepGame();
		_Save();
	}
	_Frame();
	if (fSession.Card() != kNoCard) {
		if (fSession.Card() == kGameOverCard || fSession.Card() == kEndCard)
			_ListScore();
		_ShowGameCard();
	} else if (fShown == kNone && !fSession.IsPlaying()
		&& !fSession.IsReading())
		_ShowCard(kStart);
}


void
RedRocksWindow::_Frame()
{
	fSession.Draw(fPicture->Picture());
	fPicture->Show(fSession.BorderColour());
	fStatus->SetGame(fSession.Game(), fSession.Keys(),
		fSession.IsPlaying());
}


void
RedRocksWindow::_ReadController(Input& input, bool& key)
{
	const uint32 pressed = fPressed;
	fPressed = 0;
	if (!fController.IsOpen())
		return;
	const BGameController& controller = *fController.Controller();
	// The button that closed a card does nothing until it is let go.
	fIgnored &= controller.ButtonValues();
	const uint32 held = (controller.ButtonValues() | pressed) & ~fIgnored;
	const int16 x = controller.AxisValue(B_CONTROLLER_AXIS_LEFT_X);
	const int16 y = controller.AxisValue(B_CONTROLLER_AXIS_LEFT_Y);
	input.left |= (held & bit(B_CONTROLLER_BUTTON_DPAD_LEFT)) != 0
		|| x < -kStickOn;
	input.right |= (held & bit(B_CONTROLLER_BUTTON_DPAD_RIGHT)) != 0
		|| x > kStickOn;
	input.up |= (held & bit(B_CONTROLLER_BUTTON_DPAD_UP)) != 0
		|| y < -kStickOn;
	input.down |= (held & bit(B_CONTROLLER_BUTTON_DPAD_DOWN)) != 0
		|| y > kStickOn;
	input.jump |= (held & bit(B_CONTROLLER_BUTTON_A)) != 0;
	input.pogo |= (held & bit(B_CONTROLLER_BUTTON_B)) != 0;
	input.shoot |= (held & bit(B_CONTROLLER_BUTTON_X)) != 0;
	if (pressed != 0) {
		key = true;
		fPicture->HideTouchPad();
	}
}


// #pragma mark - what is kept


void
RedRocksWindow::_KeepGame()
{
	if (!fSession.IsPlaying())
		return;
	fSettings.current.used = true;
	fSettings.current.game = fSession.Saved();
	fSettings.current.time = real_time_clock();
}


void
RedRocksWindow::_Save()
{
	fSettings.frame = fFullScreen ? fWindowedFrame : Frame();
	fSettings.Save();
}


// #pragma mark - messages


void
RedRocksWindow::DispatchMessage(BMessage* message, BHandler* handler)
{
	// A key that is still held from the game does not press a card's button.
	if (message->what == B_KEY_DOWN && fShown != kNone && !fScores->IsShown()
		&& message->HasInt32("be:key_repeat"))
		return;
	// The keys of the window, whichever view has the focus. Not while a
	// name is typed.
	if (message->what == B_KEY_DOWN && !fScores->IsShown()
		&& !message->HasInt32("be:key_repeat")
		&& (message->GetInt32("modifiers", 0)
			& (B_COMMAND_KEY | B_OPTION_KEY)) == 0) {
		const int32 key = message->GetInt32("raw_char", 0);
		if (fSession.IsReading() && fShown == kNone
			&& (key == B_PAGE_UP || key == B_PAGE_DOWN)) {
			fSession.ScrollText(key == B_PAGE_UP ? -fSession.TextPage()
				: fSession.TextPage());
			return;
		}
		if (key == B_ESCAPE || key == 'p' || key == 'P') {
			if (fShown == kPause || fShown == kGame)
				_PressCard(false);
			else if (fShown == kNewGame)
				PostMessage(kMsgKeepPlaying);
			else if (fShown == kNone && fSession.IsReading()) {
				fSession.CloseText();
				_CardClosed();
			} else if (fShown == kNone)
				_Pause();
			else if (key == B_ESCAPE && fFullScreen)
				_SetFullScreen(false);
			return;
		}
	}
	BWindow::DispatchMessage(message, handler);
}


void
RedRocksWindow::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case kMsgTick:
			_Tick();
			atomic_set(&fPending, 0);
			break;

		case kMsgPoll:
		{
			uint32 pressed;
			int32 stick;
			if (!fActive || !fController.Poll(pressed, stick))
				break;
			if (fScores->IsShown()) {
				if (!fScoresView->IsEnteringName() && pressed != 0)
					_CloseHighScores();
				fIgnored = fController.Controller()->ButtonValues();
			} else if (fShown != kNone) {
				fIgnored = fController.Controller()->ButtonValues();
				if ((pressed & (bit(B_CONTROLLER_BUTTON_A)
						| bit(B_CONTROLLER_BUTTON_START))) != 0)
					_PressCard(false);
				else if ((pressed & bit(B_CONTROLLER_BUTTON_B)) != 0)
					_PressCard(true);
			} else if ((pressed & bit(B_CONTROLLER_BUTTON_START)) != 0
				&& !fSession.IsReading())
				_Pause();
			else
				fPressed |= pressed;
			break;
		}

		case kMsgNewGame:
			_AskNewGame();
			break;
		case kMsgStartGame:
			_NewGame();
			break;
		case kMsgContinue:
			_Continue(fSettings.current.game);
			break;
		case kMsgCloseCard:
		case kMsgKeepPlaying:
			_CardClosed();
			break;
		case kMsgGameOver:
			_GameOver();
			break;
		case kMsgPause:
			if (fShown == kPause)
				_CardClosed();
			else
				_Pause();
			break;
		case kMsgStory:
			_OpenText(kStoryText);
			break;
		case kMsgHelp:
			_OpenText(kHelpText);
			break;

		case kMsgHighScores:
			if (!fScores->IsShown())
				_ShowHighScores();
			else if (!fScoresView->IsEnteringName())
				_CloseHighScores();
			break;
		case kMsgFaded:
			fScores->Faded();
			break;
		case BGameKit::B_HIGH_SCORE_CLOSE_REQUESTED:
			_CloseHighScores();
			break;
		case BGameKit::B_HIGH_SCORE_NEW_GAME_REQUESTED:
			_AskNewGame();
			break;

		case kMsgMore:
			_Pause();
			_ShowMoreMenu();
			break;
		case kMsgFullScreen:
			_SetFullScreen(!fFullScreen);
			break;
		case kMsgSound:
			fSettings.sound = !fSettings.sound;
			fSound.SetEnabled(fSettings.sound);
			_Save();
			break;
		case kMsgSaveGame:
		{
			const int32 place = message->GetInt32("place", -1);
			if (place < 0 || place >= kSavedGameCount
				|| !fSession.IsPlaying())
				break;
			_KeepGame();
			fSettings.places[place] = fSettings.current;
			_Save();
			break;
		}
		case kMsgOpenGame:
		{
			const int32 place = message->GetInt32("place", -1);
			if (place >= 0 && place < kSavedGameCount
				&& fSettings.places[place].used)
				_Continue(fSettings.places[place].game);
			break;
		}
		case kMsgOtherFiles:
			if (QuitRequested())
				Quit();
			break;
		case B_ABOUT_REQUESTED:
			be_app->PostMessage(B_ABOUT_REQUESTED);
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
