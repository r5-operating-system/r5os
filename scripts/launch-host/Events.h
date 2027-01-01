/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

// The guard of the real Events.h. It lies next to Log.cpp, which would take it.
#define EVENTS_H

#include <String.h>


class Event {
public:
	Event(const char* text) : fText(text) {}
	BString ToString() const { return fText; }

private:
	BString fText;
};
