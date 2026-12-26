/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Lights Off: the game around the field, the levels, the
 * settings and the game controller.
 */
#ifndef LIGHTS_OFF_WINDOW_H
#define LIGHTS_OFF_WINDOW_H


#include <Window.h>

#include <ControllerInput.h>
#include <GameSounds.h>

#include "LightGame.h"
#include "LightsView.h"


class BCardLayout;
class BMenu;
class BMenuField;
class BMessageRunner;
class LevelsView;
class TopView;

namespace BAppearanceKit {
	class BToolButton;
}


class LightsOffWindow : public BWindow, private LightsListener {
public:
								LightsOffWindow();
	virtual						~LightsOffWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);
	virtual	void				MessageReceived(BMessage* message);

private:
	// A set is a pack (0 to kPackCount - 1), or after those the random
	// puzzles of each side.
	enum {
		kSideCount = LightGame::kMaxSide - LightGame::kMinSide + 1,
		kSetCount = Puzzles::kPackCount + kSideCount,
		kButtonCount = 5
	};

								LightsOffWindow(const LightsOffWindow&);
			LightsOffWindow&	operator=(const LightsOffWindow&);

	virtual	void				LightPressed(int32 index);
	virtual	void				CardChosen();
	virtual	void				GoThroughMoves(MoveStep step);

	static	bool				_IsPack(int32 set)
									{ return set < Puzzles::kPackCount; }
	static	int32				_SideOf(int32 set);
	static	int32				_LevelsOf(int32 set);
	static	BString				_NameOf(int32 set);
			// The most moves of the level, or 0 for as many as you like.
			int32				_Limit() const;
			int32				_Fewest() const;
			// The level where a set goes on.
			int32				_LastLevel(int32 set) const;

			void				_StartLevel(int32 set, int32 level);
			void				_AfterChange();
			void				_Solved();
			void				_UpdateTop();
			void				_UpdateButtons();

			void				_ShowLevels(bool show);
			void				_BrowseLevels(int32 set);
			void				_FillSets(BMenu* menu, uint32 what,
									int32 marked) const;
			void				_ShowMoreMenu();
			void				_ShowHelp();
			void				_PollController();

			bool				_LoadSettings();
			bool				_RestoreGame(const BMessage& settings);
			void				_SaveSettings();
			void				_SaveSoon();

			LightGame			fGame;
			int32				fSet;
			int32				fLevel;
			// the highest level that is open, and whether the last one of
			// the pack was solved
			int32				fReached[Puzzles::kPackCount];
			bool				fFinished[Puzzles::kPackCount];
			int32				fRandomLevel[kSideCount];
			bool				fSolved;
			bool				fWon;
				// solved, and not in too many moves

			TopView*			fTop;
			LightsView*			fField;
			BCardLayout*		fCards;
			BView*				fLevelsCard;
			BMenuField*			fSetField;
			LevelsView*			fLevels;
			int32				fBrowsed;
			bool				fLevelsShown;
			BAppearanceKit::BToolButton* fButtons[kButtonCount];

			GameSounds			fSounds;
			ControllerInput		fController;
			bool				fActive;
			bool				fClosing;
			BMessageRunner*		fSaveRunner;
			BMessageRunner*		fFadeRunner;
};


#endif	// LIGHTS_OFF_WINDOW_H
