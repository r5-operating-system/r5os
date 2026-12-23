/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Recovery, the program the recovery partition starts instead of Sign in
 * (docs/design/INSTALLER.md, section 16). It runs as root on a read-only
 * system, next to Deskbar's recovery pill (Terminal, DriveSetup, Wi-Fi,
 * language, keyboard, Restart).
 */


#include <fcntl.h>
#include <new>
#include <sys/stat.h>
#include <unistd.h>

#include <Application.h>
#include <DataIO.h>
#include <Entry.h>
#include <Message.h>
#include <Path.h>
#include <String.h>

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
			int					_OpenVolumeSetting(const char* name,
									BString& relative, struct stat& st);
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


/*!	Opens root's settings file \a name on the R5 volume, which Sign in uses
	too: in root's home since the home layout of 9 Dec 2026, in /boot/home
	on an older R5. \a relative gets its path on the volume.
*/
int
RecoveryApp::_OpenVolumeSetting(const char* name, BString& relative,
	struct stat& st)
{
	static const char* const kFolders[] = {
		"system/var/root/config/settings",
		"home/config/settings"
	};
	for (size_t i = 0; i < sizeof(kFolders) / sizeof(kFolders[0]); i++) {
		relative.SetToFormat("%s/%s", kFolders[i], name);
		int fd = recovery_open(fVolume.Path(), relative.String(), O_RDONLY,
			&st);
		if (fd >= 0)
			return fd;
	}
	return -1;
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

	// This runs before anyone signs in, as root, on a volume that is not
	// trusted (audit A4): no link is followed on the way, the files must be
	// small regular files on the volume itself, and the settings are read
	// from memory. The volume is mounted read-only, so the file that was
	// checked is the file that is read.
	static const off_t kMaxSettingsSize = 64 * 1024;

	BString keymapRelative;
	struct stat st;
	int fd = _OpenVolumeSetting("Key_map", keymapRelative, st);
	if (fd >= 0) {
		close(fd);
		BPath keymapPath(fVolume.Path(), keymapRelative.String());
		entry_ref ref;
		if (S_ISREG(st.st_mode) && st.st_size <= kMaxSettingsSize
			&& get_ref_for_path(keymapPath.Path(), &ref) == B_OK) {
			BPrivate::UseKeymap(ref);
		}
	}

	// The language last: its B_LOCALE_CHANGED makes the pill draw its
	// language and keyboard items again, so both show the disk's.
	BString localeRelative;
	fd = _OpenVolumeSetting("Locale settings", localeRelative, st);
	if (fd < 0)
		return;
	char* buffer = NULL;
	ssize_t bytesRead = -1;
	if (S_ISREG(st.st_mode) && st.st_size > 0
		&& st.st_size <= kMaxSettingsSize) {
		buffer = new(std::nothrow) char[st.st_size];
		if (buffer != NULL)
			bytesRead = read(fd, buffer, st.st_size);
	}
	close(fd);
	BMessage locale;
	const char* language;
	if (buffer != NULL && bytesRead == st.st_size) {
		BMemoryIO io(buffer, bytesRead);
		if (locale.Unflatten(&io) == B_OK
			&& locale.FindString("language", &language) == B_OK) {
			BPrivate::SetPreferredLanguage(language);
		}
	}
	delete[] buffer;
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
