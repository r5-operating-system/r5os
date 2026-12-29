/*
 * Copyright 2007-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work. R5's window has Doubles' look: the clock
 * at the top right, the glass board, the number bar and the glyph row,
 * with Haiku's menus under the more button (docs/design/SUDOKU.md).
 */
#ifndef SUDOKU_WINDOW_H
#define SUDOKU_WINDOW_H


#include <Window.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "ControllerInput.h"
// SPDX-SnippetEnd


class BFile;
class BFilePanel;
class BMenu;
class BMenuItem;
class GenerateSudoku;
class ProgressWindow;
class SudokuView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class BCardLayout;
class BMessageRunner;
class BPopUpMenu;
class ScoreView;

namespace BAppearanceKit {
	class BToolButton;
}

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}
// SPDX-SnippetEnd


class SudokuWindow : public BWindow {
public:
								SudokuWindow();
	virtual						~SudokuWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void				Show();
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);
// SPDX-SnippetEnd

private:
			status_t			_OpenSettings(BFile& file, uint32 mode);
			status_t			_LoadSettings(BMessage& settings);
			status_t			_SaveSettings();

			void				_ResetStoredState();
			void				_MessageDropped(BMessage *message);
			void				_Generate(int32 level);
			int32				_Level() const;
			void				_SetLevel(int32 level);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_BuildMoreMenu();
			void				_ShowMoreMenu();
			void				_UpdateUndo();

			// The clock: it runs while a game is played in the active
			// window.
			void				_StartGame(int32 rankedLevel);
			void				_UpdateClock();
			bool				_ClockShouldRun() const;
			bigtime_t			_Elapsed() const;
			void				_Solved();

			BGameKit::BHighScoreList* _List(int32 level) const;
			void				_ShowBestTimes(bool newEntry);
			void				_ListTimeQuietly();
			void				_CloseBestTimes();

			void				_PollController();
			void				_Rumble(int32 pattern, float strength);
// SPDX-SnippetEnd

private:
			BFilePanel*			fOpenPanel;
			BFilePanel*			fSavePanel;
			ProgressWindow*		fProgressWindow;
			SudokuView*			fSudokuView;
			GenerateSudoku*		fGenerator;
			BMenuItem*			fRestoreStateItem;
			BMenuItem*			fUndoItem;
			BMenuItem*			fRedoItem;
			BMenu*				fNewMenu;
			BMessage*			fStoredState;
			uint32				fExportFormat;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

			ScoreView*			fClockView;
			BGameKit::BHighScoreView* fBestTimesView;
			BCardLayout*		fCards;
			BAppearanceKit::BToolButton* fUndoButton;
			BAppearanceKit::BToolButton* fNotesButton;
			BAppearanceKit::BToolButton* fMoreButton;
			BView*				fGlyphButtons[6];
			BPopUpMenu*			fMoreMenu;
			BMenuItem*			fMarkInvalidItem;
			BMenuItem*			fMarkValidHintsItem;
			BGameKit::BHighScoreList* fLists[3];
				// easy, advanced, hard

			bigtime_t			fElapsed;
			bigtime_t			fRunningSince;
			BMessageRunner*		fClockRunner;
			BMessageRunner*		fDelayRunner;
			int32				fRankedLevel;
				// the level of a generated game, -1 for any other
			bool				fHelped;
			bool				fSolved;
			bool				fGenerating;
			bool				fActive;
			bool				fMinimized;
			bool				fBestTimesShown;
			bool				fTimeListed;
			bool				fListPending;
				// solved; the best times open after kSolvedPause
				// this game's time went on its list; an undo and a second
				// solve do not add it again
			bool				fClosing;
			int64				fNewTime;

			ControllerInput		fController;
			bool				fControllerPlaced;
// SPDX-SnippetEnd
};

#endif	// SUDOKU_WINDOW_H
