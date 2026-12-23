/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The recovery app's window (docs/design/INSTALLER.md, section 16; mockup
 * screens r1 to r6): the installer's panel with "RECOVERY MODE" over the
 * title, an administrator's sign-in first, then Roll back updates, Restore
 * R5 Operating System and Copy files. "Forgot your password?" erases
 * everything and installs R5 again.
 */
#ifndef RECOVERY_WINDOW_H
#define RECOVERY_WINDOW_H


#include <Window.h>

#include "RecoveryActions.h"
#include "CopyTargets.h"
#include "RecoveryVolumes.h"


class BButton;
class BCardLayout;
class BCheckBox;
class BGridView;
class BGroupLayout;
class BLayoutItem;
class BMenuField;
class BStatusBar;
class BStringView;
class InstallHeader;
class InstallLabel;
class InstallLink;
class InstallPulse;
class InstallText;
class WorkerThread;

namespace BAppearanceKit {
	class BAccentButton;
	class BChoiceCard;
	class BIconView;
	class BNote;
	class BPasswordControl;
}


// The dark backdrop with the orange recovery mark in the top left corner
// (mockup .recbg), one view per screen. The installer's InstallBackdrop
// shows it: a desktop window, behind the panel also after a click on it.
BView* recovery_backdrop_view(BRect frame);


class RecoveryWindow : public BWindow {
public:
								RecoveryWindow(MainVolume& volume);
	virtual						~RecoveryWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			BView*				_BuildSignIn();
			BView*				_BuildHome();
			BView*				_BuildRollBack();
			BView*				_BuildRestore();
			BView*				_BuildCopy();
			BView*				_BuildWorking();
			BView*				_BuildDone();

			void				_Show(int32 page);
			void				_Next();
			void				_Back();

			void				_FillAdministrators();
			void				_SignIn();
			void				_SignedIn(const BMessage* message);
			void				_AskToErase();

			void				_FillStates();
			void				_FillTargets();
			void				_FillHomes();
			void				_UpdateCopyButton();
			void				_HomeSize(const BMessage* message);
			bool				_IsAdministratorHome(
									const HomeOwner* owner) const;

			void				_RollBack();
			void				_Restore();
			void				_Copy();
			void				_Erase();
			void				_Progress(const BMessage* message);
			void				_Finished(const char* title,
									const char* cardTitle,
									const char* text, bool restart,
									bool failed = false);
			void				_Failed(status_t status);
			bool				_FailureChangedNothing(status_t status) const;
			void				_Restart(bool reboot = true);

			BAppearanceKit::BChoiceCard* _ChosenCard(BView* parent) const;

private:
			MainVolume&			fVolume;
			BString				fSignedInName;
			PackageStateList	fStates;
			CopyTargetList		fTargets;
			HomeOwnerList		fHomes;

			InstallHeader*		fHeader;
			BCardLayout*		fPages;
			int32				fPage;
			int32				fAction;
			bool				fBusy;
			// Erase runs in the installer's worker, as an install does.
			WorkerThread*		fWorker;
			sem_id				fCancelSemaphore;

			BAppearanceKit::BNote* fStartedNote;
			BAppearanceKit::BNote* fVolumeNote;
			BMenuField*			fAdminField;
			BAppearanceKit::BPasswordControl* fPassword;
			InstallLabel*		fSignInHint;
			InstallLink*		fForgotLink;

			BAppearanceKit::BChoiceCard* fRollBackCard;
			BAppearanceKit::BChoiceCard* fRestoreCard;
			BAppearanceKit::BChoiceCard* fCopyCard;
			InstallLabel*		fSignedInLabel;

			BView*				fStateCards;
			BAppearanceKit::BChoiceCard* fOwnBuildCard;
			BAppearanceKit::BChoiceCard* fNewestCard;

			BGridView*			fTargetGrid;
			InstallText*		fNoTargetLabel;
			InstallText*		fNoStatesLabel;
			BView*				fHomeList;
			InstallText*		fCopyNote;

			InstallLabel*		fWorkingTitle;
			BStatusBar*			fProgress;
			InstallPulse*		fPulse;
			BLayoutItem*		fWorkingGlue[2];
			BGroupLayout*		fWorkingLayout;
			BGroupLayout*		fButtonRow;

			BAppearanceKit::BIconView* fDoneIcon;
			InstallText*		fDoneTitle;
			InstallText*		fDoneText;
			bool				fDoneRestarts;
			bool				fSignedIn;

			BButton*			fBackButton;
			BAppearanceKit::BAccentButton* fNextButton;
};


#endif	// RECOVERY_WINDOW_H
