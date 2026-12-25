/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the window while a game is played: the time, the cards, the end
 * of a game, the high scores and the game controller.
 */


#include "TinRocketWindow.h"

#include <Catalog.h>
#include <MessageQueue.h>
#include <MessageRunner.h>

#include <GameController.h>
#include <HighScoreList.h>
#include <HighScoreView.h>

#include <algorithm>

#include "BestTimesCard.h"
#include "GameView.h"
#include "MessageCard.h"
#include "StatusView.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "TinRocketWindow"


using namespace TinRocket;


static const bigtime_t kStepTime
	= (bigtime_t)1000000 * Game::kStepTicks / kTicksPerSecond;
static const bigtime_t kLongestFrame = 100000;
	// after a longer wait the game goes on from where it was
static const int16 kStickHeld = 14000;


static void
replace_number(BString& text, const char* place, int32 number)
{
	BString digits;
	digits << number;
	text.ReplaceFirst(place, digits);
}


// #pragma mark - time


bool
TinRocketWindow::_Runs() const
{
	return !fFinished && fCard == kNoCard && !fEnded && !fGame.IsOnTitle()
		&& !fScores->IsShown();
}


void
TinRocketWindow::_UpdateRunner()
{
	if (_Runs() == (fRunner != NULL))
		return;
	delete fRunner;
	fRunner = NULL;
	if (!_Runs()) {
		fSound.Stop();
		return;
	}
	fLastTime = system_time();
	fTimeLeft = 0;
	fPadPressed = 0;
	BMessage frame(kMsgFrame);
	fRunner = new BMessageRunner(BMessenger(this), &frame,
		kStepTime / 2);
		// twice as often as a step, so that none comes late
}


void
TinRocketWindow::_Frame()
{
	// Late messages are one frame together.
	if (!_Runs() || MessageQueue()->FindMessage((uint32)kMsgFrame, 0) != NULL)
		return;
	const bigtime_t now = system_time();
	fTimeLeft = std::min(fTimeLeft + now - fLastTime, kLongestFrame);
	fLastTime = now;
	if (fTimeLeft < kStepTime)
		return;

	uint32 pressed = fView->TakePressedKeys() | fPadPressed;
	fPadPressed = 0;
	while (fTimeLeft >= kStepTime && _Runs()) {
		fTimeLeft -= kStepTime;
		_StepGame(fView->HeldKeys() | fPadHeld, pressed);
		pressed = 0;
	}
	fView->ShowFrame();
	_UpdateStatus();
}


void
TinRocketWindow::_StepGame(uint32 held, uint32 pressed)
{
	_HandleEvent(fGame.Step(held, pressed));
}


void
TinRocketWindow::_HandleEvent(GameEvent event)
{
	switch (event) {
		case kStatueSpoke:
			_ShowCard(kStatueCard);
			break;
		case kShipNeedsParts:
			_ShowCard(kShipCard);
			break;
		case kBackOnMap:
			_KeepCurrentGame();
			_SaveSettings();
			break;
		case kGameLost:
		case kGameWon:
			fEnded = true;
			fWon = event == kGameWon;
			fListed = false;
			fSaves.Remove(SavedGames::kCurrent);
			_SaveSettings();
			_ShowCard(kEndCard);
			break;
		default:
			break;
	}
	_UpdateRunner();
}


void
TinRocketWindow::_UpdateStatus()
{
	if (fGame.IsOnTitle())
		fStatus->MakeEmpty();
	else
		fStatus->SetTo(fGame.CurrentProgress(), fGame.Keys());
}


// #pragma mark - the game


void
TinRocketWindow::_StartGame(const Progress& progress)
{
	fScores->Close();
	_ListScoreQuietly();
	fEnded = false;
	fView->HideCard();
	fCard = kNoCard;
	fGame.Start(progress);
	_KeepCurrentGame();
	_SaveSettings();
	fView->MakeFocus(true);
	fView->ShowFrame();
	_UpdateStatus();
	_UpdateRunner();
}


