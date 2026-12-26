/*
 * Copyright 2008, François Revol, <revol@free.fr>. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _DESKTOPWINDOW_H_
#define _DESKTOPWINDOW_H_

#include <Shelf.h>
#include <Window.h>

class DesktopWindow : public BWindow {
	public:
					DesktopWindow(BRect frame, bool editMode);
		virtual		~DesktopWindow();

		bool		QuitRequested();
		void		DispatchMessage(BMessage *message, BHandler *handler);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		void		ScreenChanged(BRect frame, color_space space);
// SPDX-SnippetEnd

	private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		void		_Layout();

		BView*		fBackground;
// SPDX-SnippetEnd
		bool		fEditShelfMode;

		//TODO:
		BShelf*			fDesktopShelf;
};

#endif	// _DESKTOPWINDOW_H_
