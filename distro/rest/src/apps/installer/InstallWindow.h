/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The R5 installer window (docs/design/INSTALLER.md, step 1): the screens
 * of the mockup (docs/design/installer-mockup) in one panel, 800 by 580 at
 * a 12 point font. It replaces Haiku's InstallerWindow; WorkerThread,
 * CopyEngine, UnzipEngine and ProgressReporter stay.
 */
#ifndef INSTALL_WINDOW_H
#define INSTALL_WINDOW_H


#include <Message.h>
#include <String.h>
#include <Window.h>

#include "DiskList.h"
#include "SystemChecks.h"


class BButton;
class BMessageRunner;
class BCardLayout;
class BCheckBox;
class BStatusBar;
class BStringView;
class BTextView;
class BView;
class AccountPage;
class InstallHeader;
class InstallLink;
class InstallText;
class InstallPulse;
class InstallStepLine;
class LocationPage;
class WorkerThread;

// The application asks the window to build itself again in a new language
// (step 2: a language from the pill).
enum {
	R5_INSTALL_REBUILD = 'r5RB'
};


namespace BAppearanceKit {
	class BAccentButton;
	class BChoiceCard;
	class BNote;
}


class InstallWindow : public BWindow {
public:
								InstallWindow(const BMessage* state = NULL);
	virtual						~InstallWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

			// The computer is restarting or shutting down.
	static	bool				ShuttingDown();

private:
			enum screen {
				kScreenHow = 0,
				kScreenDisk,
				kScreenPartition,
				kScreenLocation,
				kScreenAccount,
				kScreenOverview,
				kScreenInstalling,
				kScreenFailed,
				kScreenDone,
				kScreenBefore,
				kScreenCount
			};

			BView*				_BuildHow();
			BView*				_BuildDisk();
			BView*				_BuildPartition();
			BView*				_BuildOverview();
			BView*				_BuildInstalling();
			BView*				_BuildFailed();
			BView*				_BuildDone();
			BView*				_BuildBefore();

			void				_Show(int32 screen);
			void				_UpdateFooter();
			void				_Next();
			void				_Back();

			void				_ScanDisks();
			void				_DisksChanged();
			void				_CheckSystems();
			void				_UpdateNextToCard();
			void				_FillDiskCards();
			void				_FillPartitionCards();
			InstallDisk*		_ChosenDisk() const;
			InstallPartition*	_ChosenPartition() const;
			void				_UpdateNextButton();
			void				_ClearBackupTick();

			void				_FillOverview();
			BString				_SettingsLine() const;
			bool				_OtherProgramsOpen() const;
	static	bool				_HasShownWindow(team_id team);
			void				_AskToErase();
			bool				_AddTarget(BMessage& message);
			void				_StartInstall(const BMessage* confirmed);
			void				_AskToStop();
			void				_SetCancelSemaphore(sem_id id,
									bool alreadyLocked = false);
			void				_InstallStopped(BMessage* message);
			void				_FillFailure();
			void				_InstallFinished(const BMessage* message);
			void				_UpdateCountdown();

			void				_ShowProgress(off_t done, off_t total,
									bigtime_t elapsed, int32 part,
									int32 parts);
			void				_LaunchDriveSetup();
			void				_SetDriveSetupRunning(bool running);
			void				_CloseEraseAlert();
			void				_SaveLog(const char* folder);
			void				_ChooseLogFolder();
			void				_Restart();

			// Step 2: full screen and Deskbar's installer pill.
			void				_SaveState(BMessage& state) const;
			void				_RestoreState(const BMessage& state);
			void				_KeymapChanged();
			void				_Rebuild();
			void				_TellDeskbar();
			void				_AskToTryR5();
			void				_TestInstall();
	static	BString				_PreferredLanguage();

private:
			InstallHeader*		fHeader;
			InstallStepLine*	fSteps;
			BCardLayout*		fScreens;
			int32				fScreen;

			// How
			BAppearanceKit::BChoiceCard* fNextToCard;
			BAppearanceKit::BChoiceCard* fEraseCard;
			BAppearanceKit::BChoiceCard* fMyselfCard;

			// Disk and partition
			BView*				fDiskGrid;
			InstallText*		fDiskNote;
			BStringView*		fPartitionDisk;
			BView*				fPartitionGrid;
			BButton*			fDriveSetupButton;

			AccountPage*		fAccountPage;
			LocationPage*		fLocationPage;

			// Overview
			// "Check and install": How, Disk, Account, Location, Keyboard
			// and Settings with a Change button for the first five.
			BStringView*		fOverviewValue[6];
			InstallLink*		fOverviewChange[5];
			BCheckBox*			fBackupTick;
			BStringView*		fOpenPrograms;
			// Next to Windows: have the BitLocker recovery key ready.
			BAppearanceKit::BNote* fBitLockerNote;

			// Installing, failed, done
			InstallPulse*		fPulse;
			BStatusBar*			fProgress;
			BAppearanceKit::BNote* fFailureNote;
			BStringView*		fFailureDetail;
			BStringView*		fDoneText;
			BStringView*		fDoneStartMenu;
			// Next to Windows without a firmware entry: the one command to
			// type in Windows (_InstallFinished()).
			BAppearanceKit::BNote* fDoneCommand;
			// Done: the seconds until the restart, one message a second.
			BMessageRunner*		fCountdownRunner;
			int32				fCountdown;

			// Footer
			BButton*			fBackButton;
			BButton*			fSaveLogButton;
			BButton*			fCancelButton;
			BButton*			fRestartButton;
			BButton*			fStopButton;
			BAppearanceKit::BAccentButton* fNextButton;

			DiskList			fDisks;
			partition_id		fChosenDisk;
			partition_id		fChosenPartition;
			off_t				fChosenOffset;
			int32				fMode;
			// "Install next to Windows" was chosen: fMode is
			// R5_INSTALL_PARTITION, and only free space on a disk with
			// Windows can be chosen (owner, 14 Dec 2026).
			bool				fNextToWindows;
			SystemChecks		fSystemChecks;

			WorkerThread*		fWorker;
			sem_id				fCancelSemaphore;
			bool				fInstalling;
			bool				fDriveSetupRunning;
			bool				fChoseOther;
				// the person clicked another card than "Install next to
				// Windows": it is not chosen for them any more
			bool				fDone;
			// Something on a disk was written (a stopped or failed
			// installation that had begun, or a finished one).
			bool				fDiskChanged;
			// What the worker said when it stopped: the "R5 couldn't be
			// installed" screen is written from it, also again in another
			// language.
			BMessage			fFailure;
			// The language the window was built in.
			BString				fLanguage;
};


#endif	// INSTALL_WINDOW_H
