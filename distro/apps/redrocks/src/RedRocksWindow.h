/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Red Rocks: the frame of R5's own games around the picture.
 */
#ifndef REDROCKS_WINDOW_H
#define REDROCKS_WINDOW_H


#include <Window.h>

#include <memory>

#include <ControllerInput.h>

#include "GameSound.h"
#include "Session.h"
#include "Settings.h"


class BCardLayout;
class BestTimesCard;
class PictureView;
class StatusView;

namespace BAppearanceKit {
	class BToolButton;
}

namespace BGameKit {
	class BHighScoreList;
	class BHighScoreView;
}


// To the application: ask for the folder again. The window is closing.
static const uint32 kMsgOtherFiles = 'rrof';


class RedRocksWindow : public BWindow {
public:
								RedRocksWindow(
									std::unique_ptr<GameData> data,
									const Settings& settings);
	virtual						~RedRocksWindow();

	virtual	void				Show();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				WindowActivated(bool active);
	virtual	void				Minimize(bool minimize);
	virtual	void				MenusBeginning();

private:
	// The cards of the window; those of the game are the first.
	enum ShownCard {
		kNone = 0,
		kStart,
		kPause,
		kNewGame,
			// start again?
		kGame
			// what the session asks for
	};

			void				_BuildLayout();
			void				_Tick();
			void				_Frame();
			void				_ReadController(Input& input, bool& key);

			void				_ShowCard(ShownCard card);
			void				_ShowGameCard();
			void				_CardClosed();
			void				_PressCard(bool other);
			void				_Pause();
			void				_UpdatePlaying();

			void				_AskNewGame();
			void				_NewGame();
			void				_Continue(const Progress& game);
			void				_ListScore();
			void				_GameOver();
			void				_ShowHighScores();
			void				_CloseHighScores();
			void				_OpenText(BookText text);

			void				_ShowMoreMenu();
			void				_SetFullScreen(bool full);
			void				_FitWindow();

			void				_KeepGame();
				// the game that goes on, into the settings
			void				_Save();

	static	status_t			_PaceEntry(void* self);
			void				_Pace();

			std::unique_ptr<GameData> fData;
			Settings			fSettings;
			Session				fSession;
			GameSound			fSound;

			StatusView*			fStatus;
			PictureView*		fPicture;
			BGameKit::BHighScoreView* fScoresView;
			BCardLayout*		fCards;
			BestTimesCard*		fScores;
			BAppearanceKit::BToolButton* fButtons[3];
				// new game, high scores, more
			std::unique_ptr<BGameKit::BHighScoreList> fList;

			ControllerInput		fController;
			uint32				fPressed;
				// buttons since the last update
			uint32				fIgnored;
				// buttons held since a card was there
			int32				fPlace;
				// of the last game in the high scores, -1 for none
			BString				fName;
			ShownCard			fShown;
			bool				fActive;
			bool				fMinimized;
			bool				fClosing;
			bool				fFullScreen;
			BRect				fWindowedFrame;

			thread_id			fPacer;
			int32				fPacing;
				// atomic
			int32				fPending;
				// atomic: an update that was sent and not done
};


#endif	// REDROCKS_WINDOW_H
