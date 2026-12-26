/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window that the games share: the numbers at the top, the field, the
 * buttons under it, the best results, the help, the settings and the game
 * controller. A game adds its rules.
 */
#ifndef GAME_WINDOW_H
#define GAME_WINDOW_H


#include <Message.h>
#include <String.h>
#include <Window.h>

#include <map>
#include <vector>

#include <HighScoreList.h>
#include <HighScoreView.h>

#include <BestTimesCard.h>
#include <ControllerInput.h>
#include <GameClock.h>

#include "GameField.h"
#include "HelpWindow.h"


class BCardLayout;
class BMenu;
class BMessageRunner;
class TopView;

namespace BAppearanceKit {
	class BToolButton;
}


class GameWindow : public BWindow, protected FieldListener {
public:
								// `settingsName` is the file in the
								// person's settings. The window owns the
								// field.
								GameWindow(const char* title,
									const char* settingsName,
									GameField* field);
	virtual						~GameWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);
	virtual	void				MessageReceived(BMessage* message);

protected:
	enum GameButton {
		kButtonUndo = 0,
		kButtonRedo,
		kButtonRestart,
		kButtonNew,
		kButtonCheck,
			// the game's own (ButtonPressed())
		kButtonSizes,
		kButtonScores,
		kButtonMore,
		kButtonCount
	};

			// The game's constructor calls these, and Begin() last.
			void				AddSize(const char* name,
									const char* variant);
								// `variant` is its list of best results
			void				AddButton(GameButton button, int32 glyph,
									const char* tip);
			void				AddTextButton(GameButton button,
									const char* label, const char* tip);
			void				SetDefaultSize(int32 size) { fSize = size; }
			void				UseScores(
									BGameKit::high_score_order order,
									bool times, const char* title,
									const char* scoreHead,
									const char* detailHead = NULL);
								// The title and the heads stand in pixels:
								// capitals A to Z only.
			void				UseClock() { fHasClock = true; }
			// "Start again" in the menu: back to the first move.
			void				UseRestart() { fHasRestart = true; }
			// Lays out the window, reads the settings and starts a game.
			void				Begin();

			// The game's part.
	virtual	void				NewGame() = 0;
	virtual	bool				StepMoves(MoveStep step);
			// Calls EndGame() when the game is over.
	virtual	void				CheckGame();
			// kMsgFieldEvents
	virtual	void				FieldEvents(uint32 events);
			// The name of the list of best results.
	virtual	BString				Variant() const;
			// The same on the list itself, in capitals A to Z
	virtual	BString				ScoresName() const;
	virtual	void				ButtonPressed();
			// The texts at the top and the buttons, after any change.
	virtual	void				Update() = 0;
	virtual	bool				LoadGame(const BMessage& game);
	virtual	void				SaveGame(BMessage& game);
	virtual	void				LoadChoices(const BMessage& game);
			// before the first game
	virtual	void				SaveChoices(BMessage& game);
	virtual	void				AddToMenu(BMenu* menu);
	virtual	void				ShowHelp() = 0;
			// The window became the active one, or no longer is.
	virtual	void				Activated(bool active);
			// One read of the controller. `direction` is kStickLeft and so
			// on, or -1.
	virtual	void				HandleController(uint32 pressed,
									int32 direction);

	virtual	void				FieldChanged();
	virtual	void				CardChosen();
	virtual	void				GoThroughMoves(MoveStep step);

			void				SetTop(const char* left,
									const char* leftNote, const char* right,
									const char* rightNote);
			void				EnableButton(GameButton button,
									bool enabled);
			GameField*			Field() const { return fField; }
			int32				Size() const { return fSize; }
			BString				SizeName() const;
			// The game is over: the card, with the result on the list of
			// this size when `score` is above 0.
			void				EndGame(const char* title, const char* text,
									const char* action, bool won,
									int64 score = 0, int64 detail = 0);
			bool				IsEnded() const { return fEnded; }
			void				StartNewGame();
			void				SaveSoon();
			bool				IsActiveGame() const { return fActive; }
			// The best score of this size, or 0.
			int64				BestScore() const;
			BString				ClockText() const;
			GameClock&			Clock() { return fClock; }
			ControllerInput&	Controller() { return fController; }
			void				Rumble(BGameKit::rumble_pattern pattern,
									float strength = 1);
			void				ShowHelpTexts(const HelpText* texts,
									size_t count);
	static	bool				IsDown(uint32 pressed, int32 button)
									{ return (pressed & (1u << button))
										!= 0; }

private:
	struct GameSize {
		BString			name;
		BString			variant;
	};

								GameWindow(const GameWindow&);
			GameWindow&			operator=(const GameWindow&);

			BGameKit::BHighScoreList* _List() const;
			void				_LoadSettings();
			void				_SaveSettings();
			void				_ChooseSize(int32 size);
			void				_FillSizes(BMenu* menu) const;
			void				_ShowSizes();
			void				_ShowMore();
			void				_OpenUnder(BMenu* menu, GameButton button);
			void				_ShowScores();
			void				_CloseScores();
			void				_UpdateClock();
			void				_PollController();

			BString				fSettingsName;
			GameField*			fField;
			TopView*			fTop;
			BCardLayout*		fCards;
			BAppearanceKit::BToolButton* fButtons[kButtonCount];
			std::vector<GameButton> fButtonOrder;
			std::vector<GameSize> fSizes;
	mutable	std::map<BString, BGameKit::BHighScoreList*> fLists;
			int32				fSize;

			bool				fHasScores;
			BGameKit::high_score_order fOrder;
			BGameKit::BHighScoreView* fScoreView;
			BString				fScoreTitle;
			BestTimesCard*		fScoreCard;
			int32				fNewPlace;
				// of the last game on the list, until its name is typed
			BString				fNewName;

			bool				fHasRestart;
			bool				fHasClock;
			GameClock			fClock;
			ControllerInput		fController;
			bool				fActive;
			bool				fMinimized;
			bool				fEnded;
			bool				fWon;
			bool				fPlaced;
			bool				fClosing;
			BMessageRunner*		fSaveRunner;
};


#endif	// GAME_WINDOW_H
