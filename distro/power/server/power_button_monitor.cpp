/*
 * Copyright 2005-2014, Haiku, Inc.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		Rene Gollent
 *		Nathan Whitehorn
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The original is air/OS's copy (commit
 * a4ddc48124a9) of Haiku's src/servers/power.
 */


#include "power_button_monitor.h"

#include "power_policy.h"

#include <string.h>

#include <Directory.h>
#include <Messenger.h>
#include <Roster.h>
#include <String.h>

#include <RosterPrivate.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <PowerRoster.h>
// SPDX-SnippetEnd


static const char* kBasePath = "/dev/power/button";


PowerButtonMonitor::PowerButtonMonitor(PowerPolicy* policy)
	:
	fFDs(),
	fPolicy(policy)
{
	BDirectory dir;
	if (dir.SetTo(kBasePath) != B_OK)
		return;

	entry_ref ref;
	while (dir.GetNextRef(&ref) == B_OK) {
		if (strncmp(ref.name, "power", 5) == 0) {
			BString path;
			path.SetToFormat("%s/%s", kBasePath, ref.name);
			int fd = open(path.String(), O_RDONLY);
			if (fd > 0)
				fFDs.insert(fd);
		}
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The sleep button. Only while sleep works: opening it tells the
		// firmware that somebody handles it.
		if (strncmp(ref.name, "sleep", 5) == 0 && BPowerRoster().CanSleep()) {
			BString path;
			path.SetToFormat("%s/%s", kBasePath, ref.name);
			int fd = open(path.String(), O_RDONLY);
			if (fd >= 0) {
				fFDs.insert(fd);
				fSleepFDs.insert(fd);
			}
		}
		// SPDX-SnippetEnd
	}
}


PowerButtonMonitor::~PowerButtonMonitor()
{
	for (std::set<int>::iterator it = fFDs.begin(); it != fFDs.end(); ++it)
		close(*it);
}


void
PowerButtonMonitor::HandleEvent(int fd)
{
	uint8 button_pressed;
	if (read(fd, &button_pressed, 1) != 1)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// What the press does is the machine's setting ("When the power button
	// is pressed", docs/POWER.md, section 2). The driver keeps the press that
	// woke the computer to itself.
	if (button_pressed == 0)
		return;
	if (fSleepFDs.find(fd) != fSleepFDs.end())
		fPolicy->SleepButtonPressed();
	else
		fPolicy->PowerButtonPressed();
// SPDX-SnippetEnd
}
