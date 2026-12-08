/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef ERASE_ALERT_H
#define ERASE_ALERT_H


#include <Messenger.h>
#include <Window.h>


class BCheckBox;

namespace BAppearanceKit {
	class BAccentButton;
}


// "Erase Internal disk?" after Install (docs/design/INSTALLER.md, T9, T13,
// P16). The red "Erase and install" works only when the consent is ticked;
// Cancel is the default button. A yes sends \a message to \a target.
// Without \a consent there is no tick box and the action button is an
// ordinary accent button that works at once, as "Try R5 without
// installing?" uses it (step 2). \a iconName is the Haiku system icon.
class EraseAlert : public BWindow {
public:
								EraseAlert(BWindow* parent,
									const char* title, const char* text,
									const char* consent,
									const char* eraseLabel,
									BMessenger target, BMessage* message,
									const char* iconName = "dialog-error");
	virtual						~EraseAlert();

	virtual	void				MessageReceived(BMessage* message);

private:
			BMessenger			fTarget;
			BMessage*			fMessage;
			BCheckBox*			fConsent;
			BAppearanceKit::BAccentButton* fErase;
};


#endif	// ERASE_ALERT_H
