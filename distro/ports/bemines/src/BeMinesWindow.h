/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of BeMines: the frame of R5's own games (Patience, Sudoku,
 * Doubles) around the field.
 */
#ifndef BEMINES_WINDOW_H
#define BEMINES_WINDOW_H


#include <Window.h>

#include <ControllerInput.h>
#include <GameClock.h>
#include <GameSounds.h>

#include "Achievements.h"
#include "FieldView.h"
#include "MineGame.h"
#include "TileSet.h"


class BCardLayout;
class BestTimesCard;
class BMessageRunner;
class FaceButton;
class MinesView;
class ScoreView;

namespace BAppearanceKit {
	class BToolButton;
}

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


class BeMinesWindow : public BWindow, private FieldListener {
public:
								BeMinesWindow(bool cheat);
	virtual						~BeMinesWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);

private:
	// FieldListener
	virtual	void				FieldOpen(int32 x, int32 y);
	virtual	void				FieldMark(int32 x, int32 y);
	virtual	void				FieldOpenAround(int32 x, int32 y);
	virtual	void				FieldSonar(int32 x, int32 y);
	virtual	void				FieldNewGame();
	virtual	void				FieldResume();
	virtual	void				FieldHeld(bool held);

			void				_NewGame();
			void				_StartGame();
				// the field of the level, without the rest of the window
			void				_SetLevel(int32 level);
			void				_AfterChange();
			void				_Won();
			void				_Lost();
			void				_SetByHand(bool paused);

			BGameKit::BHighScoreList* _List() const;
				// NULL for a field of the person's own size
			int32				_ListWin(char* name, size_t size);
			void				_ListWinQuietly();
			void				_ShowBestTimes(bool newEntry);
			void				_CloseBestTimes();

			void				_UpdateRunning();
				// the clock and the pause of the field
			void				_UpdateTop();
			void				_UpdateFace(bool held = false);

			BSize				_Chrome();
				// what the window has around the field
			float				_LargestSide();
			void				_FitWindow(float side);
			void				_MaxField(int32& width, int32& height);

			void				_UseTiles(const char* key);
			void				_ShowMoreMenu();
			void				_PollController();

			bool				_LoadSettings();
				// true when a saved window place was used
			void				_TakeOldBestTimes(const BMessage& settings);
			void				_SaveSettings();
			void				_SaveSoon();

			MineGame			fGame;
			int32				fLevel;
			int32				fCustom[3];
				// width, height, mines
			const bool			fCheat;
			bool				fListed;
			bool				fNewGameAfterList;
			bool				fPausedByHand;
			bool				fActive;
			bool				fMinimized;
			bool				fClosing;
			int64				fNewTime;
			float				fWantedSide;
			float				fGivenSide;
				// a tile when the window was last fitted to a level: when
				// it is another now, the person changed the size
			GameClock			fClock;
			Achievements		fAchievements;
			GameSounds			fSounds;
			TileSet				fTiles;

			MinesView*			fMinesView;
			FaceButton*			fFace;
			ScoreView*			fScoreView;
			float				fTopWidth;
			FieldView*			fField;
			BGameKit::BHighScoreView* fBestTimesView;
			BCardLayout*		fCards;
			BestTimesCard*		fBestTimes;
			BAppearanceKit::BToolButton* fButtons[4];
				// flag, new game, best times, more

			BGameKit::BHighScoreList* fLists[kLevelCustom];
			BMessageRunner*		fSaveRunner;
			BMessageRunner*		fListRunner;

			ControllerInput		fController;
};


#endif	// BEMINES_WINDOW_H
