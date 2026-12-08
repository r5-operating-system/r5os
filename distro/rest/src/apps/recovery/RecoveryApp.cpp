/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Recovery, the program the recovery partition starts instead of Sign in
 * (docs/design/INSTALLER.md, section 16). It runs as root on a read-only
 * system, next to Deskbar's recovery pill (Terminal, DriveSetup, Wi-Fi,
 * language, keyboard, Restart).
 */


#include <unistd.h>

#include <Application.h>
#include <Entry.h>
#include <File.h>
#include <Message.h>
#include <Path.h>

#include <R5Admin.h>
#include <R5InstallerDeskbar.h>

#include "InstallViews.h"
#include "LanguageKeymap.h"
#include "RecoveryVolumes.h"
#include "RecoveryWindow.h"


class RecoveryApp : public BApplication {
public:
								RecoveryApp();

	virtual	void				ReadyToRun();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_UseVolumeLanguage();

			MainVolume			fVolume;
			InstallBackdrop*	fBackdrop;
			RecoveryWindow*		fWindow;
};


RecoveryApp::RecoveryApp()
	:
	BApplication(R5_RECOVERY_SIGNATURE),
	fBackdrop(NULL),
	fWindow(NULL)
{
}


void
RecoveryApp::ReadyToRun()
{
	fVolume.FindAndMount();
	_UseVolumeLanguage();

	if (install_full_screen()) {
		fBackdrop = new InstallBackdrop(recovery_backdrop_view);
		fBackdrop->Show();
	}
	fWindow = new RecoveryWindow(fVolume);
}


void
RecoveryApp::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case R5_RECOVERY_RESTART:
			// From the pill (R5InstallerDeskbar.h): the window knows
			// whether it is erasing.
			if (fWindow != NULL)
				fWindow->PostMessage(message);
			break;
		case R5_INSTALLER_PILL_SHOWN:
			// The pill took the activation when its window showed; the
			// window takes it back, with the focus in the password field,
			// as the welcome screen does (W6).
			if (fWindow != NULL)
				fWindow->Activate();
			break;
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


/*!	The language and keymap of the R5 on this disk, so recovery speaks the
	person's language and types as their keyboard does (owner, 8 Dec 2026);
	the pill changes both afterwards. Before the window is built, so its
	texts come in that language.
*/
void
RecoveryApp::_UseVolumeLanguage()
{
	if (fVolume.InitCheck() != B_OK)
		return;

	BPath settings(fVolume.Path());
	settings.Append("home/config/settings");

	BPath keymapPath(settings);
	keymapPath.Append("Key_map");
	entry_ref ref;
	if (get_ref_for_path(keymapPath.Path(), &ref) == B_OK
		&& BEntry(&ref).Exists()) {
		BPrivate::UseKeymap(ref);
	}

	// The language last: its B_LOCALE_CHANGED makes the pill draw its
	// language and keyboard items again, so both show the disk's.
	BPath localePath(settings);
	localePath.Append("Locale settings");
	BFile file(localePath.Path(), B_READ_ONLY);
	BMessage locale;
	const char* language;
	if (file.InitCheck() == B_OK && locale.Unflatten(&file) == B_OK
		&& locale.FindString("language", &language) == B_OK) {
		BPrivate::SetPreferredLanguage(language);
	}
}


int
main()
{
	// Only on the recovery partition, and only as root: it mounts the
	// R5 volume and reads everyone's files.
	if (!r5_is_recovery_system() || geteuid() != 0)
		return 1;

	RecoveryApp app;
	app.Run();
	return 0;
}
