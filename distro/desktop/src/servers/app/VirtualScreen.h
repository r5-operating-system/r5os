/*
 * Copyright 2005-2009, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef VIRTUAL_SCREEN_H
#define VIRTUAL_SCREEN_H


#include "ScreenConfigurations.h"
#include "ScreenManager.h"

#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Region.h>
// SPDX-SnippetEnd


class Desktop;
class DrawingEngine;
class HWInterface;


class VirtualScreen {
public:
								VirtualScreen();
								~VirtualScreen();

			::DrawingEngine*	DrawingEngine() const
									{ return fDrawingEngine; }

			// TODO: can we have a multiplexing HWInterface as well?
			//	If not, this would need to be hidden, and only made
			//	available for the Screen class
			::HWInterface*		HWInterface() const
									{ return fHWInterface; }

			status_t			SetConfiguration(Desktop& desktop,
									const ScreenConfigurations& configurations,
									ScreenConfigurations& currentConfigurations,
									uint32* _changedScreens = NULL);

			status_t			AddScreen(Screen* screen,
									const ScreenConfigurations& configurations,
									ScreenConfigurations& currentConfigurations);
			status_t			RemoveScreen(Screen* screen);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				SetOffscreen(::HWInterface* interface,
									::DrawingEngine* engine, BRect frame);
// SPDX-SnippetEnd

			void				UpdateFrame();
			BRect				Frame() const;

			// TODO: we need to play with a real multi-screen configuration to
			//	figure out the specifics here
			void				SetScreenFrame(int32 index, BRect frame);

			Screen*				ScreenAt(int32 index) const;
			Screen*				ScreenByID(int32 id) const;
			BRect				ScreenFrameAt(int32 index) const;
			int32				CountScreens() const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4 (docs/DISPLAY-CORE.md): the screen with this id (exact;
			// B_MAIN_SCREEN_ID is the first), its place on the desktop, the
			// id after it, and the screen that holds most of a frame.
			Screen*				ScreenByExactID(int32 id) const;
			bool				ScreenFrameByID(int32 id, BRect& frame) const;
			bool				NextScreenID(int32 id, int32& next) const;
			Screen*				ScreenFor(BRect frame) const;
			// The union of the screens (not the bounding rectangle).
			void				GetScreenRegion(BRegion& region) const;
			// The main screen (multi_screen_main, chosen on the Display
			// page): where the Deskbar is, and the screen of BScreen()
			// without an id. Inside app_server the first screen keeps id 0
			// and owns the drawing; between app_server and its clients the
			// ids of the first screen and the chosen main screen are swapped
			// (R5ClientScreenID(), its own inverse), so B_MAIN_SCREEN_ID is
			// the chosen screen there.
			int32				R5ClientScreenID(int32 id) const;
			int32				R5MainIndex() const
									{ return fR5MainIndex; }
			// The main screen's place on the desktop.
			BRect				R5MainFrame() const
									{ return ScreenFrameAt(fR5MainIndex); }
// SPDX-SnippetEnd

private:
			status_t			_GetMode(Screen* screen,
									const ScreenConfigurations& configurations,
									display_mode& mode) const;
			void				_Reset();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_R5Layout();
// SPDX-SnippetEnd

	struct screen_item {
		Screen*	screen;
		BRect	frame;
		// TODO: do we want to have a different color per screen as well?
	};

			BRect				fFrame;
			BObjectList<screen_item, true> fScreenList;
			::DrawingEngine*	fDrawingEngine;
			::HWInterface*		fHWInterface;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			int32				fR5MainIndex;
			int32				fR5MainID;
				// read without the screen lock (R5ClientScreenID())
// SPDX-SnippetEnd
};

#endif	/* VIRTUAL_SCREEN_H */
