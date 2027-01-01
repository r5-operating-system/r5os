/*
 * Copyright 2004-2018, Axel Dörfler, axeld@pinc-software.de.
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#ifndef PROBE_WINDOW_H
#define PROBE_WINDOW_H


#include <Window.h>
#include <Entry.h>


class ProbeWindow : public BWindow {
public:
								ProbeWindow(BRect rect, entry_ref* ref);
	virtual						~ProbeWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void				Zoom(BPoint origin, float width, float height);
// SPDX-SnippetEnd

	virtual	bool				Contains(const entry_ref& ref,
									const char* attribute) = 0;

protected:
			const entry_ref&	Ref() const { return fRef; }

private:
			entry_ref			fRef;
};


#endif	/* PROBE_WINDOW_H */
