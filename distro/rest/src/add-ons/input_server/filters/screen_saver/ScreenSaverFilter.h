/*
 * Copyright 2003-2009, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Phipps
 *		Jérôme Duval, jerome.duval@free.fr
 *		Axel Dörfler, axeld@pinc-software.de
 */
/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef SCREEN_SAVER_FILTER_H
#define SCREEN_SAVER_FILTER_H


#include "ScreenSaverSettings.h"

#include <InputServerFilter.h>
#include <Locker.h>
#include <Looper.h>
#include <Node.h>


class BMessageRunner;
class ScreenSaverFilter;


class ScreenSaverController : public BLooper {
public:
								ScreenSaverController(
									ScreenSaverFilter* filter);
	virtual	void				MessageReceived(BMessage* msg);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Only the filter ends its controller, with Quit().
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	bool				QuitRequested();
	virtual	void				Quit();
// SPDX-SnippetEnd

private:
			ScreenSaverFilter*	fFilter;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			bool				fQuitting = false;
// SPDX-SnippetEnd
};


class ScreenSaverFilter : public BInputServerFilter, BLocker {
public:
								ScreenSaverFilter();
	virtual						~ScreenSaverFilter();

	virtual	filter_result		Filter(BMessage* message, BList* outList);

			void				Suspend(BMessage* message);

			void				CheckTime();
			void				CheckCornerInvoke();

			void				ReloadSettings();
			void				SetIsRunning(bool isRunning);

private:
			uint32				_SnoozeTime() {return fSnoozeTime;}
			void				_WatchSettings();
			void				_UpdateRectangles();
			BRect				_ScreenCorner(screen_corner pos,
									uint32 cornerSize);

			void				_Invoke();

			ScreenSaverSettings	fSettings;
			bigtime_t			fLastEventTime;
			bigtime_t			fBlankTime;
			bigtime_t			fSnoozeTime;
			screen_corner		fBlankCorner;
			screen_corner		fNeverBlankCorner;
			screen_corner		fCurrentCorner;
			BRect				fBlankRect;
			BRect				fNeverBlankRect;
			uint32				fFrameNum;

			ScreenSaverController* fController;
			node_ref			fNodeRef;
			BMessageRunner*		fRunner;
			BMessageRunner*		fCornerRunner;
			bool				fWatchingDirectory;
			bool				fWatchingFile;

			bool				fIsRunning;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// The settings of the person on screen, from their input
			// agent (input_agent); 0 on Sign in and the lock.
			int32				fTimeFlags;
// SPDX-SnippetEnd
};

#endif	/* SCREEN_SAVER_FILTER_H */
