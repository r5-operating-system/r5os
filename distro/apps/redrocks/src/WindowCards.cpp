/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Red Rocks: the cards over the picture, the start and the end
 * of a game, and the high scores.
 */


#include "RedRocksWindow.h"

#include <Button.h>
#include <Catalog.h>

#include <HighScoreList.h>
#include <HighScoreView.h>

#include <BestTimesCard.h>

#include "GameCard.h"
#include "PictureView.h"
#include "WindowMessages.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "RedRocksWindow"


// #pragma mark - the cards


void
RedRocksWindow::_ShowCard(ShownCard card)
{
	CardText text;
	const bool saved = fSettings.current.used;
	switch (card) {
		case kNone:
			break;
		case kStart:
			text.title = B_TRANSLATE_SYSTEM_NAME("Red Rocks");
			text.low = true;
			text.mainLabel = saved ? B_TRANSLATE("Continue")
				: B_TRANSLATE("New game");
			text.mainMessage = saved ? kMsgContinue : kMsgStartGame;
			if (saved) {
				text.otherLabel = B_TRANSLATE("New game");
				text.otherMessage = kMsgNewGame;
			}
			break;
		case kPause:
			text.title = B_TRANSLATE("Pause");
			text.mainLabel = B_TRANSLATE("Continue");
			text.mainMessage = kMsgCloseCard;
			break;
		case kNewGame:
			text.title = B_TRANSLATE("Start a new game?");
			text.text = B_TRANSLATE("The game you are in ends.\nWith Save "
				"game in the menu you can keep it.");
			text.mainLabel = B_TRANSLATE("Keep playing");
			text.mainMessage = kMsgKeepPlaying;
			text.otherLabel = B_TRANSLATE("New game");
			text.otherMessage = kMsgStartGame;
			break;
		case kGame:
			_ShowGameCard();
			return;
	}
	fShown = card;
	fPicture->SetCard(card == kNone ? NULL : &text);
	if (card == kNone)
		fPicture->MakeFocus(true);
	else
		fPicture->Card()->MainButton()->MakeFocus(true);
	_UpdatePlaying();
}


void
RedRocksWindow::_ShowGameCard()
{
	CardText text;
	BString body;
	text.mainLabel = B_TRANSLATE("Continue");
	text.mainMessage = kMsgCloseCard;
	switch (fSession.Card()) {
		case kStatueCard:
			text.title = B_TRANSLATE("The statue speaks");
			body = fSession.Message().c_str();
			body.Trim();
			break;
		case kShipCard:
		{
			const char* const kParts[kPartCount] = {
				B_TRANSLATE_COMMENT("Joystick", "A part of the ship"),
				B_TRANSLATE_COMMENT("Battery", "A part of the ship"),
				B_TRANSLATE_COMMENT("Vacuum cleaner", "A part of the ship"),
				B_TRANSLATE_COMMENT("Everclear", "A part of the ship") };
			text.title = B_TRANSLATE("Your ship still needs:");
			for (int32 i = 0; i < kPartCount; i++) {
				if (!fSession.Game().parts[i])
					body << (body.IsEmpty() ? "" : "\n") << kParts[i];
			}
			break;
		}
		case kGameOverCard:
		case kEndCard:
			text.title = fSession.Card() == kEndCard
				? B_TRANSLATE("You made it home!")
				: B_TRANSLATE("Game over");
			body = B_TRANSLATE("Score: %score%\nLevels done: %levels%");
			body.ReplaceFirst("%score%", BString() << fSession.Game().score);
			body.ReplaceFirst("%levels%",
				BString() << (int32)fSession.Game().CountDone());
			text.mainMessage = kMsgGameOver;
			break;
		case kNoCard:
			return;
	}
	text.text = body.IsEmpty() ? NULL : body.String();
	fShown = kGame;
	fPicture->SetCard(&text);
	fPicture->Card()->MainButton()->MakeFocus(true);
	_UpdatePlaying();
}


void
RedRocksWindow::_CardClosed()
{
	// The pause can lie over a card of the game, and over the start.
	if (fShown == kGame)
		fSession.CloseCard();
	if (fSession.Card() != kNoCard)
		_ShowGameCard();
	else if (!fSession.IsPlaying() && !fSession.IsReading())
		_ShowCard(kStart);
	else
		_ShowCard(kNone);
}


void
RedRocksWindow::_PressCard(bool other)
{
	GameCard* card = fPicture->Card();
	if (card == NULL)
		return;
	BButton* button = other ? card->OtherButton() : card->MainButton();
	if (button != NULL)
		button->Invoke();
}


void
RedRocksWindow::_Pause()
{
	if (fShown == kNone && !fScores->IsShown() && !fClosing)
		_ShowCard(kPause);
}


// #pragma mark - the game


void
RedRocksWindow::_AskNewGame()
{
	_CloseHighScores();
	if (fSession.IsPlaying() || fSettings.current.used)
		_ShowCard(kNewGame);
	else
		_NewGame();
}


void
RedRocksWindow::_NewGame()
{
	_CloseHighScores();
	fSession.NewGame();
	_KeepGame();
	_ShowCard(kNone);
}


void
RedRocksWindow::_Continue(const Progress& game)
{
	_CloseHighScores();
	fSession.Continue(game);
	_KeepGame();
	_ShowCard(kNone);
}


void
RedRocksWindow::_ListScore()
{
	// At once, so that nothing is lost when Red Rocks closes with the card
	// still there. The name can be changed after the card.
	const Progress& game = fSession.Game();
	fSettings.current = SavedGame();
	_Save();
	fPlace = -1;
	fList->Load();
	if (fList->PlaceFor(game.score) < 0)
		return;
	char name[BGameKit::B_HIGH_SCORE_NAME_LENGTH * 4 + 1];
	fPlace = BestTimesCard::ListWin(fList.get(), game.score,
		game.CountDone(), name, sizeof(name));
	if (fPlace < 0)
		return;
	fList->Save();
	fName = name;
}


void
RedRocksWindow::_GameOver()
{
	_CardClosed();
	_Frame();
	if (fPlace < 0)
		return;
	_ShowHighScores();
	fScoresView->StartNameEntry(fPlace, fName);
	fPlace = -1;
}


void
RedRocksWindow::_ShowHighScores()
{
	if (fScores->IsShown())
		return;
	// The game waits behind a pause card for the way back.
	_Pause();
	fScores->Show(fList.get(), B_TRANSLATE_COMMENT("HIGH SCORES",
		"In capitals A to Z only"));
	_UpdatePlaying();
}


void
RedRocksWindow::_CloseHighScores()
{
	if (!fScores->Close())
		return;
	if (fPicture->Card() != NULL)
		fPicture->Card()->MainButton()->MakeFocus(true);
	else
		fPicture->MakeFocus(true);
	_UpdatePlaying();
}


void
RedRocksWindow::_OpenText(BookText text)
{
	_CloseHighScores();
	fSession.OpenText(text);
	_ShowCard(kNone);
	_Frame();
}
