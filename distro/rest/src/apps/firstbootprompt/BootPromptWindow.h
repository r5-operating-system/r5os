/*
 * Copyright 2010, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2020, Panagiotis "Ivory" Vasilopoulos <git@n0toose.net>
 * All rights reserved. Distributed under the terms of the MIT License.
 */
/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */
#ifndef BOOT_PROMPT_WINDOW_H
#define BOOT_PROMPT_WINDOW_H


#include <Window.h>


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The welcome screen (docs/design/INSTALLER.md, section 1a): the language
// and keymap lists and the theme menu left the window for the pill (W1).
enum {
	MSG_WELCOME_NEXT		= 'r5wn',
	// The app started the installer and waits for its window (W4).
	MSG_HAND_OVER_STARTED	= 'r5hs',
	// The installer did not come; the welcome screen can be used again.
	MSG_HAND_OVER_ENDED		= 'r5he'
};


class BBitmap;
class BButton;
class InstallHeader;
class InstallLabel;

namespace BAppearanceKit {
	class BChoiceCard;
}
// SPDX-SnippetEnd


class BootPromptWindow : public BWindow {
public:
								BootPromptWindow();

			bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_InitCatalog(bool saveSettings);
			void				_UpdateStrings();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			BBitmap*			_CardIcon(const char* name) const;

private:
			InstallHeader*		fHeader;
			BAppearanceKit::BChoiceCard*	fTryCard;
			BAppearanceKit::BChoiceCard*	fInstallCard;
			InstallLabel*		fHint;
			BButton*			fNextButton;
// SPDX-SnippetEnd
};


#endif // BOOT_PROMPT_WINDOW_H
