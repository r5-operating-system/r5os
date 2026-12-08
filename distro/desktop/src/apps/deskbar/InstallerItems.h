/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The parts of Deskbar's installer mode (docs/design/INSTALLER.md, step 2;
 * R5Deskbar::InstallerMode()): the three items of the pebble menu and the
 * menus of the language, keyboard and power items of the pill.
 */
#ifndef INSTALLER_ITEMS_H
#define INSTALLER_ITEMS_H


#include <String.h>


class BMenu;
class BMessage;
class BPopUpMenu;


namespace R5Deskbar {


// The pebble menu's items and the choices of the pill's menus; all of them
// go to be_app.
const uint32 kMsgInstallerTryR5 = 'R5mt';
const uint32 kMsgInstallerTerminal = 'R5mT';
const uint32 kMsgInstallerDriveSetup = 'R5md';
const uint32 kMsgInstallerLanguage = 'R5ml';
	// string "language": a language code
const uint32 kMsgInstallerKeymap = 'R5mk';
	// ref "ref": a file in the system's Keymaps folder

// While the installer writes the disk (R5_INSTALLER_BUSY), the items of the
// pebble menu are gray.
bool			InstallerBusy();
void			SetInstallerBusy(bool busy);
// The language item works only while the installer can build its window
// again ("language" of R5_INSTALLER_BUSY): not while it writes the disk,
// nor after.
bool			InstallerLanguageAllowed();
// The welcome screen's items (R5_INSTALLER_WELCOME_ARGUMENT): no "Try R5
// without installing". Switching sets the installer's state back to idle:
// nothing is written, and the language item works.
bool			InstallerWelcome();
void			SetInstallerWelcome(bool welcome);

// The recovery pill (R5_RECOVERY_DESKBAR_ARGUMENT; docs/design/INSTALLER.md,
// section 16): Terminal and DriveSetup, then language, keyboard and Wi-Fi
// as in the installer's pill, then Restart; no pebble and no clock.
// Terminal and DriveSetup are gray until an administrator signed in to the
// recovery app (R5_RECOVERY_SIGNED_IN).
bool			InstallerRecovery();
void			SetInstallerRecovery(bool recovery);
bool			RecoverySignedIn();
// The labels of the recovery pill's items: 2 Restart, 3 Terminal,
// 4 DriveSetup (TReplicantTray::_InstallerItemFrame()).
BString			RecoveryItemLabel(int32 which);

// "Try R5 without installing", Terminal and DriveSetup; on the welcome
// screen Terminal and DriveSetup only.
void			AddInstallerMenuItems(BMenu* menu);

// The short labels in the pill: the language code ("EN") and the first
// word of the keymap's name ("US").
BString			InstallerLanguageLabel();
BString			InstallerKeymapLabel();

// New pop-up menus that delete themselves after Go(..., true, ..., true).
BPopUpMenu*		NewInstallerLanguageMenu();
BPopUpMenu*		NewInstallerKeymapMenu();
BPopUpMenu*		NewInstallerPowerMenu();

// What the choices do, from TBarApp::MessageReceived().
void			HandleInstallerMessage(BMessage* message);


}	// namespace R5Deskbar


#endif	// INSTALLER_ITEMS_H
