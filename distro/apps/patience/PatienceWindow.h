/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Patience: the window. The clock with the best time and the moves at the
 * top right, the table, and the row of glyph buttons under it, on the
 * window's glass (docs/design/PATIENCE.md, "Look"). It keeps the game, the
 * best times and the game in progress, and reads the game controller.
 */
#ifndef PATIENCE_WINDOW_H
#define PATIENCE_WINDOW_H


#include <Window.h>

#include "ControllerInput.h"
#include "Klondike.h"
#include "TableView.h"


class BCardLayout;
class BMessageRunner;
class ScoreView;

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


class PatienceWindow : public BWindow, private TableListener {
public:
								PatienceWindow();
	virtual						~PatienceWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);

private:
	// TableListener
	virtual	void				TableTurnStock();
	virtual	void				TableMove(Klondike::Pile from, int32 index,
									Klondike::Pile to);
	virtual	void				TableRefused();
	virtual	void				TableHint();
	virtual	void				TableWaveDone();

			void				_NewGame();
			void				_AfterChange();
			void				_Undo();
			void				_Redo();
			void				_Hint();
			void				_Won();
			void				_AskDrawCount(int32 count);
			void				_SetDrawCount(int32 count);

			void				_NoMoves();
			int32				_ListWin(char* name, size_t size);
			void				_ShowBestTimes(bool newEntry);
			void				_CloseBestTimes();
			BGameKit::BHighScoreList* _List() const;

			bool				_ClockShouldRun() const;
			bigtime_t			_Elapsed() const;
			void				_UpdateClock();
			void				_UpdateButtons();

			BSize				_FirstSize();
			BRect				_UsableFrame();
			bool				_LoadSettings();
				// true when a saved window place was used
			void				_SaveSettings();
			void				_SaveSoon();

			void				_PollController();
			void				_Rumble(int32 pattern, float strength);

			void				_ShowMoreMenu();

			Klondike::Game		fGame;
			bool				fStarted;
				// the first move was made: the clock runs
			bool				fWon;
			bool				fHinted;
				// a hint was used: this game stays out of the list
			bool				fListed;
				// this game reached the list
			bool				fBestTimesShown;
			bool				fNewGameAfterList;
			bool				fClosing;
			bool				fActive;
			bool				fMinimized;
			int64				fNewTime;

			bigtime_t			fElapsed;
			bigtime_t			fRunningSince;

			ScoreView*			fScoreView;
			TableView*			fTable;
			BGameKit::BHighScoreView* fBestTimesView;
			BCardLayout*		fCards;
			BView*				fGlyphButtons[5];

			BGameKit::BHighScoreList* fLists[2];
				// draw one, draw three

			BMessageRunner*		fClockRunner;
			BMessageRunner*		fDelayRunner;
			BMessageRunner*		fSaveRunner;

			ControllerInput		fController;
};


#endif	// PATIENCE_WINDOW_H
