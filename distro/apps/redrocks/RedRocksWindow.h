/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Red Rocks: the window of the game: the row with the score, the picture,
 * and the glyph buttons under it. The time, the cards and the end of a game
 * are in WindowPlay.cpp, the menu and the full screen in WindowMenu.cpp.
 */
#ifndef RED_ROCKS_WINDOW_H
#define RED_ROCKS_WINDOW_H


#include <Window.h>

#include "ControllerInput.h"
#include "Game.h"
#include "SavedGames.h"
#include "SoundOutput.h"


class BCardLayout;
class BGroupLayout;
class BMenu;
class BMessageRunner;
class BestTimesCard;
class GameView;
class StatusView;

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


// To be_app: choose another folder.
static const uint32 kMsgOtherFolder = 'toth';

static const float kWindowInset = 14;
static const float kWindowSpacing = 8;


class RedRocksWindow : public BWindow {
public:
								// The files are the window's from now on.
								RedRocksWindow(RedRocks::GameData* data);
	virtual						~RedRocksWindow();

			// Saves everything; the window is closed after this.
			void				Finish();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);

private:
			enum CardKind {
				kNoCard,
				kTitleCard,
				kPauseCard,
				kStatueCard,
				kShipCard,
				kEndCard
			};

			enum {
				kMsgNewGame		= 'tnew',
				kMsgContinue	= 'tcon',
				kMsgGiveUp		= 'tgiv',
				kMsgEndSeen		= 'tend',
				kMsgHighScores	= 'thsc',
				kMsgScoresFaded	= 'thsf',
				kMsgMore		= 'tmor',
				kMsgFullScreen	= 'tful',
				kMsgSound		= 'tsnd',
				kMsgSaveGame	= 'tsav',
					// "slot": int32
				kMsgOpenGame	= 'topn',
					// "slot": int32
				kMsgAnswer		= 'tans',
					// "which", and "then": the message to go on with
				kMsgFrame		= 'tfrm',
				kMsgPoll		= 'tpol'
			};

			// RedRocksWindow.cpp
			void				_BuildLayout();
			void				_PlaceWindow();
			void				_MakeRoomForPicture();
			void				_SaveSettings();

			// WindowMenu.cpp
			void				_ShowMoreMenu();
			BMenu*				_MakeSlotMenu(const char* label, uint32 what);
			void				_ToggleFullScreen();
			void				_Ask(const char* text, const char* button,
									const BMessage& then);
			bool				_HasGame() const;
				// one that a new game would end

			// WindowPlay.cpp
			bool				_Runs() const;
			void				_UpdateRunner();
			void				_Frame();
			void				_StepGame(uint32 held, uint32 pressed);
			void				_HandleEvent(RedRocks::GameEvent event);
			void				_StartGame(const RedRocks::Progress& progress);
			void				_ShowTitle();
			void				_Pause();
			void				_ShowCard(CardKind kind);
			void				_Continue();
			void				_ShowEndCard();
			void				_EndSeen();
			void				_KeepCurrentGame();
			void				_ListScoreQuietly();
			void				_ShowScores();
			void				_CloseScores();
			int32				_ListScore(char* name, size_t size);
			void				_PollController();
			void				_UpdateStatus();

								RedRocksWindow(const RedRocksWindow&);
			RedRocksWindow&	operator=(const RedRocksWindow&);

			RedRocks::GameData* fData;
			SoundOutput			fSound;
			RedRocks::Game		fGame;
			SavedGames			fSaves;
			ControllerInput		fController;

			GameView*			fView;
			StatusView*			fStatus;
			BGameKit::BHighScoreView* fScoresView;
			BCardLayout*		fCards;
			BestTimesCard*		fScores;
			BGameKit::BHighScoreList* fList;
			BView*				fButtons[3];
			BView*				fButtonRow;

			BMessageRunner*		fRunner;
			bigtime_t			fLastTime;
			bigtime_t			fTimeLeft;
				// not enough for a step yet
			uint32				fPadHeld;
			uint32				fPadPressed;

			CardKind			fCard;
			bool				fEnded;
				// the game is over and not on the title yet
			bool				fWon;
			bool				fListed;
			bool				fPlaced;
				// a size was saved, or the first one is set
			bool				fFullScreen;
			BRect				fFrame;
				// before the full screen
			bool				fFinished;
};


#endif	// RED_ROCKS_WINDOW_H
