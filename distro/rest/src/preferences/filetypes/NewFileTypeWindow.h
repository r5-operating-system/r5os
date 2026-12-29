/*
 * Copyright 2006, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef NEW_FILE_TYPE_WINDOW_H
#define NEW_FILE_TYPE_WINDOW_H


#include <Messenger.h>
#include <Window.h>

class BButton;
class BMenu;
class BTextControl;

class FileTypesWindow;


class NewFileTypeWindow : public BWindow {
	public:
		NewFileTypeWindow(FileTypesWindow* target, const char* currentType);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		NewFileTypeWindow(BHandler* target, BWindow* placeOver,
			const char* currentType);
// SPDX-SnippetEnd
		virtual ~NewFileTypeWindow();

		virtual void MessageReceived(BMessage* message);
		virtual bool QuitRequested();

	private:
		BMessenger		fTarget;
		BMenu*			fSupertypesMenu;
		BTextControl*	fNameControl;
		BButton*		fAddButton;
};

#endif	// NEW_FILE_TYPE_WINDOW_H