void
TinRocketWindow::_KeepCurrentGame()
{
	if (!fEnded && !fGame.IsOnTitle())
		fSaves.Put(SavedGames::kCurrent, fGame.ProgressToSave());
}


void
TinRocketWindow::_ShowTitle()
{
	fEnded = false;
	fGame.ShowTitle();
	fView->ShowFrame();
	_UpdateStatus();
	_ShowCard(kTitleCard);
}


void
TinRocketWindow::_Pause()
{
	if (_Runs())
		_ShowCard(kPauseCard);
}


void
TinRocketWindow::_Continue()
{
	if (fCard == kTitleCard) {
		if (fSaves.Has(SavedGames::kCurrent))
			_StartGame(fSaves.At(SavedGames::kCurrent));
		return;
	}
	if (fCard == kNoCard || fCard == kEndCard)
		return;
	fView->HideCard();
	fCard = kNoCard;
	fView->MakeFocus(true);
	_UpdateRunner();
}


void
TinRocketWindow::_ShowCard(CardKind kind)
{
	const char* keys = B_TRANSLATE("Arrow keys: walk. Z or Ctrl: jump. X: "
		"pogo stick. Space: shoot. P: pause. Alt+Enter: full screen.\n\nOn "
		"the map, jump or shoot to go into a level.");
	MessageCard* card = fView->Card();
	fCard = kind;
	switch (kind) {
		case kTitleCard:
			if (fSaves.Has(SavedGames::kCurrent)) {
				card->SetTo(B_TRANSLATE_SYSTEM_NAME("Tin Rocket"), keys,
					B_TRANSLATE("Continue"), kMsgContinue,
					B_TRANSLATE("New game"), kMsgNewGame);
			} else {
				card->SetTo(B_TRANSLATE_SYSTEM_NAME("Tin Rocket"), keys,
					B_TRANSLATE("New game"), kMsgNewGame);
			}
			break;
		case kPauseCard:
			if (fGame.IsInLevel()) {
				BString text(keys);
				text << "\n\n" << B_TRANSLATE("Leaving the level costs a "
					"life.");
				card->SetTo(B_TRANSLATE("Paused"), text,
					B_TRANSLATE("Continue"), kMsgContinue,
					B_TRANSLATE("Leave level"), kMsgGiveUp);
			} else {
				card->SetTo(B_TRANSLATE("Paused"), keys,
					B_TRANSLATE("Continue"), kMsgContinue);
			}
			break;
		case kStatueCard:
		{
			// The lines are made for a narrow window; only an empty line
			// ends a paragraph here.
			BString text(fGame.StatueText().c_str());
			text.ReplaceAll("\n\n", "\f");
			text.ReplaceAll("\n", " ");
			text.ReplaceAll("\f", "\n\n");
			card->SetTo(B_TRANSLATE("A message"), text,
				B_TRANSLATE("Continue"), kMsgContinue);
			break;
		}
		case kShipCard:
		{
			BString text(B_TRANSLATE("Ship parts found: %parts% of %all%. "
				"The others are still in the levels."));
			replace_number(text, "%parts%",
				fGame.CurrentProgress().CountParts());
			replace_number(text, "%all%", kPartCount);
			card->SetTo(B_TRANSLATE("The ship cannot fly yet"), text,
				B_TRANSLATE("Continue"), kMsgContinue);
			break;
		}
		case kEndCard:
			_ShowEndCard();
			break;
		case kNoCard:
			return;
	}
	fView->ShowCard(kind == kTitleCard);
	_UpdateRunner();
}


void
TinRocketWindow::_ShowEndCard()
{
	const Progress& progress = fGame.CurrentProgress();
	BString text(B_TRANSLATE("Score: %score%. Levels done: %levels%."));
	replace_number(text, "%score%", progress.score);
	replace_number(text, "%levels%", progress.CountLevels());
	if (fWon) {
		text.Prepend("\n\n");
		text.Prepend(B_TRANSLATE("You found all the parts, and the ship can "
			"fly home."));
	}
	fView->Card()->SetTo(fWon ? B_TRANSLATE("You made it")
		: B_TRANSLATE("Game over"), text, B_TRANSLATE("Continue"),
		kMsgEndSeen);
}


