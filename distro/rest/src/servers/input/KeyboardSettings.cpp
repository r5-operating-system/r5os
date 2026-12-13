/*
** Copyright 2004-2006, the Haiku project. All rights reserved.
** Distributed under the terms of the MIT License.
**
** Authors in chronological order:
**  mccall@digitalparadise.co.uk
**  Jérôme Duval
**  Marcus Overhagen
*/

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
 
#include <FindDirectory.h>
#include <File.h>
#include <Path.h>
#include "KeyboardSettings.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT

#include <DataIO.h>
#include <R5Admin.h>

#include <fcntl.h>
#include <unistd.h>


// Under a person's home (#5153).
static const char* const kKeyboardSettingsRelative
	= "config/settings/" kb_settings_file;
// SPDX-SnippetEnd

KeyboardSettings::KeyboardSettings()
{
	BPath path;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// input_server runs as uid 0, and its settings folder may belong to a
	// person: a symbolic link there is not followed (audit R10).
	int fd;
	ssize_t bytesRead;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) < B_OK)
		goto err;
	fd = r5_admin_open_nofollow(path.Path(), kb_settings_file, O_RDONLY);
	if (fd < 0)
		goto err;
	bytesRead = read(fd, &fSettings, sizeof(kb_settings));
	close(fd);
	if (bytesRead != (ssize_t)sizeof(kb_settings))
		goto err;
// SPDX-SnippetEnd

	return;
err:
	fSettings.key_repeat_delay = kb_default_key_repeat_delay;
	fSettings.key_repeat_rate  = kb_default_key_repeat_rate;
}


KeyboardSettings::~KeyboardSettings()
{	
}


void
KeyboardSettings::SetKeyboardRepeatRate(int32 rate)
{
	fSettings.key_repeat_rate = rate;
	Save();
}


void
KeyboardSettings::SetKeyboardRepeatDelay(bigtime_t delay)
{
	fSettings.key_repeat_delay = delay;
	Save();
}


void
KeyboardSettings::Save()
{
	BPath path;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (!fHome.IsEmpty()) {
		// The person on screen (#5153): a new file that belongs to them.
		r5_admin_replace_home_file(fHome.String(), kKeyboardSettingsRelative,
			&fSettings, sizeof(kb_settings), 0644);
		return;
	}
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) < B_OK)
		return;
	int fd = r5_admin_open_nofollow(path.Path(), kb_settings_file,
		O_WRONLY | O_CREAT, 0, 0644);
	if (fd < 0)
		return;
	write(fd, &fSettings, sizeof(kb_settings));
	close(fd);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
KeyboardSettings::SetHome(const char* home)
{
	fHome = home;

	// The person's own file; without one, uid 0's, as before the person
	// chose anything (the same rule as the keymap in InputServer).
	BMallocIO data;
	status_t status = B_ENTRY_NOT_FOUND;
	if (!fHome.IsEmpty()) {
		status = r5_admin_read_home_file(fHome.String(),
			kKeyboardSettingsRelative, data, sizeof(kb_settings));
	}
	if (status == B_ENTRY_NOT_FOUND) {
		status = r5_admin_read_home_file(NULL, kKeyboardSettingsRelative,
			data, sizeof(kb_settings));
	}
	kb_settings settings;
	if (status == B_OK && data.BufferLength() == sizeof(kb_settings)
		&& data.Read(&settings, sizeof(settings)) == (ssize_t)sizeof(settings)) {
		fSettings = settings;
	} else {
		fSettings.key_repeat_delay = kb_default_key_repeat_delay;
		fSettings.key_repeat_rate = kb_default_key_repeat_rate;
	}
}
// SPDX-SnippetEnd
