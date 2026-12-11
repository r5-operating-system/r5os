/*
** Copyright 2004-2006, the Haiku project. All rights reserved.
** Distributed under the terms of the MIT License.
**
** Authors in chronological order:
**  mccall@digitalparadise.co.uk
**  Jérôme Duval
**  Marcus Overhagen
*/

#ifndef KEYBOARD_SETTINGS_H_
#define KEYBOARD_SETTINGS_H_

#include <SupportDefs.h>
#include <kb_mouse_settings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <String.h>
// SPDX-SnippetEnd


class KeyboardSettings 
{
public :
				KeyboardSettings();
				~KeyboardSettings();

	void		SetKeyboardRepeatRate(int32 rate);
	void		SetKeyboardRepeatDelay(bigtime_t delay);
	
	int32		KeyboardRepeatRate() const		{ return fSettings.key_repeat_rate; }
	bigtime_t	KeyboardRepeatDelay() const 	{ return fSettings.key_repeat_delay; }

	void 		Save();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The settings of the person on screen (#5153): those in "home", or
	// uid 0's own when that person has none; NULL is uid 0's own. Save()
	// then writes into "home".
	void		SetHome(const char* home);
// SPDX-SnippetEnd
	
private:
	kb_settings			fSettings;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BString				fHome;
// SPDX-SnippetEnd

};

#endif