// #pragma mark - the end of a game and the high scores


int32
TinRocketWindow::_ListScore(char* name, size_t size)
{
	// Once for each game that ended.
	if (!fEnded || fListed)
		return -1;
	fListed = true;
	const Progress& progress = fGame.CurrentProgress();
	return BestTimesCard::ListWin(fList, progress.score,
		progress.CountLevels(), name, size);
}


void
TinRocketWindow::_ListScoreQuietly()
{
	// A score that did not reach the list yet gets there with the name of
	// the last entry.
	char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	if (_ListScore(name, sizeof(name)) >= 0)
		fList->Save();
}


void
TinRocketWindow::_EndSeen()
{
	if (!fEnded || fScores->IsShown())
		return;
	fList->Load();
	if (!fListed && fList->PlaceFor(fGame.CurrentProgress().score) >= 0)
		_ShowScores();
	else
		_ShowTitle();
}


void
TinRocketWindow::_ShowScores()
{
	if (fScores->IsShown())
		return;
	_Pause();
	fScores->Show(fList, B_TRANSLATE_COMMENT("HIGH SCORES",
		"In capitals A to Z only"));
	_UpdateRunner();

	char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	int32 index = _ListScore(name, sizeof(name));
	if (index >= 0) {
		fSound.PlaySound(kSoundHighScore);
		fScoresView->StartNameEntry(index, name);
	}
}


void
TinRocketWindow::_CloseScores()
{
	if (!fScores->Close())
		return;
	fView->MakeFocus(true);
	if (fEnded)
		_ShowTitle();
	_UpdateRunner();
}


// #pragma mark - the game controller


void
TinRocketWindow::_PollController()
{
	uint32 pressed;
	int32 stick;
	if (!fController.IsOpen() || !IsActive()
		|| !fController.Poll(pressed, stick)) {
		fPadHeld = 0;
		return;
	}
	const bool start = (pressed & (1u << B_CONTROLLER_BUTTON_START)) != 0;
	const bool main = (pressed & (1u << B_CONTROLLER_BUTTON_A)) != 0;
	if (fScores->IsShown()) {
		if (!fScoresView->IsEnteringName()
			&& (main || (pressed & (1u << B_CONTROLLER_BUTTON_B)) != 0))
			_CloseScores();
		return;
	}
	if (fCard != kNoCard) {
		if (start || main)
			PostMessage(fView->Card()->FirstMessage());
		return;
	}
	if (start) {
		_Pause();
		return;
	}

	static const struct {
		game_controller_button	button;
		uint32					input;
	} kButtons[] = {
		{ B_CONTROLLER_BUTTON_DPAD_LEFT, kInputLeft },
		{ B_CONTROLLER_BUTTON_DPAD_RIGHT, kInputRight },
		{ B_CONTROLLER_BUTTON_DPAD_UP, kInputUp },
		{ B_CONTROLLER_BUTTON_DPAD_DOWN, kInputDown },
		{ B_CONTROLLER_BUTTON_A, kInputJump },
		{ B_CONTROLLER_BUTTON_B, kInputPogo },
		{ B_CONTROLLER_BUTTON_X, kInputFire }
	};
	const BGameController* pad = fController.Controller();
	fPadHeld = 0;
	for (size_t i = 0; i < sizeof(kButtons) / sizeof(kButtons[0]); i++) {
		if (pad->IsButtonDown(kButtons[i].button))
			fPadHeld |= kButtons[i].input;
		if ((pressed & (1u << kButtons[i].button)) != 0)
			fPadPressed |= kButtons[i].input;
	}
	const int16 x = pad->AxisValue(B_CONTROLLER_AXIS_LEFT_X);
	const int16 y = pad->AxisValue(B_CONTROLLER_AXIS_LEFT_Y);
	if (x < -kStickHeld)
		fPadHeld |= kInputLeft;
	else if (x > kStickHeld)
		fPadHeld |= kInputRight;
	if (y < -kStickHeld)
		fPadHeld |= kInputUp;
	else if (y > kStickHeld)
		fPadHeld |= kInputDown;
}
