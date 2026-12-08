/*
 * Copyright 2005, Jérôme DUVAL. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef INSTALLER_APP_H
#define INSTALLER_APP_H


#include <Application.h>
#include <Catalog.h>

#include "EULAWindow.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The R5 installer window replaces Haiku's InstallerWindow
// (docs/design/INSTALLER.md, step 1).
#include "InstallWindow.h"
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class InstallBackdrop;
// SPDX-SnippetEnd


class InstallerApp : public BApplication {
public:
								InstallerApp();

	virtual	void				MessageReceived(BMessage* message);

	virtual	void				ReadyToRun();
	virtual	void				Quit();

private:
			EULAWindow*			fEULAWindow;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			InstallBackdrop*	fBackdrop;
// SPDX-SnippetEnd
};

#endif // INSTALLER_APP_H
