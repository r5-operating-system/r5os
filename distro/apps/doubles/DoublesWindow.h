/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Doubles: the window. The score at the top right, the board, and the row
 * of glyph buttons under it, on the window's glass (docs/design/
 * DOUBLES.md, "Look"). It keeps the game, the best scores and the game in
 * progress, and reads the game controller.
 */
#ifndef DOUBLES_WINDOW_H
#define DOUBLES_WINDOW_H


#include <Window.h>

#include "Board.h"


class BCardLayout;
class BGameController;
class BMessageRunner;
class BoardView;
class ScoreView;

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
	class BRumblePlayer;
}


class DoublesWindow : public BWindow {
public:
								DoublesWindow();
	virtual						~DoublesWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);

private:
			void				_NewGame(int32 size);
			void				_Move(Direction direction, bool controller);
			void				_Undo();
			void				_GameOver();
			void				_ShowHighScores(bool newEntry);
			void				_CloseHighScores();
			void				_AskSize(int32 size);
			void				_UpdateScores();
			void				_UpdateButtons();
			BGameKit::BHighScoreList* _List(int32 size) const;
			bool				_MakesList() const;

			bool				_LoadSettings();
				// true when a saved window place was used
			void				_SaveSettings();
			void				_SaveSoon();

			void				_OpenController();
			void				_CloseController();
			void				_PollController();
			void				_Rumble(int32 pattern, float strength);

			void				_ShowMoreMenu();

			Board				fBoard;
			int64				fBest[2];
				// 4 x 4, 5 x 5
			bool				fOver;
			bool				fHighScoresShown;
			bool				fScoreListed;
				// this game's score went on the high score list
			bool				fNewGameAfterList;
			bool				fClosing;
			int32				fPendingSize;

			BoardView*			fBoardView;
			ScoreView*			fScoreView;
			BGameKit::BHighScoreView* fHighScoreView;
			BCardLayout*		fCards;
			BView*				fUndoButton;
			BView*				fMoreButton;
			BView*				fGlyphButtons[5];

			BGameKit::BHighScoreList* fLists[2];

			BMessageRunner*		fDelayRunner;
			BMessageRunner*		fSaveRunner;

			BGameController*	fController;
			BGameKit::BRumblePlayer* fRumble;
			BMessageRunner*		fPollRunner;
			uint32				fControllerButtons;
			int32				fStickDirection;
			bool				fActive;
};


#endif	// DOUBLES_WINDOW_H
