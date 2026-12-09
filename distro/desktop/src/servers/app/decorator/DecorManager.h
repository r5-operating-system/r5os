/*
 * Copyright (c) 2001-2005, Haiku, Inc.
 * Distributed under the terms of the MIT license.
 *
 * Author:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Clemens Zeidler <haiku@clemens-zeidler.de>
 *		Joseph Groover <looncraz@satx.rr.com>
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef DECOR_MANAGER_H
#define DECOR_MANAGER_H


#include <image.h>
#include <String.h>
#include <Locker.h>
#include <ObjectList.h>
#include <Entry.h>
#include <DecorInfo.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Path.h>
// SPDX-SnippetEnd

#include "Decorator.h"

class Desktop;
class DesktopListener;
class DrawingEngine;
class Window;
class WindowBehaviour;


typedef BObjectList<DesktopListener> DesktopListenerList;


// special name to test for use of non-fs-tied default decorator
// this just keeps things clean and simple is all

class DecorAddOn {
public:
								DecorAddOn(image_id id, const char* name);
	virtual						~DecorAddOn();

	virtual status_t			InitCheck() const;

			image_id			ImageID() const { return fImageID; }

			Decorator*			AllocateDecorator(Desktop* desktop,
									DrawingEngine* engine, BRect rect,
									const char* title, window_look look,
									uint32 flags);

	virtual	WindowBehaviour*	AllocateWindowBehaviour(Window* window);

	virtual const DesktopListenerList& GetDesktopListeners();

protected:
	virtual	Decorator*			_AllocateDecorator(DesktopSettings& settings,
									BRect rect, Desktop* desktop);

			DesktopListenerList	fDesktopListeners;

private:
			image_id			fImageID;
			BString 			fName;
};


class DecorManager {
public:
								DecorManager();
								~DecorManager();

			Decorator*			AllocateDecorator(Window *window);
			WindowBehaviour*	AllocateWindowBehaviour(Window *window);
			void				CleanupForWindow(Window *window);

			status_t			PreviewDecorator(BString path, Window *window);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Each desktop (one per person) has its own decorator, chosen
			// only from the system decorator folders (audit R1).
			const DesktopListenerList& GetDesktopListeners(Desktop* desktop);

			BString 			GetCurrentDecorator(Desktop* desktop);
			status_t			SetDecorator(BString path, Desktop *desktop);
			void				ForgetDesktop(Desktop* desktop);

private:
			struct LoadedDecor;
			struct DesktopDecor;

			DecorAddOn*			_LoadDecor(BString path, status_t &error);
			DecorAddOn*			_Acquire(const BString& path,
									status_t& error);
			void				_Release(DecorAddOn* decor);
			DesktopDecor*		_EntryFor(Desktop* desktop);
			DecorAddOn*			_DecorFor(Desktop* desktop);
			bool				_SettingsHome(Desktop* desktop, BString& home);
			bool				_LoadSettingsFromDisk(Desktop* desktop,
									BString& decorPath);
			bool				_SaveSettingsToDisk(Desktop* desktop,
									const BString& decorPath);

private:
			BLocker				fLock;
			DecorAddOn			fDefaultDecor;
			DecorAddOn*			fSystemDecor;
			BString				fSystemDecorPath;
			BObjectList<LoadedDecor, true> fLoaded;
			BObjectList<DesktopDecor, true> fDesktops;
			DecorAddOn*			fPreviewDecor;

			Window*				fPreviewWindow;
// SPDX-SnippetEnd
};

extern DecorManager gDecorManager;

#endif	/* DECOR_MANAGER_H */
