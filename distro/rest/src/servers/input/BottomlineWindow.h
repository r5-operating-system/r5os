/*
 * Copyright 2004-2005, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jérôme Duval
 */
#ifndef BOTTOMLINE_WINDOW_H
#define BOTTOMLINE_WINDOW_H


#include "InputServer.h"

#include <Message.h>
#include <Window.h>

class BTextView;


class BottomlineWindow : public BWindow {
	public:
		BottomlineWindow();
		virtual ~BottomlineWindow();

		virtual void MessageReceived(BMessage* message);
		virtual bool QuitRequested();

		void HandleInputMethodEvent(BMessage* event, EventList& newEvents);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		static void ConfirmedKeyEvents(BMessage* event, EventList& newEvents);
// SPDX-SnippetEnd

	private:
		BTextView *fTextView;
};

#endif	// BOTTOMLINE_WINDOW_H
