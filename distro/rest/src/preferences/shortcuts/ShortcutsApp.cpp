/*
 * Copyright 1999-2009 Jeremy Friesner
 * Copyright 2009-2010 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jeremy Friesner
 *		Fredrik Modéen
 */


#include "ShortcutsApp.h"

#include <Catalog.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5UI.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "ShortcutsApp"


ShortcutsApp::ShortcutsApp()
	:
	BApplication("application/x-vnd.Haiku-Shortcuts")
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The Shortcuts preferences are the Keyboard shortcuts page of Settings
// (#5658): open it and quit.
void
ShortcutsApp::ReadyToRun()
{
	B_TRANSLATE_MARK_SYSTEM_NAME_VOID("Shortcuts");
	r5_settings_open_page("shortcuts");
	Quit();
}
// SPDX-SnippetEnd


ShortcutsApp::~ShortcutsApp()
{
}
