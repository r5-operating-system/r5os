/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Memory: the window. The clock with the best time and the moves at the
 * top right, the glass board, and the row of glyph buttons under it, on
 * the window's glass (docs/design/PAIRS.md, "Look"). It keeps the game,
 * the best times and the chosen size, and reads the game controller.
 */
#ifndef MEMORY_WINDOW_H
#define MEMORY_WINDOW_H


#include <Window.h>

#include "ControllerInput.h"
#include "GameClock.h"
#include "MemoryPlay.h"
#include "MemoryView.h"


class BCardLayout;
class BMessageRunner;
class BestTimesCard;
class MemoryIcons;
class ScoreView;

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


class MemoryWindow : public BWindow, private MemoryBoardListener {
public:
								MemoryWindow(const MemoryIcons* icons);
	virtual						~MemoryWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);

private:
	// MemoryBoardListener
	virtual	void				BoardChoose(int32 card);

			void				_NewGame();
			void				_Won(int32 lastCard);
			void				_CloseMiss(uint32 moves);
			void				_AskSize(uint32 side);

			BGameKit::BHighScoreList* _List(uint32 side) const;
			void				_ShowBestTimes();
			int32				_ListWin(char* name, size_t size);
			void				_ListWinQuietly();
			void				_CloseBestTimes();

			bool				_ClockShouldRun() const;
			void				_UpdateClock();

			bool				_LoadSettings();
				// true when a saved window place was used
			void				_SaveSettings();

			void				_PollController();
			void				_Rumble(int32 pattern, float strength);

			void				_ShowMoreMenu();

								MemoryWindow(const MemoryWindow&);
			MemoryWindow&		operator=(const MemoryWindow&);

			const MemoryIcons*	fIcons;
			MemoryPlay::Game	fGame;
			uint32				fSide;
				// the size of the next game
			bool				fStarted;
				// the first card was turned: the clock runs
			bool				fWon;
			bool				fListed;
				// this game reached the list
			bool				fNewGameAfterList;
			bool				fClosing;
			bool				fActive;
			bool				fMinimized;
			int64				fNewTime;

			GameClock			fClock;

			ScoreView*			fScoreView;
			MemoryView*			fBoard;
			BGameKit::BHighScoreView* fBestTimesView;
			BCardLayout*		fCards;
			BestTimesCard*		fBestTimes;
			BView*				fGlyphButtons[3];

			BGameKit::BHighScoreList* fLists[3];
				// 4 x 4, 6 x 6, 8 x 8

			BMessageRunner*		fWonRunner;
				// the best times after the party of a won game
			BMessageRunner*		fMissRunner;

			ControllerInput		fController;
};


#endif	// MEMORY_WINDOW_H
