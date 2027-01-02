/*
 * Copyright 2001-2020, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Adrian Oanca, adioanca@cotty.iren.ro
 *		Stephan Aßmus, superstippi@gmx.de
 *		Axel Dörfler, axeld@pinc-software.de
 *		Andrej Spielmann, andrej.spielmann@seh.ox.ac.uk
 *		Brecht Machiels, brecht@mos6581.org
 *		Clemens Zeidler, haiku@clemens-zeidler.de
 *		Ingo Weinhold, ingo_weinhold@gmx.de
 *		Joseph Groover, looncraz@looncraz.net
 *		Tri-Edge AI
 *		Jacob Secunda, secundja@gmail.com
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work.
 */



/*!	Class used to encapsulate desktop management */


#include "Desktop.h"

#include <stdio.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <strings.h>
#include <map>
// SPDX-SnippetEnd
#include <syslog.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
#include <vector>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <algorithm>
// SPDX-SnippetEnd

#include <Debug.h>
#include <debugger.h>
#include <DirectWindow.h>
#include <Entry.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <File.h>
// SPDX-SnippetEnd
#include <FindDirectory.h>
#include <Message.h>
#include <MessageFilter.h>
#include <Path.h>
#include <PthreadMutexLocker.h>
#include <Region.h>
#include <Roster.h>

#include <PrivateScreen.h>
#include <ServerProtocol.h>
#include <ServerReadOnlyMemory.h>
#include <ViewPrivate.h>
#include <WindowInfo.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "AlphaMaskCache.h"
// SPDX-SnippetEnd
#include "AppServer.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "BitmapHWInterface.h"
#include "ServerBitmap.h"
// SPDX-SnippetEnd
#include "ClickTarget.h"
#include "DecorManager.h"
#include "DesktopSettingsPrivate.h"
#include "DrawingEngine.h"
#include "GlobalFontManager.h"
#include "HWInterface.h"
#include "InputManager.h"
#include "Screen.h"
#include "ScreenManager.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5TouchEvents.h>
#include "HDRScreen.h"
#include "R5OutputHWInterface.h"
// SPDX-SnippetEnd
#include "ServerApp.h"
#include "ServerConfig.h"
#include "ServerCursor.h"
#include "ServerWindow.h"
#include "SystemPalette.h"
#include "WindowPrivate.h"
#include "Window.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "WindowOutline.h"
// SPDX-SnippetEnd
#include "Workspace.h"
#include "WorkspacesView.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "Compositor.h"
#include "DelayedMessage.h"
#include "DirectBuffer.h"
#include "R5ScaleBits.h"

#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <pwd.h>
#include <stdlib.h>

#include <DataIO.h>
#include <image.h>
#include <R5Admin.h>
#include <R5ScreenPlaces.h>
#include <R5ServerProtocol.h>
#include <r5_display_outputs.h>
#include <String.h>
// SPDX-SnippetEnd

#if TEST_MODE
#	include "EventStream.h"
#endif


//#define DEBUG_DESKTOP
#ifdef DEBUG_DESKTOP
#	define STRACE(a) printf a
#else
#	define STRACE(a) ;
#endif


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The font_generation counter of every desktop's shared read-only memory
// (ServerReadOnlyMemory.h). Hinting and the font list are global to
// app_server, so a change counts on every desktop.
static pthread_mutex_t sFontGenerationLock = PTHREAD_MUTEX_INITIALIZER;
static BList sFontGenerationMemory;


/*!	Called before and after every change that can change a string width
	app_server reports. libbe keeps a width only while the counter stays the
	same, and it reads the counter before it asks (BFont::GetStringWidths()).
	So a width asked during the change carries a counter that is gone after
	the second call. Takes only its own lock.
*/
void
r5_font_generation_changed()
{
	PthreadMutexLocker locker(&sFontGenerationLock);
	for (int32 i = 0; i < sFontGenerationMemory.CountItems(); i++) {
		server_read_only_memory* memory
			= (server_read_only_memory*)sFontGenerationMemory.ItemAt(i);
		atomic_add(&memory->font_generation, 2);
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Fast user switching: one desktop hands a uid 0 program to another
// (Desktop::_AdoptApp()). Sent only by app_server's own desktop threads.
static const int32 kMsgAdoptApp = 'r5ad';
// Sent by AppServer when another desktop becomes shown, so the shared uid 0
// UI system services follow it.
static const int32 kMsgHandoffSystemApps = 'r5hs';


// Shared uid 0 system services that open dialogs for whichever person is at
// the keyboard (docs/MULTIUSER.md). Every other uid 0 program — including
// Login, input_server, the uid 0 notification_server, headless daemons, and
// any user-launched root program (sudo #68/#4755) — stays on the desktop it
// attached to.
//
// In addition to matching the signature, require that the team's B_APP_IMAGE
// is that system server binary and that its parent is the system
// launch_daemon (uid 0, parent == B_SYSTEM_TEAM, B_APP_IMAGE ==
// /boot/system/servers/launch_daemon). That way a program started with sudo
// that claims one of these signatures never moves to another person's desktop.
//
// The mount_server (application/x-vnd.Haiku-mount_server) asks whether to
// mount a stick read/write and reports unmount errors (7 Dec 2026).
//
// The package_daemon (application/x-vnd.haiku-package_daemon) asks how to
// solve a package problem and to confirm the changes (ProblemWindow,
// ResultWindow) when packages are added to or removed from
// /boot/system/packages (9 Dec 2026). Its errors are notifications.
//
// Registrar (application/x-vnd.Be-ROST) stays on the allowlist because
// ShutdownProcess::Do() (ShutdownProcess.cpp:748) calls
// Registrar::App()->InitGUIContext() and shows ShutdownWindow/BAlert on
// shutdown.
static bool
r5_team_app_image_matches(team_id team, const char* expectedPath)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE)
			return strcmp(info.name, expectedPath) == 0;
	}
	return false;
}


static bool
r5_is_shared_ui_service(const char* signature, team_id team,
	const team_info& appTeamInfo)
{
	if (signature == NULL || appTeamInfo.uid != 0)
		return false;

	const char* expectedBinary = NULL;
	if (strcmp(signature, "application/x-vnd.Be-PSRV") == 0)
		expectedBinary = "/boot/system/servers/print_server";
	else if (strcmp(signature, "application/x-vnd.Haiku-debug_server") == 0)
		expectedBinary = "/boot/system/servers/debug_server";
	else if (strcmp(signature, "application/x-vnd.Haiku-bluetooth_server") == 0)
		expectedBinary = "/boot/system/servers/bluetooth_server";
	else if (strcmp(signature, "application/x-vnd.Be-ROST") == 0)
		expectedBinary = "/boot/system/servers/registrar";
	else if (strcmp(signature, "application/x-vnd.Haiku-mount_server") == 0) {
		// "Mount read/write?" and unmount errors for the person who plugged
		// in the stick, not on a desktop hidden by a switch.
		expectedBinary = "/boot/system/servers/mount_server";
	} else if (strcasecmp(signature,
			"application/x-vnd.haiku-package_daemon") == 0) {
		// Package problems and the changes to confirm, for the person on
		// screen, not on a desktop hidden by a switch.
		expectedBinary = "/boot/system/servers/package_daemon";
	} else if (strcmp(signature, "application/x-vnd.Haiku-osd_server") == 0) {
		// The level after a volume, brightness, microphone or keyboard
		// light key, on the screen of the person who pressed it (14 Dec
		// 2026, docs/design/AIROS-G6-KEYS.md). It runs as uid 0 to read
		// the keyboard light devices.
		expectedBinary = "/boot/system/servers/osd_server";
	} else
		return false;

	if (!r5_team_app_image_matches(team, expectedBinary))
		return false;

	team_info parentInfo;
	if (get_team_info(appTeamInfo.parent, &parentInfo) != B_OK
		|| parentInfo.uid != 0 || parentInfo.parent != B_SYSTEM_TEAM) {
		return false;
	}
	return r5_team_app_image_matches(appTeamInfo.parent,
		"/boot/system/servers/launch_daemon");
}
// ServerApp::Quit() posts this to the port; the program's old ServerApp is
// gone by then, so the relay drops it (ServerApp.cpp, kMsgAppQuit).
static const uint32 kMsgOldAppQuit = 'appQ';

struct r5_relay {
	port_id	from;
	port_id	to;
	bool	toClient;
};


// Moves whole port messages from one port to another. Client to server: the
// program still writes to the port of its first ServerApp; the stale quit
// message of that ServerApp is dropped. Server to client: the new ServerApp
// answers into a relay port; its first message (the AS_CREATE_APP answer,
// which the program did not ask for) is dropped. Ends when a port is gone.
static status_t
r5_relay_thread(void* data)
{
	r5_relay relay = *(r5_relay*)data;
	delete (r5_relay*)data;
	bool first = true;
	while (true) {
		ssize_t size;
		do {
			size = port_buffer_size_etc(relay.from, 0, 0);
		} while (size == B_INTERRUPTED);
		if (size < 0)
			break;
		void* buffer = size > 0 ? malloc(size) : NULL;
		if (size > 0 && buffer == NULL)
			break;
		int32 code;
		ssize_t got;
		do {
			got = read_port(relay.from, &code, buffer, size);
		} while (got == B_INTERRUPTED);
		if (got < 0) {
			free(buffer);
			break;
		}
		bool drop = false;
		if (relay.toClient) {
			drop = first;
			first = false;
		} else if (got >= 12) {
			int32 linkSize = ((int32*)buffer)[0];
			uint32 linkCode = ((uint32*)buffer)[1];
			drop = linkSize == got && linkCode == kMsgOldAppQuit;
		}
		status_t status = B_OK;
		if (!drop) {
			do {
				status = write_port(relay.to, code, buffer, got);
			} while (status == B_INTERRUPTED);
		}
		free(buffer);
		if (status != B_OK)
			break;
	}
	if (relay.toClient)
		delete_port(relay.from);
	return B_OK;
}


static bool
r5_start_relay(port_id from, port_id to, bool toClient, const char* name)
{
	r5_relay* relay = new (std::nothrow) r5_relay;
	if (relay == NULL)
		return false;
	relay->from = from;
	relay->to = to;
	relay->toClient = toClient;
	thread_id thread = spawn_thread(&r5_relay_thread, name,
		B_DISPLAY_PRIORITY, relay);
	if (thread < 0 || resume_thread(thread) != B_OK) {
		delete relay;
		return false;
	}
	return true;
}


/*!	The pointer size the Input preference wrote in the settings of the
	desktop's person (home layout, 9 Dec 2026: app_server is uid 0, and its
	own home is root's). A desktop of uid 0 (Sign in) reads root's. Read
	like DesktopSettings: no link from the home down, only a small regular
	file of the owner of the home (or of root).
*/
static float
r5_cursor_scale(float fontScale, uid_t user)
{
	BString home;
	if (user != 0) {
		struct passwd pwd;
		struct passwd* result = NULL;
		char buffer[1024];
		if (getpwuid_r(user, &pwd, buffer, sizeof(buffer), &result) != 0
			|| result == NULL || pwd.pw_dir == NULL || pwd.pw_dir[0] != '/') {
			return fontScale;
		}
		home = pwd.pw_dir;
	}

	float extra = 1.0f;
	BMallocIO file;
	if (r5_admin_read_home_file(user != 0 ? home.String() : NULL,
			"config/settings/r5_cursor_scale", file, 64) == B_OK
		&& file.Read(&extra, sizeof(extra)) == (ssize_t)sizeof(extra)) {
		if (!(extra >= 1.0f))
			extra = 1.0f;
		if (extra > 3.0f)
			extra = 3.0f;
	} else
		extra = 1.0f;
	return fontScale * extra;
}


// SPDX-SnippetEnd
static inline float
square_vector_length(float x, float y)
{
	return x * x + y * y;
}


static inline float
square_distance(const BPoint& a, const BPoint& b)
{
	return square_vector_length(a.x - b.x, a.y - b.y);
}


class KeyboardFilter : public EventFilter {
	public:
		KeyboardFilter(Desktop* desktop);

		virtual filter_result Filter(BMessage* message, EventTarget** _target,
			int32* _viewToken, BMessage* latestMouseMoved);
		virtual void RemoveTarget(EventTarget* target);

	private:
		void _UpdateFocus(int32 key, uint32 modifiers, EventTarget** _target);

		Desktop*		fDesktop;
		EventTarget*	fLastFocus;
		bigtime_t		fTimestamp;
};


class MouseFilter : public EventFilter {
public:
	MouseFilter(Desktop* desktop);

	virtual filter_result Filter(BMessage* message, EventTarget** _target,
		int32* _viewToken, BMessage* latestMouseMoved);

private:
	Desktop*	fDesktop;
	int32		fLastClickButtons;
	int32		fLastClickModifiers;
	int32		fResetClickCount;
	BPoint		fLastClickPoint;
	ClickTarget	fLastClickTarget;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	const Window* fLastHoverWindow;
// SPDX-SnippetEnd
};


//	#pragma mark -


KeyboardFilter::KeyboardFilter(Desktop* desktop)
	:
	fDesktop(desktop),
	fLastFocus(NULL),
	fTimestamp(0)
{
}


void
KeyboardFilter::_UpdateFocus(int32 key, uint32 modifiers, EventTarget** _target)
{
	if (!fDesktop->LockSingleWindow())
		return;

	EventTarget* focus = fDesktop->KeyboardEventTarget();

#if 0
	bigtime_t now = system_time();

	// TODO: this is a try to not steal focus from the current window
	//	in case you enter some text and a window pops up you haven't
	//	triggered yourself (like a pop-up window in your browser while
	//	you're typing a password in another window) - maybe this should
	//	be done differently, though (using something like B_LOCK_WINDOW_FOCUS)
	//	(at least B_WINDOW_ACTIVATED must be postponed)

	if (fLastFocus == NULL
		|| (focus != fLastFocus && now - fTimestamp > 100000)) {
		// if the time span between the key presses is very short
		// we keep our previous focus alive - this is safe even
		// if the target doesn't exist anymore, as we don't reset
		// it, and the event focus passed in is always valid (or NULL)
		*_target = focus;
		fLastFocus = focus;
	}
#endif
	*_target = focus;
	fLastFocus = focus;

	fDesktop->UnlockSingleWindow();

#if 0
	// we always allow to switch focus after the enter key has pressed
	if (key == B_ENTER || modifiers == B_COMMAND_KEY
		|| modifiers == B_CONTROL_KEY || modifiers == B_OPTION_KEY)
		fTimestamp = 0;
	else
		fTimestamp = now;
#endif
}


filter_result
KeyboardFilter::Filter(BMessage* message, EventTarget** _target,
	int32* /*_viewToken*/, BMessage* /*latestMouseMoved*/)
{
	int32 key = 0;
	int32 modifiers = 0;

	message->FindInt32("key", &key);
	message->FindInt32("modifiers", &modifiers);

	if ((message->what == B_KEY_DOWN || message->what == B_UNMAPPED_KEY_DOWN)) {
		// Check for safe video mode (shift + cmd + ctrl + escape)
		if (key == 0x01 && (modifiers & B_COMMAND_KEY) != 0
			&& (modifiers & B_CONTROL_KEY) != 0
			&& (modifiers & B_SHIFT_KEY) != 0) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// app_server is uid 0: screenmode by its full path, without a
			// shell or a PATH lookup, and not waited for, as "&" did
			// (installer security audit L7, no system() in root programs).
			BPath screenmode;
			if (find_directory(B_SYSTEM_BIN_DIRECTORY, &screenmode) == B_OK
				&& screenmode.Append("screenmode") == B_OK) {
				const char* args[] = { screenmode.Path(), "--fall-back",
					NULL };
				thread_id thread = load_image(2, args,
					(const char**)environ);
				if (thread >= 0)
					resume_thread(thread);
			}
// SPDX-SnippetEnd
			return B_SKIP_MESSAGE;
		}

		bool takeWindow = (modifiers & B_SHIFT_KEY) != 0
			|| fDesktop->MouseEventWindow() != NULL;
		if (key >= B_F1_KEY && key <= B_F12_KEY) {
			// workspace change

#if !TEST_MODE
			if ((modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY))
					== B_COMMAND_KEY)
#else
			if ((modifiers & B_CONTROL_KEY) != 0)
#endif
			{
				STRACE(("Set Workspace %" B_PRId32 "\n", key - 1));

				fDesktop->SetWorkspaceAsync(key - B_F1_KEY, takeWindow);
				return B_SKIP_MESSAGE;
			}
		} else if (key == 0x11
			&& (modifiers & (B_COMMAND_KEY | B_CONTROL_KEY | B_OPTION_KEY))
					== B_COMMAND_KEY) {
			// switch to previous workspace (command + `)
			fDesktop->SetWorkspaceAsync(-1, takeWindow);
			return B_SKIP_MESSAGE;
		}
	}

	if (message->what == B_KEY_DOWN
		|| message->what == B_MODIFIERS_CHANGED
		|| message->what == B_UNMAPPED_KEY_DOWN
		|| message->what == B_INPUT_METHOD_EVENT)
		_UpdateFocus(key, modifiers, _target);

	return fDesktop->KeyEvent(message->what, key, modifiers);
}


void
KeyboardFilter::RemoveTarget(EventTarget* target)
{
	if (target == fLastFocus)
		fLastFocus = NULL;
}


//	#pragma mark -


MouseFilter::MouseFilter(Desktop* desktop)
	:
	fDesktop(desktop),
	fLastClickButtons(0),
	fLastClickModifiers(0),
	fResetClickCount(0),
	fLastClickPoint(),
	fLastClickTarget(),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fLastHoverWindow(NULL)
// SPDX-SnippetEnd
{
}


filter_result
MouseFilter::Filter(BMessage* message, EventTarget** _target, int32* _viewToken,
	BMessage* latestMouseMoved)
{
	BPoint where;
	if (message->FindPoint("where", &where) != B_OK)
		return B_DISPATCH_MESSAGE;

	int32 buttons;
	if (message->FindInt32("buttons", &buttons) != B_OK)
		buttons = 0;

	if (!fDesktop->LockAllWindows())
		return B_DISPATCH_MESSAGE;

	int32 viewToken = B_NULL_TOKEN;

	Window* window = fDesktop->MouseEventWindow();
	if (window == NULL)
		window = fDesktop->WindowAt(where);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The resize cursor shown over an edge belongs to the window under the
	// mouse. When the mouse leaves that window, the normal cursor returns.
	if (message->what == B_MOUSE_MOVED
		&& fDesktop->MouseEventWindow() == NULL) {
		if (window != fLastHoverWindow)
			fDesktop->SetManagementCursor(NULL);
		fLastHoverWindow = window;
	}
// SPDX-SnippetEnd

	if (window != NULL) {
		// dispatch event to the window
		switch (message->what) {
			case B_MOUSE_DOWN:
			{
				int32 windowToken = window->ServerWindow()->ServerToken();

				// First approximation of click count validation. We reset the
				// click count when modifiers or pressed buttons have changed
				// or when we've got a different click target, or when the
				// previous click location is too far from the new one. We can
				// only check the window of the click target here; we'll recheck
				// after asking the window.
				int32 modifiers = message->FindInt32("modifiers");

				int32 originalClickCount = message->FindInt32("clicks");
				if (originalClickCount <= 0)
					originalClickCount = 1;

				int32 clickCount = originalClickCount;
				if (clickCount > 1) {
					if (modifiers != fLastClickModifiers
						|| buttons != fLastClickButtons
						|| !fLastClickTarget.IsValid()
						|| fLastClickTarget.WindowToken() != windowToken
						|| square_distance(where, fLastClickPoint) >= 16
						|| clickCount - fResetClickCount < 1) {
						clickCount = 1;
					} else
						clickCount -= fResetClickCount;
				}

				// notify the window
				ClickTarget clickTarget;
				window->MouseDown(message, where, fLastClickTarget, clickCount,
					clickTarget);

				// If the click target changed, always reset the click count.
				if (clickCount != 1 && clickTarget != fLastClickTarget)
					clickCount = 1;

				// update our click count management attributes
				fResetClickCount = originalClickCount - clickCount;
				fLastClickTarget = clickTarget;
				fLastClickButtons = buttons;
				fLastClickModifiers = modifiers;
				fLastClickPoint = where;

				// get the view token from the click target
				if (clickTarget.GetType() == ClickTarget::TYPE_WINDOW_CONTENTS)
					viewToken = clickTarget.WindowElement();

				// update the message's "clicks" field, if necessary
				if (clickCount != originalClickCount) {
					if (message->HasInt32("clicks"))
						message->ReplaceInt32("clicks", clickCount);
					else
						message->AddInt32("clicks", clickCount);
				}

				// notify desktop listeners
				fDesktop->NotifyMouseDown(window, message, where);
				break;
			}

			case B_MOUSE_UP:
				window->MouseUp(message, where, &viewToken);
				if (buttons == 0)
					fDesktop->SetMouseEventWindow(NULL);
				fDesktop->NotifyMouseUp(window, message, where);
				break;

			case B_MOUSE_MOVED:
				window->MouseMoved(message, where, &viewToken,
					latestMouseMoved == NULL || latestMouseMoved == message,
					false);
				fDesktop->NotifyMouseMoved(window, message, where);
				break;
		}

		if (viewToken != B_NULL_TOKEN) {
			fDesktop->SetViewUnderMouse(window, viewToken);

			*_viewToken = viewToken;
			*_target = &window->EventTarget();
		}
	} else if (message->what == B_MOUSE_DOWN) {
		// the mouse-down didn't hit a window -- reset the click target
		fResetClickCount = 0;
		fLastClickTarget = ClickTarget();
		fLastClickButtons = message->FindInt32("buttons");
		fLastClickModifiers = message->FindInt32("modifiers");
		fLastClickPoint = where;
	}

	if (window == NULL || viewToken == B_NULL_TOKEN) {
		// mouse is not over a window or over a decorator
		fDesktop->SetViewUnderMouse(window, B_NULL_TOKEN);
		fDesktop->SetCursor(NULL);

		*_target = NULL;
	}

	fDesktop->SetLastMouseState(where, buttons, window);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Display scaling, a scale per screen
	if (message->what == B_MOUSE_MOVED)
		fDesktop->R5PointerMoved(where);
	else if (message->what == B_MOUSE_UP && buttons == 0)
		fDesktop->R5SettleHomes();
// SPDX-SnippetEnd

	fDesktop->NotifyMouseEvent(message);

	fDesktop->UnlockAllWindows();

	return B_DISPATCH_MESSAGE;
}


//	#pragma mark -


static inline uint32
workspace_to_workspaces(int32 index)
{
	return 1UL << index;
}


static inline bool
workspace_in_workspaces(int32 index, uint32 workspaces)
{
	return (workspaces & (1UL << index)) != 0;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	Haiku's rule: the default font is larger on a screen with many pixels.
static float
r5_default_font_size(float size, int32 width, int32 height)
{
	if (width > 3840 && height > 2160)
		return size * 2.0f;
	if (width > 1920 && height > 1080)
		return size * 1.5f;
	return size;
}
// SPDX-SnippetEnd


//	#pragma mark -


Desktop::Desktop(uid_t userID, const char* targetScreen)
	:
	MessageLooper("desktop"),

	fUserID(userID),
	fTargetScreen(strdup(targetScreen)),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCompositor(NULL),
	fR5CursorScaledBy(0.0f),
	fR5PointerScale(1.0f),
	fR5TouchState(0),
	fR5TouchDiameter(0),
	fR5TouchCircle(true),
	fR5OtherCursorsScale(0.0f),
	fR5TellsScreens(false),
	fShown(false),
	fOrigins(20),
	fHandoffPort(-1),
// SPDX-SnippetEnd
	fSettings(NULL),
	fSharedReadOnlyArea(-1),
	fApplicationsLock("application list"),
	fShutdownSemaphore(-1),
	fShutdownCount(0),
	fScreenLock("screen lock"),
	fDirectScreenLock("direct screen lock"),
	fDirectScreenTeam(-1),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fDirectScreenCount(0),
// SPDX-SnippetEnd
	fCurrentWorkspace(0),
	fPreviousWorkspace(0),
	fAllWindows(kAllWindowList),
	fSubsetWindows(kSubsetList),
	fFocusList(kFocusList),
	fWorkspacesViews(false),

	fWorkspacesLock("workspaces list"),
	fWindowLock("window lock"),

	fMouseEventWindow(NULL),
	fWindowUnderMouse(NULL),
	fLockedFocusWindow(NULL),
	fViewUnderMouse(B_NULL_TOKEN),
	fLastMousePosition(B_ORIGIN),
	fLastMouseButtons(0),

	fFocus(NULL),
	fFront(NULL),
	fBack(NULL)
{
	memset(fLastWorkspaceFocus, 0, sizeof(fLastWorkspaceFocus));
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	memset(&fHiddenMode, 0, sizeof(fHiddenMode));
	memset(&fR5MainScreen, 0, sizeof(fR5MainScreen));
	fR5PlainFontSize = 0;
	fR5LargeFontSize = 0;
// SPDX-SnippetEnd

	char name[B_OS_NAME_LENGTH];
	Desktop::_GetLooperName(name, sizeof(name));

	fMessagePort = create_port(DEFAULT_MONITOR_PORT_SIZE, name);
	if (fMessagePort < B_OK)
		return;

	fLink.SetReceiverPort(fMessagePort);

	// register listeners
	RegisterListener(&fStackAndTile);

	const DesktopListenerList& newListeners
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		= gDecorManager.GetDesktopListeners(this);
// SPDX-SnippetEnd
	for (int i = 0; i < newListeners.CountItems(); i++)
 		RegisterListener(newListeners.ItemAt(i));
}


Desktop::~Desktop()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fEventDispatcher.SetTo(NULL);
	fR5DirectBuffer.Unset();
	delete fCompositor;
	fCompositor = NULL;
	fVirtualScreen.SetOffscreen(NULL, NULL, BRect(0, 0, 0, 0));
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fSharedReadOnlyArea >= B_OK) {
		// A program that moved to another desktop (_AdoptApp()) still reads
		// this memory, which no change reaches from now on: an odd value
		// tells libbe to keep nothing.
		PthreadMutexLocker locker(&sFontGenerationLock);
		sFontGenerationMemory.RemoveItem(fServerReadOnlyMemory);
		atomic_set(&fServerReadOnlyMemory->font_generation, 1);
	}
// SPDX-SnippetEnd
	delete_area(fSharedReadOnlyArea);
	delete_port(fMessagePort);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// This person's decorator (audit R1, one per desktop).
	gDecorManager.ForgetDesktop(this);
// SPDX-SnippetEnd
	free(fTargetScreen);
}


void
Desktop::RegisterListener(DesktopListener* listener)
{
	DesktopObservable::RegisterListener(listener, this);
}


/*!	This method is allowed to throw exceptions.
*/
status_t
Desktop::Init(bool startHidden)
{
	if (fMessagePort < B_OK)
		return fMessagePort;

	// the system palette needs to be initialized before the
	// desktop settings, since it is used there already
	InitializeColorMap();

	const size_t areaSize = sizeof(server_read_only_memory);
	char name[B_OS_NAME_LENGTH];
	snprintf(name, sizeof(name), "d:%d:shared read only", fUserID);
	fSharedReadOnlyArea = create_area(name, (void **)&fServerReadOnlyMemory,
		B_ANY_ADDRESS, areaSize, B_NO_LOCK, B_READ_AREA | B_WRITE_AREA | B_CLONEABLE_AREA);
	if (fSharedReadOnlyArea < B_OK)
		return fSharedReadOnlyArea;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	{
		PthreadMutexLocker locker(&sFontGenerationLock);
		sFontGenerationMemory.AddItem(fServerReadOnlyMemory);
	}
	// the settings below set the global hinting and subpixel values
	r5_font_generation_changed();
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fSettings.SetTo(new DesktopSettingsPrivate(fServerReadOnlyMemory, fUserID));
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	r5_font_generation_changed();
// SPDX-SnippetEnd

	for (int32 i = 0; i < kMaxWorkspaces; i++) {
		_Windows(i).SetIndex(i);
		fWorkspaces[i].RestoreConfiguration(*fSettings->WorkspacesMessage(i));
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (startHidden) {
		BRect frame(0, 0, 1023, 767);
		gScreenManager->Lock();
		Screen* screen = gScreenManager->ScreenAt(0);
		if (screen != NULL) {
			frame = screen->R5RealFrame();
			screen->GetMode(fHiddenMode);
			_R5ReadScreen(screen, fR5MainScreen);
		}
		gScreenManager->Unlock();

		status_t status = _EnsureOffscreenTarget(frame);
		if (status != B_OK)
			return status;
		fVirtualScreen.SetOffscreen(fOffscreenHW.Get(), fOffscreenEngine.Get(),
			frame);
		fShown = false;
	} else {
		status_t status = fVirtualScreen.SetConfiguration(*this,
			fWorkspaces[0].StoredScreenConfiguration(),
			fWorkspaces[0].CurrentScreenConfiguration());
		if (status != B_OK) {
			debug_printf("app_server: Failed to initialize virtual screen configuration: %s\n",
				strerror(status));
			return status;
		}
		fShown = true;
	}
// SPDX-SnippetEnd

	if (fVirtualScreen.HWInterface() == NULL) {
		debug_printf("Could not initialize graphics output. Exiting.\n");
		return B_ERROR;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fShown) {
		HWInterface()->SetDPMSMode(B_DPMS_ON);

		// Restore brightness
		Screen* screen = fVirtualScreen.ScreenAt(0);
		if (screen != NULL) {
			monitor_info info;
			bool hasInfo = (screen->GetMonitorInfo(info) == B_OK);

			screen_configuration* stored = fWorkspaces[0]
				.StoredScreenConfiguration().BestFit(screen->ID(),
					hasInfo ? &info : NULL);
			if (stored != NULL && stored->brightness > 0)
				HWInterface()->SetBrightness(stored->brightness);
		}
	}
// SPDX-SnippetEnd

	// now that the mode is set, see if we should increase the default font size
	if (fSettings->DefaultPlainFont() == *gFontManager->DefaultPlainFont()
			&& !fSettings->DidLoadFontSettings()) {
		float fontSize = fSettings->DefaultPlainFont().Size();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fR5PlainFontSize = fontSize;
// SPDX-SnippetEnd
		gScreenManager->Lock();
		Screen* screen = gScreenManager->ScreenAt(0);
		if (screen != NULL) {
			display_mode mode;
			screen->GetMode(mode);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			fontSize = r5_default_font_size(fontSize, mode.virtual_width,
				mode.virtual_height);
// SPDX-SnippetEnd
		}
		gScreenManager->Unlock();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fR5LargeFontSize = fontSize;
// SPDX-SnippetEnd
		// modify settings without saving them
		const_cast<ServerFont&>(fSettings->DefaultPlainFont()).SetSize(fontSize);
		const_cast<ServerFont&>(fSettings->DefaultBoldFont()).SetSize(fontSize);
		const_cast<ServerFont&>(fSettings->DefaultFixedFont()).SetSize(fontSize);
		const_cast<menu_info&>(fSettings->MenuInfo()).font_size = fontSize;
	}

#if 1
	// Migrate old default UI control color to the new one.
	// TODO: Drop this after R1/beta6 is released!
	if (fSettings->UIColor(B_CONTROL_BACKGROUND_COLOR) == make_color(245, 245, 245)
			&& fSettings->ControlLook().IsEmpty()) {
		rgb_color newControlBackground = make_color(222, 222, 222);
		fSettings->SetUIColor(B_CONTROL_BACKGROUND_COLOR, newControlBackground);
		fSettings->SetUIColor(B_SCROLL_BAR_THUMB_COLOR, newControlBackground);
	}
#endif

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCursorManager.InitializeCursors(_R5CursorScale());
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Issue #4760: the pointer starts in the middle of the main screen, not
	// of the whole desktop (with a screen left of the main screen that was
	// the edge between them). input_server starts it at the same place
	// (InputServer::_InitKeyboardMouseStates(), client coordinates).
	{
		BRect mainFrame = fVirtualScreen.R5MainFrame();
		if (!mainFrame.IsValid() || fVirtualScreen.CountScreens() == 0)
			mainFrame = fVirtualScreen.Frame();
		BPoint center((int32)((mainFrame.left + mainFrame.right + 1) / 2),
			(int32)((mainFrame.top + mainFrame.bottom + 1) / 2));
		fVirtualScreen.HWInterface()->MoveCursorTo(center.x, center.y);
		fLastMousePosition = center;
	}
// SPDX-SnippetEnd

#if TEST_MODE
	gInputManager->AddStream(new InputServerStream);
#endif

	fEventDispatcher.SetDesktop(this);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fShown) {
		EventStream* stream = fVirtualScreen.HWInterface()->CreateEventStream();
		if (stream == NULL)
			stream = gInputManager->GetStream();
		fEventDispatcher.SetTo(stream);
		if (fEventDispatcher.InitCheck() != B_OK)
			_LaunchInputServer();
	}
// SPDX-SnippetEnd

	fEventDispatcher.SetHWInterface(fVirtualScreen.HWInterface());

	fEventDispatcher.SetMouseFilter(new MouseFilter(this));
	fEventDispatcher.SetKeyboardFilter(new KeyboardFilter(this));

	// draw the background

	fScreenRegion = fVirtualScreen.Frame();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4 (docs/DISPLAY-CORE.md): with more than one screen, only the
	// screens; not the empty corner of their bounding rectangle.
	if (fVirtualScreen.CountScreens() > 1)
		fVirtualScreen.GetScreenRegion(fScreenRegion);
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11: the compositor, on by default. With gpu_compositor false, in
	// safe mode, or when no Vulkan device starts, the desktop is the CPU
	// mode.
	fCompositor = Compositor::Create(this, fVirtualScreen.HWInterface(),
		!fShown);
	// M11 step 4: the window effects from the appearance file
	if (fCompositor != NULL) {
		fCompositor->SetInitialEffects(fSettings->WindowEffects(),
			fSettings->WindowEffectStrength());
		fCompositor->SetDarkGlass(
			fSettings->UIColor(B_PANEL_BACKGROUND_COLOR).IsDark());
	}
	// Display scaling: no window exists yet.
	_R5AdoptScale();
// SPDX-SnippetEnd

	BRegion stillAvailableOnScreen;
	_RebuildClippingForAllWindows(stillAvailableOnScreen);
	_SetBackground(stillAvailableOnScreen);

	SetCursor(NULL);
		// this will set the default cursor

	if (fShown)
		fVirtualScreen.HWInterface()->SetCursorVisible(true);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_R5AdoptHDR();
// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
Desktop::_EnsureOffscreenTarget(BRect frame)
{
	int32 width = max_c(frame.IntegerWidth() + 1, 1);
	int32 height = max_c(frame.IntegerHeight() + 1, 1);
	if (fOffscreenBitmap.IsSet() && fOffscreenHW.IsSet()
		&& fOffscreenEngine.IsSet()
		&& fOffscreenBitmap->Width() == width
		&& fOffscreenBitmap->Height() == height) {
		return B_OK;
	}

	BReference<UtilityBitmap> bitmap(
		new(std::nothrow) UtilityBitmap(BRect(0, 0, width - 1, height - 1),
			B_RGB32, 0),
		true);
	if (!bitmap.IsSet() || !bitmap->IsValid())
		return B_NO_MEMORY;
	memset(bitmap->Bits(), 0, bitmap->BitsLength());

	ObjectDeleter<BitmapHWInterface> hw(
		new(std::nothrow) BitmapHWInterface(bitmap.Get()));
	if (!hw.IsSet() || hw->Initialize() != B_OK)
		return B_NO_MEMORY;

	ObjectDeleter<DrawingEngine> engine(hw->CreateDrawingEngine());
	if (!engine.IsSet())
		return B_NO_MEMORY;

	fOffscreenEngine.SetTo(engine.Detach());
	fOffscreenHW.SetTo(hw.Detach());
	fOffscreenBitmap = bitmap;
	return B_OK;
}


void
Desktop::_RebindWindowsToScreen(::HWInterface* interface)
{
	ASSERT_MULTI_WRITE_LOCKED(fWindowLock);
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->GetDrawingEngine() != NULL)
			window->GetDrawingEngine()->SetHWInterface(interface);
	}
}


status_t
Desktop::Deactivate()
{
	if (!fShown)
		return B_OK;

	// Allocate the offscreen target before detaching input so an OOM failure
	// cannot leave the shown desktop without keyboard or mouse.
	{
		AutoWriteLocker windowLock(fWindowLock);
		if (!fShown)
			return B_OK;
		status_t status = _EnsureOffscreenTarget(
			fVirtualScreen.R5RealFrame());
		if (status != B_OK)
			return status;
	}

	// Stop input delivery outside fWindowLock to avoid deadlocking with the
	// event thread.
	fEventDispatcher.SetTo(NULL);

	status_t status = B_OK;
	{
		AutoWriteLocker windowLock(fWindowLock);
		if (!fShown)
			return B_OK;

		BRect frame = fVirtualScreen.R5RealFrame();
		if (Screen* screen = fVirtualScreen.ScreenAt(0))
			screen->GetMode(fHiddenMode);

		status = _EnsureOffscreenTarget(frame);
		if (status == B_OK) {
			_SuspendDirectFrameBufferAccess();

			if (fCompositor != NULL)
				fCompositor->SetHidden(true, fOffscreenHW.Get());
			if (fCompositor == NULL || !fCompositor->IsActive())
				_RebindWindowsToScreen(fOffscreenHW.Get());

			{
				AutoWriteLocker screenLock(fScreenLock);
				fVirtualScreen.SetOffscreen(fOffscreenHW.Get(),
					fOffscreenEngine.Get(), frame);
				fShown = false;
			}

			fEventDispatcher.SetHWInterface(fOffscreenHW.Get());
		}
	}

	if (status != B_OK) {
		// Restore input if the screen resized in between and offscreen
		// allocation failed.
		EventStream* stream = gInputManager->GetStream();
		if (stream != NULL)
			fEventDispatcher.SetTo(stream);
	}
	return status;
}


status_t
Desktop::Activate()
{
	if (fShown)
		return B_OK;

	BRect screenFrame;
	BMessage r5Screens;
	{
		AutoWriteLocker windowLock(fWindowLock);
		if (fShown)
			return B_OK;

		// The client origin while hidden: (0, 0) at the first show, the
		// last layout's after a hide (VirtualScreen::R5Origin()).
		BPoint r5HiddenOrigin = fVirtualScreen.R5Origin();
		{
			AutoWriteLocker screenLock(fScreenLock);
			uint32 changedScreens = 0;
			status_t status = fVirtualScreen.SetConfiguration(*this,
				fWorkspaces[fCurrentWorkspace].StoredScreenConfiguration(),
				fWorkspaces[fCurrentWorkspace].CurrentScreenConfiguration(),
				&changedScreens);
			if (status != B_OK)
				return status;
			fShown = true;
			screenFrame = fVirtualScreen.Frame();
			fScreenRegion = screenFrame;
			if (fVirtualScreen.CountScreens() > 1)
				fVirtualScreen.GetScreenRegion(fScreenRegion);
			_R5AddScreens(r5Screens);
		}

		// More than one screen (docs/DISPLAY-CORE.md): while hidden the
		// desktop was one screen at (0, 0), and Tracker and the Deskbar
		// placed their windows on it (QEMU, 1 Dec 2026: with a screen left
		// of the main screen they landed on that screen). That was the
		// main screen: every window moves to its real place, and hears
		// B_SCREEN_CHANGED with the frame of its screen.
		// The same goes for one screen that has another mode now: after a
		// start that was the mode of Sign in, and not the person's own.
		bool newMode = false;
		if (Screen* screen = fVirtualScreen.ScreenAt(
				fVirtualScreen.R5MainIndex())) {
			display_mode mode;
			screen->GetMode(mode);
			newMode = mode.virtual_width != fHiddenMode.virtual_width
				|| mode.virtual_height != fHiddenMode.virtual_height
				|| mode.space != fHiddenMode.space;
		}
		if (newMode || fVirtualScreen.CountScreens() > 1
			|| fVirtualScreen.R5Origin() != r5HiddenOrigin)
			_R5PlaceWindowsOnShow(r5HiddenOrigin);
		// A window that was shown while the desktop was hidden and is on no
		// screen now goes to the main screen, as at ShowWindow().
		for (Window* window = fAllWindows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			if (!window->IsHidden())
				_R5PlaceOnMainScreen(window);
		}

		fEventDispatcher.SetHWInterface(fVirtualScreen.HWInterface());

		if (fCompositor != NULL && fCompositor->IsEnabled())
			fCompositor->SetHidden(false, fVirtualScreen.HWInterface());
		else
			_RebindWindowsToScreen(fVirtualScreen.HWInterface());

		BRegion stillAvailableOnScreen;
		_RebuildClippingForAllWindows(stillAvailableOnScreen);
		_SetBackground(stillAvailableOnScreen);

		if (fCompositor != NULL && fCompositor->IsActive()) {
			fCompositor->ClippingChanged();
			fCompositor->Damage(BRegion(fVirtualScreen.R5RealFrame()));
		} else {
			BRegion full(screenFrame);
			MarkDirty(full);
		}

		if (fCursor.IsSet())
			HWInterface()->SetCursor(_R5CursorFor(fCursor.Get()));
		HWInterface()->SetCursorVisible(true);
		{
			// Where the pointer is when the desktop is shown (#4760).
			BPoint cursor = fVirtualScreen.R5FromReal(
				HWInterface()->CursorPosition());
			BPoint origin = fVirtualScreen.R5Origin();
			syslog(LOG_INFO, "app_server: shown, pointer at %d,%d (client"
				" %d,%d)\n", (int)cursor.x, (int)cursor.y,
				(int)(cursor.x - origin.x), (int)(cursor.y - origin.y));
		}

		_ResumeDirectFrameBufferAccess();

		// Display scaling: while hidden, the main screen or its mode can
		// have become another one, with another choice.
		if (fCompositor != NULL) {
			if (!_R5HasWantedScales()) {
				_R5ChangeScale();
				AutoReadLocker _(fScreenLock);
				r5Screens.MakeEmpty();
				_R5AddScreens(r5Screens);
			}
		}
		_R5AdoptHDR();
	}

	// Re-acquire the input stream outside fWindowLock.
	EventStream* stream = fVirtualScreen.HWInterface()->CreateEventStream();
	if (stream == NULL)
		stream = gInputManager->GetStream();
	if (stream != NULL)
		fEventDispatcher.SetTo(stream);
	// input_server works in client coordinates. It gets the main screen
	// and every screen from the shown desktop (#4760): its own BScreen
	// asks the uid 0 desktop, which may be hidden.
	gInputManager->R5UpdateScreens(r5Screens);

	return B_OK;
}
// SPDX-SnippetEnd


/*!	\brief Send a quick (no attachments) message to all applications.

	Quite useful for notification for things like server shutdown, system
	color changes, etc.
*/
void
Desktop::BroadcastToAllApps(int32 code)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GitHub #4828: post without the lock, as BroadcastToAllWindows() does.
	// An app whose port is full may wait for a window lock, and its holder
	// for this lock (SetFocusWindow()).
	std::vector<port_id> ports;
	{
		BAutolock locker(fApplicationsLock);
		for (int32 i = fApplications.CountItems(); i-- > 0;)
			ports.push_back(fApplications.ItemAt(i)->MessagePort());
	}

	for (port_id port : ports) {
		BPrivate::LinkSender link(port);
		link.StartMessage(code);
		link.Flush();
	}
// SPDX-SnippetEnd
}


/*!	\brief Send a quick (no attachments) message to all windows.
*/
void
Desktop::BroadcastToAllWindows(int32 code)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 Ian (idumych)
// SPDX-License-Identifier: MIT
	// Post without holding the lock: a window thread waiting for it cannot
	// drain its port, and a full port would block us forever.
	std::vector<port_id> ports;
	{
		AutoReadLocker _(fWindowLock);
		for (Window* window = fAllWindows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			ports.push_back(window->ServerWindow()->MessagePort());
		}
	}

	for (port_id port : ports) {
		BPrivate::LinkSender link(port);
		link.StartMessage(code);
		link.Flush();
	}
// SPDX-SnippetEnd
}


/*!	\brief Send a message to all client applications.
*/
void
Desktop::BroadcastToAllClients(BMessage* message)
{
	BAutolock appListLock(fApplicationsLock);
	for (int32 i = fApplications.CountItems(); i-- > 0;)
		fApplications.ItemAt(i)->SendMessageToClient(message);
}


int32
Desktop::GetAllWindowTargets(DelayedMessage& message)
{
	AutoReadLocker _(fWindowLock);
	int32 count = 0;

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		message.AddTarget(window->ServerWindow()->MessagePort());
		++count;
	}

	return count;
}


int32
Desktop::GetAllAppTargets(DelayedMessage& message)
{
	BAutolock _(fApplicationsLock);

	for (int32 index = 0; index < fApplications.CountItems(); ++index)
		message.AddTarget(fApplications.ItemAt(index)->MessagePort());

	return fApplications.CountItems();
}


filter_result
Desktop::KeyEvent(uint32 what, int32 key, int32 modifiers)
{
	filter_result result = B_DISPATCH_MESSAGE;
	if (LockAllWindows()) {
		Window* window = MouseEventWindow();
		if (window == NULL)
			window = WindowAt(fLastMousePosition);

		if (window != NULL) {
			if (what == B_MODIFIERS_CHANGED)
				window->ModifiersChanged(modifiers);
		}

		if (NotifyKeyPressed(what, key, modifiers))
			result = B_SKIP_MESSAGE;

		UnlockAllWindows();
	}

	return result;
}


// #pragma mark - Mouse and cursor methods


void
Desktop::SetCursor(ServerCursor* newCursor)
{
	AutoWriteLocker _(fWindowLock);

	if (newCursor == NULL)
		newCursor = fCursorManager.GetCursor(B_CURSOR_ID_SYSTEM_DEFAULT);

	if (newCursor == fCursor)
		return;

	fCursor.SetTo(newCursor, false);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (!fManagementCursor.IsSet() && fR5TouchState == 0)
		HWInterface()->SetCursor(_R5CursorFor(newCursor));
// SPDX-SnippetEnd
}


ServerCursorReference
Desktop::Cursor() const
{
	return fCursor;
}


void
Desktop::SetManagementCursor(ServerCursor* newCursor)
{
	AutoWriteLocker _(fWindowLock);

	if (newCursor == fManagementCursor)
		return;

	fManagementCursor.SetTo(newCursor, false);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fR5TouchState == 0) {
		HWInterface()->SetCursor(_R5CursorFor(
			newCursor != NULL ? newCursor : fCursor.Get()));
	}
// SPDX-SnippetEnd
}


void
Desktop::SetLastMouseState(const BPoint& position, int32 buttons,
	Window* windowUnderMouse)
{
	// The all-window-lock is write-locked.
	fLastMousePosition = position;
	fLastMouseButtons = buttons;

	if (fLastMouseButtons == 0 && fLockedFocusWindow) {
		fLockedFocusWindow = NULL;
		if (fSettings->FocusFollowsMouse())
			SetFocusWindow(windowUnderMouse);
	}
}


void
Desktop::GetLastMouseState(BPoint* position, int32* buttons) const
{
	*position = fLastMousePosition;
	*buttons = fLastMouseButtons;
}


//	#pragma mark - Screen methods


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Stores \a mode as the one \a screen gets on \a workspace from now on, also
	after a restart. The caller has the write lock of fWindowLock.
*/
void
Desktop::_R5StoreScreenMode(int32 workspace, Screen* screen,
	const display_mode& mode)
{
	monitor_info info;
	bool hasInfo = screen->GetMonitorInfo(info) == B_OK;
	fWorkspaces[workspace].StoredScreenConfiguration().Set(screen->ID(),
		hasInfo ? &info : NULL, screen->R5RealFrame(), mode);
	StoreWorkspaceConfiguration(workspace);
}
// SPDX-SnippetEnd


status_t
Desktop::SetScreenMode(int32 workspace, int32 id, const display_mode& mode,
	bool makeDefault)
{
	AutoWriteLocker _(fWindowLock);

	if (workspace == B_CURRENT_WORKSPACE_INDEX)
		workspace = fCurrentWorkspace;

	if (workspace < 0 || workspace >= kMaxWorkspaces)
		return B_BAD_VALUE;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fShown) {
		// Hidden desktop: record the mode without touching the physical screen.
		BRect frame(0, 0, mode.virtual_width > 0 ? mode.virtual_width - 1 : 0,
			mode.virtual_height > 0 ? mode.virtual_height - 1 : 0);
		fWorkspaces[workspace].CurrentScreenConfiguration().Set(id, NULL,
			frame, mode);
		if (makeDefault) {
			fWorkspaces[workspace].StoredScreenConfiguration().Set(id, NULL,
				frame, mode);
			StoreWorkspaceConfiguration(workspace);
		}
		return B_OK;
	}
// SPDX-SnippetEnd

	Screen* screen = fVirtualScreen.ScreenByID(id);
	if (screen == NULL)
		return B_NAME_NOT_FOUND;

	// Check if the mode has actually changed

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A mode that is already there may still have to be stored: Settings tries
	// one without makeDefault, and Keep sets the same one again with it (#5951).
// SPDX-SnippetEnd
	if (workspace == fCurrentWorkspace) {
		// retrieve from current screen
		display_mode oldMode;
		screen->GetMode(oldMode);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!memcmp(&oldMode, &mode, sizeof(display_mode))) {
			if (makeDefault)
				_R5StoreScreenMode(workspace, screen, mode);
			return B_OK;
		}
// SPDX-SnippetEnd

		// Set the new one

		_SuspendDirectFrameBufferAccess();

		AutoWriteLocker locker(fScreenLock);

		status_t status = screen->SetMode(mode);
		if (status != B_OK) {
			locker.Unlock();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// trying it ended HDR
			_R5AdoptHDR();
// SPDX-SnippetEnd
			_ResumeDirectFrameBufferAccess();
			return status;
		}
	} else {
		// retrieve from settings
		screen_configuration* configuration
			= fWorkspaces[workspace].CurrentScreenConfiguration().GetByID(
				screen->ID());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (configuration != NULL
			&& !memcmp(&configuration->mode, &mode, sizeof(display_mode))) {
			if (makeDefault)
				_R5StoreScreenMode(workspace, screen, mode);
			return B_OK;
		}
// SPDX-SnippetEnd
	}

	// Update our configurations

	monitor_info info;
	bool hasInfo = screen->GetMonitorInfo(info) == B_OK;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fWorkspaces[workspace].CurrentScreenConfiguration().Set(id,
		hasInfo ? &info : NULL, screen->R5RealFrame(), mode);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (makeDefault)
		_R5StoreScreenMode(workspace, screen, mode);
// SPDX-SnippetEnd

	_ScreenChanged(screen);
	if (workspace == fCurrentWorkspace)
		_ResumeDirectFrameBufferAccess();

	return B_OK;
}


status_t
Desktop::GetScreenMode(int32 workspace, int32 id, display_mode& mode)
{
	AutoReadLocker _(fScreenLock);

	if (workspace == B_CURRENT_WORKSPACE_INDEX)
		workspace = fCurrentWorkspace;

	if (workspace < 0 || workspace >= kMaxWorkspaces)
		return B_BAD_VALUE;

	Screen* screen = fVirtualScreen.ScreenByID(id);

	if (workspace == fCurrentWorkspace) {
		// retrieve from current screen
		if (screen != NULL) {
			screen->GetMode(mode);
			return B_OK;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (!fShown) {
			screen_configuration* configuration
				= fWorkspaces[workspace].CurrentScreenConfiguration().GetByID(id);
			if (configuration != NULL) {
				mode = configuration->mode;
				return B_OK;
			}
			mode = fHiddenMode;
			return B_OK;
		}
		return B_NAME_NOT_FOUND;
// SPDX-SnippetEnd
	}

	// retrieve from settings
	screen_configuration* configuration
		= fWorkspaces[workspace].CurrentScreenConfiguration().GetByID(id);
	if (configuration == NULL && screen != NULL) {
		monitor_info info;
		bool hasInfo = (screen->GetMonitorInfo(info) == B_OK);
		configuration = fWorkspaces[workspace]
			.StoredScreenConfiguration().BestFit(screen->ID(),
				hasInfo ? &info : NULL);
	}
	if (configuration == NULL)
		return B_NAME_NOT_FOUND;

	mode = configuration->mode;
	return B_OK;
}


status_t
Desktop::GetScreenFrame(int32 workspace, int32 id, BRect& frame)
{
	AutoReadLocker _(fScreenLock);

	if (workspace == B_CURRENT_WORKSPACE_INDEX)
		workspace = fCurrentWorkspace;

	if (workspace < 0 || workspace >= kMaxWorkspaces)
		return B_BAD_VALUE;

	Screen* screen = fVirtualScreen.ScreenByID(id);

	if (workspace == fCurrentWorkspace) {
		// retrieve from current screen
		if (screen != NULL) {
			frame = screen->Frame();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Step 4: the screen's place on the desktop (the same frame
			// with one screen).
			fVirtualScreen.ScreenFrameByID(screen->ID(), frame);
// SPDX-SnippetEnd
			return B_OK;
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (!fShown) {
			screen_configuration* configuration
				= fWorkspaces[workspace].CurrentScreenConfiguration().GetByID(id);
			frame = configuration != NULL
				? fVirtualScreen.R5FromStored(configuration->frame)
				: fVirtualScreen.Frame();
			return B_OK;
		}
		return B_NAME_NOT_FOUND;
// SPDX-SnippetEnd
	}

	// retrieve from settings
	screen_configuration* configuration
		= fWorkspaces[workspace].CurrentScreenConfiguration().GetByID(id);
	if (configuration == NULL && screen != NULL) {
		monitor_info info;
		bool hasInfo = (screen->GetMonitorInfo(info) == B_OK);
		configuration = fWorkspaces[workspace]
			.StoredScreenConfiguration().BestFit(screen->ID(),
				hasInfo ? &info : NULL);
	}
	if (configuration == NULL)
		return B_NAME_NOT_FOUND;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// a configuration holds pixels (display scaling)
	frame = fVirtualScreen.R5FromStored(configuration->frame,
		screen != NULL ? screen->ID() : -1);
// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
Desktop::R5MainScreen(BRect& frame, BRect& real, r5_scale_map& map)
{
	AutoReadLocker _(fScreenLock);
	if (fVirtualScreen.CountScreens() > 0) {
		frame = fVirtualScreen.R5MainFrame();
		real = fVirtualScreen.R5RealFrameAt(fVirtualScreen.R5MainIndex());
	} else {
		// hidden: what GetScreenFrame() answers
		screen_configuration* configuration = fWorkspaces[fCurrentWorkspace]
			.CurrentScreenConfiguration().GetByID(B_MAIN_SCREEN_ID.id);
		real = configuration != NULL ? configuration->frame
			: fVirtualScreen.R5RealFrame();
		frame = fVirtualScreen.R5FromStored(real);
	}
	map.scale = fVirtualScreen.R5Scale();
	map.left = (int32)frame.left;
	map.top = (int32)frame.top;
	map.realLeft = (int32)real.left;
	map.realTop = (int32)real.top;
}
// SPDX-SnippetEnd


void
Desktop::RevertScreenModes(uint32 workspaces)
{
	if (workspaces == 0)
		return;

	AutoWriteLocker _(fWindowLock);

	for (int32 workspace = 0; workspace < kMaxWorkspaces; workspace++) {
		if ((workspaces & (1U << workspace)) == 0)
			continue;

		// Revert all screens on this workspace

		// TODO: ideally, we would know which screens to revert - this way, too
		// many of them could be reverted

		for (int32 index = 0; index < fVirtualScreen.CountScreens(); index++) {
			Screen* screen = fVirtualScreen.ScreenAt(index);
			monitor_info info;
			bool hasInfo = (screen->GetMonitorInfo(info) == B_OK);

			// retrieve configurations
			screen_configuration* stored = fWorkspaces[workspace]
				.StoredScreenConfiguration().BestFit(screen->ID(),
					hasInfo ? &info : NULL);
			screen_configuration* current = fWorkspaces[workspace]
				.CurrentScreenConfiguration().GetByID(screen->ID());

			if ((stored != NULL && current != NULL
					&& !memcmp(&stored->mode, &current->mode,
							sizeof(display_mode)))
				|| (stored == NULL && current == NULL))
				continue;

			if (stored == NULL) {
				fWorkspaces[workspace].CurrentScreenConfiguration()
					.Remove(current);

				if (workspace == fCurrentWorkspace) {
					_SuspendDirectFrameBufferAccess();
					_SetCurrentWorkspaceConfiguration();
					_ResumeDirectFrameBufferAccess();
				}
			} else
				SetScreenMode(workspace, screen->ID(), stored->mode, false);
		}
	}
}


status_t
Desktop::SetBrightness(int32 id, float brightness)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fShown)
		return B_PERMISSION_DENIED;
// SPDX-SnippetEnd
	status_t result = HWInterface()->SetBrightness(brightness);

	if (result == B_OK) {
		screen_configuration* current = fWorkspaces[0].CurrentScreenConfiguration().GetByID(id);
		if (current != NULL) {
			HWInterface()->GetBrightness(&brightness);
			current->brightness = brightness;

			// Save brightness for next boot
			fWorkspaces[0].StoredScreenConfiguration().Set(id,
				current->has_info ? &current->info : NULL, current->frame, current->mode, brightness);
			StoreWorkspaceConfiguration(0);
		}
	}

	return result;
}


status_t
Desktop::LockDirectScreen(team_id team)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fShown)
		return B_PERMISSION_DENIED;
// SPDX-SnippetEnd
	// TODO: BWindowScreens should use the same mechanism as BDirectWindow,
	// which would make this method superfluous.

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 5, decision 9: a BWindowScreen pauses the compositor. The
	// pause takes the window lock, so it comes before the direct screen
	// lock: _SetCurrentWorkspaceConfiguration() takes them the other way.
	// M11 review: a second lock of the team that holds it (two
	// BWindowScreens) nests; it neither pauses again nor locks again, so
	// the last unlock gives the screen and the pause back.
	if (fDirectScreenTeam == team
		&& fDirectScreenLock.LockingThread() == find_thread(NULL)) {
		fDirectScreenCount++;
		return B_OK;
	}
	if (fCompositor != NULL)
		fCompositor->DirectScreenChanged(true);
	// It writes to the screen itself, in ordinary colours.
	_R5PauseHDR(true);
// SPDX-SnippetEnd

	status_t status = fDirectScreenLock.LockWithTimeout(1000000L);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (status == B_OK) {
		fDirectScreenTeam = team;
		fDirectScreenCount = 1;
	} else {
		// this team does not get the screen; the compositor counts the
		// teams that hold or wait for it (M11 review)
		if (fCompositor != NULL)
			fCompositor->DirectScreenChanged(false);
		_R5PauseHDR(false);
	}
// SPDX-SnippetEnd

	return status;
}


status_t
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
Desktop::UnlockDirectScreen(team_id team, bool all)
// SPDX-SnippetEnd
{
	if (fDirectScreenTeam == team) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// M11 review: the owner is cleared before the unlock; a waiting
		// team takes the lock and sets itself, and must not be cleared.
		if (!all && --fDirectScreenCount > 0)
			return B_OK;
		fDirectScreenCount = 0;
		fDirectScreenTeam = -1;
		fDirectScreenLock.Unlock();
		if (fCompositor != NULL)
			fCompositor->DirectScreenChanged(false);
		_R5PauseHDR(false);
// SPDX-SnippetEnd
		return B_OK;
	}

	return B_PERMISSION_DENIED;
}


// #pragma mark - Workspaces methods


/*!	Changes the current workspace to the one specified by \a index.
*/
void
Desktop::SetWorkspaceAsync(int32 index, bool moveFocusWindow)
{
	BPrivate::LinkSender link(MessagePort());
	link.StartMessage(AS_ACTIVATE_WORKSPACE);
	link.Attach<int32>(index);
	link.Attach<bool>(moveFocusWindow);
	link.Flush();
}


/*!	Changes the current workspace to the one specified by \a index.
	You must not hold any window lock when calling this method.
*/
void
Desktop::SetWorkspace(int32 index, bool moveFocusWindow)
{
	LockAllWindows();
	DesktopSettings settings(this);

	if (index < 0 || index >= settings.WorkspacesCount()
		|| index == fCurrentWorkspace) {
		UnlockAllWindows();
		return;
	}

	_SetWorkspace(index, moveFocusWindow);
	UnlockAllWindows();

	_SendFakeMouseMoved();
}


status_t
Desktop::SetWorkspacesLayout(int32 newColumns, int32 newRows)
{
	int32 newCount = newColumns * newRows;
	if (newCount < 1 || newCount > kMaxWorkspaces)
		return B_BAD_VALUE;

	if (!LockAllWindows())
		return B_ERROR;

	fSettings->SetWorkspacesLayout(newColumns, newRows);

	// either update the workspaces window, or switch to
	// the last available workspace - which will update
	// the workspaces window automatically
	bool workspaceChanged = CurrentWorkspace() >= newCount;
	if (workspaceChanged)
		_SetWorkspace(newCount - 1);
	else
		_WindowChanged(NULL);

	UnlockAllWindows();

	if (workspaceChanged)
		_SendFakeMouseMoved();

	return B_OK;
}


/*!	Returns the virtual screen frame of the workspace specified by \a index.
*/
BRect
Desktop::WorkspaceFrame(int32 index) const
{
	BRect frame;
	if (index == fCurrentWorkspace)
		frame = fVirtualScreen.Frame();
	else if (index >= 0 && index < fSettings->WorkspacesCount()) {
		BMessage screenData;
		if (fSettings->WorkspacesMessage(index)->FindMessage("screen",
				&screenData) != B_OK
			|| screenData.FindRect("frame", &frame) != B_OK) {
			frame = fVirtualScreen.Frame();
		}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		else {
			// the stored frame is in pixels (display scaling)
			frame = fVirtualScreen.R5FromStored(frame);
		}
// SPDX-SnippetEnd
	}

	return frame;
}


/*!	\brief Stores the workspace configuration.
	You must hold the window lock when calling this method.
*/
void
Desktop::StoreWorkspaceConfiguration(int32 index)
{
	// Retrieve settings

	BMessage settings;
	fWorkspaces[index].StoreConfiguration(settings);

	// and store them

	fSettings->SetWorkspacesMessage(index, settings);
	fSettings->Save(kWorkspacesSettings);
}


void
Desktop::AddWorkspacesView(WorkspacesView* view)
{
	if (view->Window() == NULL || view->Window()->IsHidden())
		return;

	BAutolock _(fWorkspacesLock);

	if (!fWorkspacesViews.HasItem(view))
		fWorkspacesViews.AddItem(view);
}


void
Desktop::RemoveWorkspacesView(WorkspacesView* view)
{
	BAutolock _(fWorkspacesLock);
	fWorkspacesViews.RemoveItem(view);
}


//	#pragma mark - Methods for Window manipulation


/*!	\brief Activates or focusses the window based on the pointer position.
*/
void
Desktop::SelectWindow(Window* window)
{
	if (fSettings->ClickToFocusMouse()) {
		// Only bring the window to front when it is not the window under the
		// mouse pointer. This should result in sensible behaviour.
		if (window != fWindowUnderMouse
			|| (window == fWindowUnderMouse && window != FocusWindow()))
			ActivateWindow(window);
		else
			SetFocusWindow(window);
	} else
		ActivateWindow(window);
}


/*!	\brief Tries to move the specified window to the front of the screen,
		and make it the focus window.

	If there are any modal windows on this screen, it might not actually
	become the frontmost window, though, as modal windows stay in front
	of their subset.
*/
void
Desktop::ActivateWindow(Window* window)
{
	STRACE(("ActivateWindow(%p, %s)\n", window, window
		? window->Title() : "<none>"));

	if (window == NULL) {
		fBack = NULL;
		fFront = NULL;
		return;
	}
	if (window->Workspaces() == 0 && window->IsNormal())
		return;

	AutoWriteLocker allWindowLocker(fWindowLock);

	NotifyWindowActivated(window);

	bool windowOnOtherWorkspace = !window->InWorkspace(fCurrentWorkspace);
	if (windowOnOtherWorkspace
		&& (window->Flags() & B_NOT_ANCHORED_ON_ACTIVATE) == 0) {
		if ((window->Flags() & B_NO_WORKSPACE_ACTIVATION) == 0) {
			// Switch to the workspace on which this window is
			// (we'll take the first one that the window is on)
			uint32 workspaces = window->Workspaces();
			for (int32 i = 0; i < fSettings->WorkspacesCount(); i++) {
				uint32 workspace = workspace_to_workspaces(i);
				if (workspaces & workspace) {
					SetWorkspace(i);
					windowOnOtherWorkspace = false;
					break;
				}
			}
		} else
			return;
	}

	if (windowOnOtherWorkspace) {
		if (!window->IsNormal()) {
			// Bring a window to front that this floating window belongs to
			Window* front = _LastFocusSubsetWindow(window);
			if (front == NULL) {
				// We can't do anything about those.
				return;
			}

			ActivateWindow(front);

			if (!window->InWorkspace(fCurrentWorkspace)) {
				// This window can't be made active
				return;
			}
		} else {
			// Bring the window to the current workspace
			// TODO: what if this window is on multiple workspaces?!?
			uint32 workspaces = workspace_to_workspaces(fCurrentWorkspace);
			SetWindowWorkspaces(window, workspaces);
		}
	}

	if (window->IsMinimized()) {
		// Unlike WindowAction(), this is called from the application itself,
		// so we will just unminimize the window here.
		window->SetMinimized(false);
		ShowWindow(window);
	}

	if (window == FrontWindow()) {
		// see if there is a normal B_AVOID_FRONT window still in front of us
		Window* avoidsFront = window->NextWindow(fCurrentWorkspace);
		while (avoidsFront && avoidsFront->IsNormal()
			&& (avoidsFront->Flags() & B_AVOID_FRONT) == 0) {
			avoidsFront = avoidsFront->NextWindow(fCurrentWorkspace);
		}

		if (avoidsFront == NULL) {
			// we're already the frontmost window, we might just not have focus
			// yet
			if ((window->Flags() & B_AVOID_FOCUS) == 0)
				SetFocusWindow(window);
			return;
		}
	}

	WindowList windows(kWorkingList);
	Window* frontmost = window->Frontmost();
	const Window* lastWindowUnderMouse = fWindowUnderMouse;

	CurrentWindows().RemoveWindow(window);
	windows.AddWindow(window);
	window->MoveToTopStackLayer();

	if (frontmost != NULL && frontmost->IsModal()) {
		// all modal windows follow their subsets to the front
		// (ie. they are staying in front of them, but they are
		// not supposed to change their order because of that)

		Window* nextModal;
		for (Window* modal = frontmost; modal != NULL; modal = nextModal) {
			// get the next modal window
			nextModal = modal->NextWindow(fCurrentWorkspace);
			while (nextModal != NULL && !nextModal->IsModal()) {
				nextModal = nextModal->NextWindow(fCurrentWorkspace);
			}
			if (nextModal != NULL && !nextModal->HasInSubset(window))
				nextModal = NULL;

			CurrentWindows().RemoveWindow(modal);
			windows.AddWindow(modal);
		}
	}

	_BringWindowsToFront(windows, kWorkingList, true);

	if ((window->Flags() & B_AVOID_FOCUS) == 0)
		SetFocusWindow(window);

	bool sendFakeMouseMoved = _CheckSendFakeMouseMoved(lastWindowUnderMouse);

	allWindowLocker.Unlock();

	if (sendFakeMouseMoved)
		_SendFakeMouseMoved();
}


void
Desktop::SendWindowBehind(Window* window, Window* behindOf, bool sendStack)
{
	if (!LockAllWindows())
		return;

	Window* orgWindow = window;
	WindowStack* stack = window->GetWindowStack();
	if (sendStack && stack != NULL)
		window = stack->TopLayerWindow();

	// TODO: should the "not in current workspace" be handled anyway?
	//	(the code below would have to be changed then, though)
	if (window == BackWindow()
		|| !window->InWorkspace(fCurrentWorkspace)
		|| (behindOf != NULL && !behindOf->InWorkspace(fCurrentWorkspace))) {
		UnlockAllWindows();
		return;
	}

	// Is this a valid behindOf window?
	if (behindOf != NULL && window->HasInSubset(behindOf))
		behindOf = NULL;

	// what is currently visible of the window
	// might be dirty after the window is send to back
	BRegion dirty(window->VisibleRegion());

	Window* backmost = window->Backmost(behindOf);
	const Window* lastWindowUnderMouse = fWindowUnderMouse;

	CurrentWindows().RemoveWindow(window);
	CurrentWindows().AddWindow(window, backmost
		? backmost->NextWindow(fCurrentWorkspace) : BackWindow());

	BRegion dummy;
	_RebuildClippingForAllWindows(dummy);

	// only redraw the top layer window to avoid flicker
	if (sendStack) {
		// mark everything dirty that is no longer visible
		BRegion clean(window->VisibleRegion());
		dirty.Exclude(&clean);
		MarkDirty(dirty);
	}

	_UpdateFronts();
	if (fSettings->FocusFollowsMouse())
		SetFocusWindow(WindowAt(fLastMousePosition));
	else if (fSettings->NormalMouse())
		SetFocusWindow(NULL);

	_WindowChanged(window);

	if (sendStack && stack != NULL) {
		for (int32 i = 0; i < stack->CountWindows(); i++) {
			Window* stackWindow = stack->LayerOrder().ItemAt(i);
			if (stackWindow == window)
				continue;
			SendWindowBehind(stackWindow, behindOf, false);
		}
	}

	bool sendFakeMouseMoved = _CheckSendFakeMouseMoved(lastWindowUnderMouse);
	NotifyWindowSentBehind(orgWindow, behindOf);

	UnlockAllWindows();

	if (sendFakeMouseMoved)
		_SendFakeMouseMoved();
}


void
Desktop::ShowWindow(Window* window)
{
	if (!window->IsHidden())
		return;

	AutoWriteLocker locker(fWindowLock);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen (docs/DISPLAY-CORE.md): Tracker's desktop
	// window starts at the top left of the desktop and covers every screen,
	// so each screen shows a wallpaper (issue #4747), wherever Tracker made
	// it (it may have been made while the desktop was still hidden as one
	// screen at (0, 0), QEMU 1 Dec 2026). Tracker follows with
	// B_SCREEN_CHANGED: it sizes the window and keeps its icons on the main
	// screen.
	if (window->Feel() == kDesktopWindowFeel && fShown
		&& fVirtualScreen.CountScreens() > 1) {
		BRect mainFrame;
		BPoint desktopTop;
		{
			AutoReadLocker _(fScreenLock);
			mainFrame = fVirtualScreen.R5MainFrame();
			desktopTop = fVirtualScreen.Frame().LeftTop();
		}
		if (mainFrame.IsValid()
			&& window->Frame().LeftTop() != desktopTop) {
			window->MoveBy((int32)(desktopTop.x - window->Frame().left),
				(int32)(desktopTop.y - window->Frame().top));
			window->SetScreen(_DetermineScreenFor(window->Frame()));
			BMessage update(B_SCREEN_CHANGED);
			update.AddInt64("when", real_time_clock_usecs());
			update.AddRect("frame", mainFrame);
			update.AddInt32("mode", window->Screen() != NULL
				? window->Screen()->ColorSpace() : B_RGB32);
			window->ServerWindow()->ScreenChanged(&update);
		}
	}
	// A new window opens where its application asks (client coordinates:
	// the main screen is (0, 0)); one that would be on no screen goes to
	// the main screen (owner, 1 Dec 2026).
	if (fShown)
		_R5PlaceOnMainScreen(window);
// SPDX-SnippetEnd

	window->SetHidden(false);
	fFocusList.AddWindow(window);

	// If the window is on the current workspace, we'll show it. Special
	// handling for floating windows, as they can only be shown if their
	// subset is.
	if (window->InWorkspace(fCurrentWorkspace)
		|| (window->IsFloating() && _LastFocusSubsetWindow(window) != NULL)) {
		_ShowWindow(window, true);
		_UpdateSubsetWorkspaces(window);
		ActivateWindow(window);
	} else {
		// then we don't need to send the fake mouse event either
		_WindowChanged(window);
		return;
	}

	if (window->HasWorkspacesViews()) {
		// find workspaces views in view hierarchy
		BAutolock _(fWorkspacesLock);
		window->FindWorkspacesViews(fWorkspacesViews);
	}

	// If the mouse cursor is directly over the newly visible window,
	// we'll send a fake mouse moved message to the window, so that
	// it knows the mouse is over it.

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It would not be told apart from a mouse over nothing: a window that
	// opens elsewhere must leave the pointer of the view under it alone.
	if (WindowAt(fLastMousePosition) == window)
		_SendFakeMouseMoved(window);
	// SPDX-SnippetEnd
}


void
Desktop::HideWindow(Window* window, bool fromMinimize)
{
	if (window->IsHidden())
		return;

	if (!LockAllWindows())
		return;

	window->SetHidden(true);
	fFocusList.RemoveWindow(window);

	if (fMouseEventWindow == window) {
		// Make its decorator lose the current mouse action
		BMessage message;
		int32 viewToken;
		window->MouseUp(&message, fLastMousePosition, &viewToken);

		fMouseEventWindow = NULL;
	}

	if (fLockedFocusWindow == window) {
		// Remove the focus lock so the focus can be changed below
		fLockedFocusWindow = NULL;
	}

	if (window->InWorkspace(fCurrentWorkspace)) {
		_UpdateSubsetWorkspaces(window);
		_HideWindow(window);
		_UpdateFronts();
	} else
		_WindowChanged(window);

	if (FocusWindow() == window)
		SetFocusWindow();

	_WindowRemoved(window);

	if (window->HasWorkspacesViews()) {
		// remove workspaces views from this window
		BObjectList<WorkspacesView> list(false);
		window->FindWorkspacesViews(list);

		BAutolock _(fWorkspacesLock);

		while (WorkspacesView* view = list.RemoveItemAt(0)) {
			fWorkspacesViews.RemoveItem(view);
		}
	}

	NotifyWindowHidden(window, fromMinimize);

	UnlockAllWindows();

	if (window == fWindowUnderMouse)
		_SendFakeMouseMoved();
}


void
Desktop::MinimizeWindow(Window* window, bool minimize)
{
	if (!LockAllWindows())
		return;

	if (minimize && !window->IsHidden()) {
		HideWindow(window, true);
		window->SetMinimized(minimize);
		NotifyWindowMinimized(window, minimize);
	} else if (!minimize && window->IsHidden()) {
		ActivateWindow(window);
			// this will unminimize the window for us
		NotifyWindowMinimized(window, minimize);
	}

	UnlockAllWindows();
}


void
Desktop::MoveWindowBy(Window* window, float x, float y, int32 workspace)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen (docs/DISPLAY-CORE.md): a desktop window stays
	// at the top left of the desktop, over every screen (issue #4747).
	// Tracker may send a move it computed while the desktop was still hidden
	// as one screen at (0, 0); it can arrive after the desktop was shown
	// (QEMU, 1 Dec 2026), so app_server keeps the place itself.
	if (window->Feel() == kDesktopWindowFeel && fShown
		&& fVirtualScreen.CountScreens() > 1) {
		BPoint desktopTop;
		{
			AutoReadLocker _(fScreenLock);
			desktopTop = fVirtualScreen.Frame().LeftTop();
		}
		x = desktopTop.x - window->Frame().left;
		y = desktopTop.y - window->Frame().top;
	}
// SPDX-SnippetEnd
	if (x == 0 && y == 0)
		return;

	AutoWriteLocker _(fWindowLock);

	Window* topWindow = window->TopLayerStackWindow();
	if (topWindow != NULL)
		window = topWindow;

	if (workspace == -1)
		workspace = fCurrentWorkspace;
	if (!window->IsVisible() || workspace != fCurrentWorkspace) {
		if (workspace != fCurrentWorkspace) {
			WindowStack* stack = window->GetWindowStack();
			if (stack != NULL) {
				for (int32 s = 0; s < stack->CountWindows(); s++) {
					Window* stackWindow = stack->WindowAt(s);
					// move the window on another workspace - this doesn't
					// change it's current position
					if (stackWindow->Anchor(workspace).position
						== kInvalidWindowPosition) {
						stackWindow->Anchor(workspace).position
							= stackWindow->Frame().LeftTop();
					}

					stackWindow->Anchor(workspace).position += BPoint(x, y);
					stackWindow->SetPriorWorkspace(workspace);
					_WindowChanged(stackWindow);
				}
			}
		} else
			window->MoveBy((int32)x, (int32)y);

		NotifyWindowMoved(window);
		return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fCompositor != NULL && fCompositor->IsActive()) {
		_MoveWindowComposed(window, (int32)x, (int32)y);
		return;
	}
// SPDX-SnippetEnd

	// the dirty region starts with the visible area of the window being moved
	BRegion newDirtyRegion(window->VisibleRegion());

	// stop direct frame buffer access
	bool direct = false;
	if (window->ServerWindow()->IsDirectlyAccessing()) {
		window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);
		direct = true;
	}

	window->MoveBy((int32)x, (int32)y);

	BRegion background;
	_RebuildClippingForAllWindows(background);

	// construct the region that is possible to be blitted
	// to move the contents of the window
	BRegion copyRegion(window->VisibleRegion());
	copyRegion.OffsetBy((int32)-x, (int32)-y);
	copyRegion.IntersectWith(&newDirtyRegion);
		// newDirtyRegion == the windows old visible region

	// include the the new visible region of the window being
	// moved into the dirty region (for now)
	newDirtyRegion.Include(&window->VisibleRegion());

	// NOTE: Having all windows locked should prevent any
	// problems with locking the drawing engine here.
	if (GetDrawingEngine()->LockParallelAccess()) {
		GetDrawingEngine()->CopyRegion(&copyRegion, (int32)x, (int32)y);
		GetDrawingEngine()->UnlockParallelAccess();
	}

	// in the dirty region, exclude the parts that we
	// could move by blitting
	copyRegion.OffsetBy((int32)x, (int32)y);
	newDirtyRegion.Exclude(&copyRegion);

	MarkDirty(newDirtyRegion);
	_SetBackground(background);
	_WindowChanged(window);

	// resume direct frame buffer access
	if (direct) {
		// TODO: the clipping actually only changes when we move our window
		// off screen, or behind some other window
		window->ServerWindow()->HandleDirectConnection(
			B_DIRECT_START | B_BUFFER_MOVED | B_CLIPPING_MODIFIED);
	}

	NotifyWindowMoved(window);
}


void
Desktop::ResizeWindowBy(Window* window, float x, float y)
{
	if (x == 0 && y == 0)
		return;

	AutoWriteLocker _(fWindowLock);

	Window* topWindow = window->TopLayerStackWindow();
	if (topWindow)
		window = topWindow;

	if (!window->IsVisible()) {
		window->ResizeBy((int32)x, (int32)y, NULL);
		NotifyWindowResized(window);
		return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fCompositor != NULL && fCompositor->IsActive()) {
		_ResizeWindowComposed(window, (int32)x, (int32)y);
		return;
	}
// SPDX-SnippetEnd

	// The dirty region for the inside of the window is constructed by the window itself in
	// ResizeBy()
	BRegion newDirtyRegion;
	// Track the dirty region outside the window in case it is shrunk in "previouslyOccupiedRegion"
	BRegion previouslyOccupiedRegion(window->VisibleRegion());
	// Track the region that was drawn in previous update sessions, so we can compute the newly
	// exposed areas by excluding this from the update region.
	BRegion previousVisibleContentRegion(window->VisibleContentRegion());

	// stop direct frame buffer access
	bool direct = false;
	if (window->ServerWindow()->IsDirectlyAccessing()) {
		window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);
		direct = true;
	}

	window->ResizeBy((int32)x, (int32)y, &newDirtyRegion);

	BRegion background;
	_RebuildClippingForAllWindows(background);

	// we just care for the region outside the window
	previouslyOccupiedRegion.Exclude(&window->VisibleRegion());

	// make sure the window cannot mark stuff dirty outside
	// its visible region...
	newDirtyRegion.IntersectWith(&window->VisibleRegion());
	// ...because we do this ourselves
	newDirtyRegion.Include(&previouslyOccupiedRegion);

	// calculate old expose region as window visible region difference
	BRegion exposeRegion(previouslyOccupiedRegion);
	exposeRegion.Exclude(&window->VisibleRegion());
	// ...and new expose region as window content visible region difference
	BRegion tmp(window->VisibleContentRegion());
	tmp.Exclude(&previousVisibleContentRegion);
	exposeRegion.Include(&tmp);

	MarkDirty(newDirtyRegion, exposeRegion);
	_SetBackground(background);
	_WindowChanged(window);

	// resume direct frame buffer access
	if (direct) {
		window->ServerWindow()->HandleDirectConnection(
			B_DIRECT_START | B_BUFFER_RESIZED | B_CLIPPING_MODIFIED);
	}

	NotifyWindowResized(window);
}


void
Desktop::SetWindowOutlinesDelta(Window* window, BPoint delta)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	SetWindowOutlinesDelta(window, delta, false, false);
}


/*!	M13 step 4: whether a resize of \a window shows only its outline: its
	own B_OUTLINE_RESIZE flag, or the compositor on Lavapipe (owner, 17 Nov
	2026). Asked once when a resize starts.
*/
bool
Desktop::OutlineResize(Window* window)
{
	if ((window->Flags() & B_OUTLINE_RESIZE) != 0)
		return true;
	// two flags of the compositor, read without a lock: the mouse event
	// that starts the resize may already hold fWindowLock
	return fCompositor != NULL && fCompositor->OutlineResize()
		&& window->Decorator() != NULL;
}


//!	M13 step 4: as above; \a left and \a top: the outline grows that way.
void
Desktop::SetWindowOutlinesDelta(Window* window, BPoint delta, bool left,
	bool top)
{
// SPDX-SnippetEnd
	AutoWriteLocker _(fWindowLock);

	if (!window->IsVisible()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// review: a window hidden during the drag still ends its outline,
		// so it does not show again with one
		if (delta == B_ORIGIN) {
			BRegion ignored;
			window->SetOutlinesDelta(delta, &ignored, false, false);
		}
// SPDX-SnippetEnd
		return;
	}

	BRegion newDirtyRegion;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	window->SetOutlinesDelta(delta, &newDirtyRegion, left, top);
// SPDX-SnippetEnd

	BRegion background;
	_RebuildClippingForAllWindows(background);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M13 step 4: in the GPU mode the compositor draws the outline and has
	// every window's pixels under it (the clipping rebuild told it what
	// changed). A redraw there made the windows below, the desktop's too,
	// draw their strips on every step (QEMU on Lavapipe: draw 207 ms).
	if (fCompositor == NULL || !fCompositor->IsActive())
		MarkDirty(newDirtyRegion);
// SPDX-SnippetEnd
	_SetBackground(background);
}


bool
Desktop::SetWindowTabLocation(Window* window, float location, bool isShifting)
{
	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	bool changed = window->SetTabLocation(location, isShifting, dirty);
	if (changed)
		RebuildAndRedrawAfterWindowChange(window, dirty);

	NotifyWindowTabLocationChanged(window, location, isShifting);

	return changed;
}


bool
Desktop::SetWindowDecoratorSettings(Window* window, const BMessage& settings)
{
	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	bool changed = window->SetDecoratorSettings(settings, dirty);
	bool listenerChanged = SetDecoratorSettings(window, settings);
	if (changed || listenerChanged)
		RebuildAndRedrawAfterWindowChange(window, dirty);

	return changed;
}


void
Desktop::SetWindowWorkspaces(Window* window, uint32 workspaces)
{
	LockAllWindows();

	if (window->IsNormal() && workspaces == B_CURRENT_WORKSPACE)
		workspaces = workspace_to_workspaces(CurrentWorkspace());

	WindowStack* stack = window->GetWindowStack();
	if (stack != NULL) {
		for (int32 s = 0; s < stack->CountWindows(); s++) {
			window = stack->LayerOrder().ItemAt(s);

			uint32 oldWorkspaces = window->Workspaces();
			window->WorkspacesChanged(oldWorkspaces, workspaces);
			_ChangeWindowWorkspaces(window, oldWorkspaces, workspaces);
		}
	}
	UnlockAllWindows();
}


/*!	\brief Adds the window to the desktop.
	At this point, the window is still hidden and must be shown explicitly
	via ShowWindow().
*/
void
Desktop::AddWindow(Window *window)
{
	LockAllWindows();

	fAllWindows.AddWindow(window);
	if (!window->IsNormal())
		fSubsetWindows.AddWindow(window);

	if (window->IsNormal()) {
		if (window->Workspaces() == B_CURRENT_WORKSPACE)
			window->SetWorkspaces(workspace_to_workspaces(CurrentWorkspace()));
	} else {
		// subset windows are visible on all workspaces their subset is on
		window->SetWorkspaces(window->SubsetWorkspaces());
	}

	_ChangeWindowWorkspaces(window, 0, window->Workspaces());

	NotifyWindowAdded(window);

	UnlockAllWindows();
}


void
Desktop::RemoveWindow(Window *window)
{
	LockAllWindows();

	if (!window->IsHidden())
		HideWindow(window);

	fAllWindows.RemoveWindow(window);
	if (!window->IsNormal())
		fSubsetWindows.RemoveWindow(window);

	_ChangeWindowWorkspaces(window, window->Workspaces(), 0);

	NotifyWindowRemoved(window);

	UnlockAllWindows();

	// make sure this window won't get any events anymore

	EventDispatcher().RemoveTarget(window->EventTarget());
}


bool
Desktop::AddWindowToSubset(Window* subset, Window* window)
{
	if (!subset->AddToSubset(window))
		return false;

	_ChangeWindowWorkspaces(subset, subset->Workspaces(),
		subset->SubsetWorkspaces());
	return true;
}


void
Desktop::RemoveWindowFromSubset(Window* subset, Window* window)
{
	subset->RemoveFromSubset(window);
	_ChangeWindowWorkspaces(subset, subset->Workspaces(),
		subset->SubsetWorkspaces());
}


void
Desktop::FontsChanged(Window* window)
{
	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	window->FontsChanged(&dirty);

	RebuildAndRedrawAfterWindowChange(window, dirty);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fCursorManager.InitializeCursors(_R5CursorScale());
// SPDX-SnippetEnd
}


void
Desktop::ColorUpdated(Window* window, color_which which, rgb_color color)
{
	AutoWriteLocker _(fWindowLock);

	window->TopView()->ColorUpdated(which, color);

	switch (which) {
		case B_WINDOW_TAB_COLOR:
		case B_WINDOW_TEXT_COLOR:
		case B_WINDOW_INACTIVE_TAB_COLOR:
		case B_WINDOW_INACTIVE_TEXT_COLOR:
		case B_WINDOW_BORDER_COLOR:
		case B_WINDOW_INACTIVE_BORDER_COLOR:
			break;
		default:
			return;
	}

	BRegion dirty;
	window->ColorsChanged(&dirty);
	RebuildAndRedrawAfterWindowChange(window, dirty);
}


void
Desktop::SetWindowLook(Window* window, window_look newLook)
{
	if (window->Look() == newLook)
		return;

	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	window->SetLook(newLook, &dirty);
		// TODO: test what happens when the window
		// finds out it needs to resize itself...

	RebuildAndRedrawAfterWindowChange(window, dirty);

	NotifyWindowLookChanged(window, newLook);
}


void
Desktop::SetWindowFeel(Window* window, window_feel newFeel)
{
	if (window->Feel() == newFeel)
		return;

	LockAllWindows();

	bool wasNormal = window->IsNormal();

	window->SetFeel(newFeel);

	// move the window out of or into the subset window list as needed
	if (window->IsNormal() && !wasNormal)
		fSubsetWindows.RemoveWindow(window);
	else if (!window->IsNormal() && wasNormal)
		fSubsetWindows.AddWindow(window);

	// A normal window that was once a floating or modal window will
	// adopt the window's current workspaces

	if (!window->IsNormal()) {
		_ChangeWindowWorkspaces(window, window->Workspaces(),
			window->SubsetWorkspaces());
	}

	// make sure the window has the correct position in the window lists
	// (ie. all floating windows have to be on the top, ...)

	for (int32 i = 0; i < kMaxWorkspaces; i++) {
		if (!workspace_in_workspaces(i, window->Workspaces()))
			continue;

		bool changed = false;
		BRegion visibleBefore;
		if (i == fCurrentWorkspace && window->IsVisible())
			visibleBefore = window->VisibleRegion();

		Window* backmost = window->Backmost(_Windows(i).LastWindow(), i);
		if (backmost != NULL) {
			// check if the backmost window is really behind it
			Window* previous = window->PreviousWindow(i);
			while (previous != NULL) {
				if (previous == backmost)
					break;

				previous = previous->PreviousWindow(i);
			}

			if (previous == NULL) {
				// need to reinsert window before its backmost window
				_Windows(i).RemoveWindow(window);
				_Windows(i).AddWindow(window, backmost->NextWindow(i));
				changed = true;
			}
		}

		Window* frontmost = window->Frontmost(_Windows(i).FirstWindow(), i);
		if (frontmost != NULL) {
			// check if the frontmost window is really in front of it
			Window* next = window->NextWindow(i);
			while (next != NULL) {
				if (next == frontmost)
					break;

				next = next->NextWindow(i);
			}

			if (next == NULL) {
				// need to reinsert window behind its frontmost window
				_Windows(i).RemoveWindow(window);
				_Windows(i).AddWindow(window, frontmost);
				changed = true;
			}
		}

		if (i == fCurrentWorkspace && changed) {
			BRegion dummy;
			_RebuildClippingForAllWindows(dummy);

			// mark everything dirty that is no longer visible, or
			// is now visible and wasn't before
			BRegion visibleAfter(window->VisibleRegion());
			BRegion dirty(visibleAfter);
			dirty.Exclude(&visibleBefore);
			visibleBefore.Exclude(&visibleAfter);
			dirty.Include(&visibleBefore);

			MarkDirty(dirty);
		}
	}

	_UpdateFronts();

	if (window == FocusWindow() && !window->IsVisible())
		SetFocusWindow();

	NotifyWindowFeelChanged(window, newFeel);

	UnlockAllWindows();
}


void
Desktop::SetWindowFlags(Window *window, uint32 newFlags)
{
	if (window->Flags() == newFlags)
		return;

	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	window->SetFlags(newFlags, &dirty);
		// TODO: test what happens when the window
		// finds out it needs to resize itself...

	RebuildAndRedrawAfterWindowChange(window, dirty);
}


void
Desktop::SetWindowTitle(Window *window, const char* title)
{
	AutoWriteLocker _(fWindowLock);

	BRegion dirty;
	window->SetTitle(title, dirty);

	RebuildAndRedrawAfterWindowChange(window, dirty);
}


/*!	Returns the window under the mouse cursor.
	You need to have acquired the All Windows lock when calling this method.
*/
Window*
Desktop::WindowAt(BPoint where)
{
	for (Window* window = CurrentWindows().LastWindow(); window;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (window->IsVisible() && window->VisibleRegion().Contains(where))
			return window->StackedWindowAt(where);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// The resize margin outside a thin border is input only. It is not
		// in the visible region, so a window in front of it, checked
		// earlier in this loop, still gets the click.
		::Decorator* decorator = window->Decorator();
		if (window->IsVisible() && decorator != NULL
			&& decorator->InputMarginContains(where)) {
			// M11 fourth review: the stack's front window, as above
			Window* front = window->TopLayerStackWindow();
			return front != NULL ? front : window;
		}
// SPDX-SnippetEnd
	}

	return NULL;
}


void
Desktop::SetMouseEventWindow(Window* window)
{
	fMouseEventWindow = window;
}


void
Desktop::SetViewUnderMouse(const Window* window, int32 viewToken)
{
	fWindowUnderMouse = window;
	fViewUnderMouse = viewToken;
}


int32
Desktop::ViewUnderMouse(const Window* window)
{
	if (window != NULL && fWindowUnderMouse == window)
		return fViewUnderMouse;

	return B_NULL_TOKEN;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
bool
Desktop::R5OtherViewUnderMouse(Window* window)
{
	// While a button is down the events stay with the view that got it.
	if (window == NULL || fWindowUnderMouse != window
		|| fMouseEventWindow != NULL) {
		return false;
	}
	View* view = window->ViewAt(fLastMousePosition);
	return view != NULL && view->Token() != fViewUnderMouse;
}
// SPDX-SnippetEnd


/*!	Returns the current keyboard event target candidate - which is either the
	top-most window (in case it has the kAcceptKeyboardFocusFlag flag set), or
	the one having focus.
	The window lock must be held when calling this function.
*/
EventTarget*
Desktop::KeyboardEventTarget()
{
	// Get the top most non-hidden window
	Window* window = CurrentWindows().LastWindow();
	while (window != NULL && window->IsHidden()) {
		window = window->PreviousWindow(fCurrentWorkspace);
	}

	if (window != NULL && (window->Flags() & kAcceptKeyboardFocusFlag) != 0)
		return &window->EventTarget();

	if (FocusWindow() != NULL)
		return &FocusWindow()->EventTarget();

	return NULL;
}


/*!	Tries to set the focus to the specified \a focus window. It will make sure,
	however, that the window actually can have focus. You are allowed to pass
	in a NULL pointer for \a focus.

	Besides the B_AVOID_FOCUS flag, a modal window, or a BWindowScreen can both
	prevent it from getting focus.

	In any case, this method makes sure that there is a focus window, if there
	is any window at all, that is.
*/
void
Desktop::SetFocusWindow(Window* nextFocus)
{
	if (!LockAllWindows())
		return;

	// test for B_LOCK_WINDOW_FOCUS
	if (fLockedFocusWindow && nextFocus != fLockedFocusWindow) {
		UnlockAllWindows();
		return;
	}

	bool hasModal = _WindowHasModal(nextFocus);
	bool hasWindowScreen = false;

	if (!hasModal && nextFocus != NULL) {
		// Check whether or not a window screen is in front of the window
		// (if it has a modal, the right thing is done, anyway)
		Window* window = nextFocus;
		while (true) {
			window = window->NextWindow(fCurrentWorkspace);
			if (window == NULL || window->Feel() == kWindowScreenFeel)
				break;
		}
		if (window != NULL)
			hasWindowScreen = true;
	}

	if (nextFocus == fFocus && nextFocus != NULL && !nextFocus->IsHidden()
		&& (nextFocus->Flags() & B_AVOID_FOCUS) == 0
		&& !hasModal && !hasWindowScreen) {
		// the window that is supposed to get focus already has focus
		UnlockAllWindows();
		return;
	}

	uint32 listIndex = fCurrentWorkspace;
	WindowList* list = &_Windows(fCurrentWorkspace);
	if (!fSettings->NormalMouse()) {
		listIndex = kFocusList;
		list = &fFocusList;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The window that has the focus goes away.
	const bool closing = nextFocus == NULL && fFocus != NULL;
// SPDX-SnippetEnd
	if (nextFocus == NULL || hasModal || hasWindowScreen) {
		nextFocus = list->LastWindow();

		if (fSettings->NormalMouse()) {
			// If the last window having focus is a window that cannot make it
			// to the front, we use that as the next focus
			Window* lastFocus = fFocusList.LastWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Such a window gets the focus back from a window of its own
			// program, as from an alert, and the desktop always does. A
			// program that was started from the Deskbar menu gives it to the
			// next ordinary window (#6121).
			if (lastFocus != NULL && !lastFocus->SupportsFront()
				&& _WindowCanHaveFocus(lastFocus)
				&& (!closing || lastFocus->Feel() == kDesktopWindowFeel
					|| lastFocus->ServerWindow()->ClientTeam()
						== fFocus->ServerWindow()->ClientTeam())) {
				nextFocus = lastFocus;
			} else if (closing) {
				Window* front = nextFocus;
				while (front != NULL && (!front->SupportsFront()
						|| !_WindowCanHaveFocus(front))) {
					front = front->PreviousWindow(listIndex);
				}
				if (front != NULL)
					nextFocus = front;
			}
// SPDX-SnippetEnd
		}
	}

	// make sure no window is chosen that doesn't want focus or cannot have it
	while (nextFocus != NULL && !_WindowCanHaveFocus(nextFocus)) {
		nextFocus = nextFocus->PreviousWindow(listIndex);
	}

	if (fFocus == nextFocus) {
		// turns out the window that is supposed to get focus now already has it
		UnlockAllWindows();
		return;
	}

	team_id oldActiveApp = -1;
	team_id newActiveApp = -1;

	if (fFocus != NULL) {
		fFocus->SetFocus(false);
		oldActiveApp = fFocus->ServerWindow()->App()->ClientTeam();
	}

	fFocus = nextFocus;

	if (fFocus != NULL) {
		fFocus->SetFocus(true);
		newActiveApp = fFocus->ServerWindow()->App()->ClientTeam();

		// move current focus to the end of the focus list
		fFocusList.RemoveWindow(fFocus);
		fFocusList.AddWindow(fFocus);
	}

	if (newActiveApp == -1) {
		// make sure the cursor is visible
		HWInterface()->SetCursorVisible(true);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// M11 step 4: an inactive window's shadow is smaller (decision 8)
	if (fCompositor != NULL)
		fCompositor->ClippingChanged();
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GitHub #4828: the window lock is always taken before
	// fApplicationsLock. ServerApp::Activate() takes it for the cursor, so
	// it stays held here, as it already was in every caller.
	AutoWriteLocker windowLocker(fWindowLock);
	UnlockAllWindows();
// SPDX-SnippetEnd

	// change the "active" app if appropriate
	if (oldActiveApp == newActiveApp)
		return;

	BAutolock locker(fApplicationsLock);

	for (int32 i = 0; i < fApplications.CountItems(); i++) {
		ServerApp* app = fApplications.ItemAt(i);

		if (oldActiveApp != -1 && app->ClientTeam() == oldActiveApp)
			app->Activate(false);
		else if (newActiveApp != -1 && app->ClientTeam() == newActiveApp)
			app->Activate(true);
	}
}


void
Desktop::SetFocusLocked(const Window* window)
{
	AutoWriteLocker _(fWindowLock);

	if (window != NULL) {
		// Don't allow this to be set when no mouse buttons
		// are pressed. (BView::SetMouseEventMask() should only be called
		// from mouse hooks.)
		if (fLastMouseButtons == 0)
			return;
	}

	fLockedFocusWindow = window;
}


Window*
Desktop::FindWindowByClientToken(int32 token, team_id teamID)
{
	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->ClientToken() == token
			&& window->ServerWindow()->ClientTeam() == teamID) {
			return window;
		}
	}

	return NULL;
}


::EventTarget*
Desktop::FindTarget(BMessenger& messenger)
{
	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->EventTarget().Messenger() == messenger)
			return &window->EventTarget();
	}

	return NULL;
}


void
Desktop::MarkDirty(BRegion& dirtyRegion, BRegion& exposeRegion)
{
	if (dirtyRegion.CountRects() == 0)
		return;

	if (LockAllWindows()) {
		// send redraw messages to all windows intersecting the dirty region
		_TriggerWindowRedrawing(dirtyRegion, exposeRegion);

		UnlockAllWindows();
	}
}


void
Desktop::Redraw()
{
	BRegion dirty(fVirtualScreen.Frame());
	MarkDirty(dirty);
}


/*!	\brief Redraws the background (ie. the desktop window, if any).
*/
void
Desktop::RedrawBackground()
{
	LockAllWindows();

	BRegion redraw;

	Window* window = CurrentWindows().FirstWindow();
	if (window != NULL && window->Feel() == kDesktopWindowFeel) {
		redraw = window->VisibleContentRegion();

		// look for desktop background view, and update its background color
		// TODO: is there a better way to do this?
		View* view = window->TopView();
		if (view != NULL)
			view = view->FirstChild();

		while (view != NULL) {
			if (view->IsDesktopBackground()) {
				view->SetViewColor(fWorkspaces[fCurrentWorkspace].Color());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// Tracker has one such view per screen (issue #4747); each
				// takes the colour. Haiku stopped at the first.
// SPDX-SnippetEnd
			}
			view = view->NextSibling();
		}

		window->ProcessDirtyRegion(redraw);
	} else {
		redraw = BackgroundRegion();
		fBackgroundRegion.MakeEmpty();
		_SetBackground(redraw);
	}

	_WindowChanged(NULL);
		// update workspaces view as well

	UnlockAllWindows();
}


bool
Desktop::ReloadDecor(DecorAddOn* oldDecor)
{
	AutoWriteLocker _(fWindowLock);

	bool returnValue = true;

	if (oldDecor != NULL) {
		const DesktopListenerList* oldListeners
			= &oldDecor->GetDesktopListeners();
		for (int i = 0; i < oldListeners->CountItems(); i++)
			UnregisterListener(oldListeners->ItemAt(i));
	}

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		BRegion oldBorder;
		window->GetBorderRegion(&oldBorder);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// the round corners of the decorator before: with a square one they
		// lie inside the window and are drawn (QEMU, 22 Nov 2026)
		window_outline outline;
		window->GetOutline(&outline,
			fCompositor != NULL && fCompositor->IsActive());
		oldBorder.Include(&outline.cut);
		oldBorder.Include(&outline.rim);
// SPDX-SnippetEnd

		if (!window->ReloadDecor()) {
			// prevent unloading previous add-on
			returnValue = false;
		}

		BRegion border;
		window->GetBorderRegion(&border);

		border.Include(&oldBorder);
		RebuildAndRedrawAfterWindowChange(window, border);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// GPU mode: the whole window is composed again, with its shadow,
		// as for set_window_corner_radius() (ServerApp): a round outline
		// that became square kept the old picture in its corners (QEMU,
		// 22 Nov 2026)
		if (fCompositor != NULL && fCompositor->IsActive()
			&& window->IsVisible()) {
			BRect reach = border.Frame() | window->Frame();
			reach.InsetBy(-R5_WINDOW_CORNER_MAX_RADIUS,
				-R5_WINDOW_CORNER_MAX_RADIUS);
			fCompositor->DamageLogical(BRegion(reach));
		}
// SPDX-SnippetEnd
	}

	// register new listeners
	const DesktopListenerList& newListeners
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		= gDecorManager.GetDesktopListeners(this);
// SPDX-SnippetEnd
	for (int i = 0; i < newListeners.CountItems(); i++)
 		RegisterListener(newListeners.ItemAt(i));

 	return returnValue;
}


void
Desktop::MinimizeApplication(team_id team)
{
	AutoWriteLocker locker(fWindowLock);

	// Just minimize all windows of that application

	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->ClientTeam() != team)
			continue;

		window->ServerWindow()->NotifyMinimize(true);
	}
}


void
Desktop::BringApplicationToFront(team_id team)
{
	AutoWriteLocker locker(fWindowLock);

	// TODO: for now, just maximize all windows of that application
	// TODO: have the ability to lock the current workspace

	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->ClientTeam() != team)
			continue;

		window->ServerWindow()->NotifyMinimize(false);
	}
}


void
Desktop::WindowAction(int32 windowToken, int32 action)
{
	if (action != B_MINIMIZE_WINDOW && action != B_BRING_TO_FRONT)
		return;

	LockAllWindows();

	::ServerWindow* serverWindow;
	Window* window;
	if (BPrivate::gDefaultTokens.GetToken(windowToken,
			B_SERVER_TOKEN, (void**)&serverWindow) != B_OK
		|| (window = serverWindow->Window()) == NULL) {
		UnlockAllWindows();
		return;
	}

	if (action == B_BRING_TO_FRONT && !window->IsMinimized()) {
		// the window is visible, we just need to make it the front window
		ActivateWindow(window);
	} else {
		// if not, ask the window if it wants to be unminimized
		serverWindow->NotifyMinimize(action == B_MINIMIZE_WINDOW);
	}

	UnlockAllWindows();
}


void
Desktop::WriteWindowList(team_id team, BPrivate::LinkSender& sender)
{
	AutoWriteLocker locker(fWindowLock);

	// compute the number of windows

	int32 count = 0;

	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (team < B_OK || window->ServerWindow()->ClientTeam() == team)
			count++;
	}

	// write list

	sender.StartMessage(B_OK);
	sender.Attach<int32>(count);

	// first write the windows of the current workspace correctly ordered
	for (Window *window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (team >= B_OK && window->ServerWindow()->ClientTeam() != team)
			continue;

		sender.Attach<int32>(window->ServerWindow()->ServerToken());
	}

	// then write all the other windows
	for (Window *window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if ((team >= B_OK && window->ServerWindow()->ClientTeam() != team)
			|| window->InWorkspace(fCurrentWorkspace))
			continue;

		sender.Attach<int32>(window->ServerWindow()->ServerToken());
	}

	sender.Flush();
}


void
Desktop::WriteWindowInfo(int32 serverToken, BPrivate::LinkSender& sender)
{
	AutoWriteLocker locker(fWindowLock);
	PthreadMutexLocker tokenLocker(BPrivate::gDefaultTokens.GetLock());

	::ServerWindow* window;
	if (BPrivate::gDefaultTokens.GetToken(serverToken,
			B_SERVER_TOKEN, (void**)&window) != B_OK) {
		sender.StartMessage(B_ENTRY_NOT_FOUND);
		sender.Flush();
		return;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The token is there before the window is: its Init() may still be running
	// in the application's thread, or may have failed.
	if (window->Window() == NULL) {
		sender.StartMessage(B_ENTRY_NOT_FOUND);
		sender.Flush();
		return;
	}
	// SPDX-SnippetEnd

	window_info info;
	window->GetInfo(info);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Client coordinates: the main screen is (0, 0).
	if (window->Window() != NULL && !window->Window()->IsOffscreenWindow()) {
		BPoint origin = fVirtualScreen.R5Origin();
		info.window_left -= (int32)origin.x;
		info.window_right -= (int32)origin.x;
		info.window_top -= (int32)origin.y;
		info.window_bottom -= (int32)origin.y;
	}
// SPDX-SnippetEnd

	float tabSize = 0.0;
	float borderSize = 0.0;
	::Window* tmp = window->Window();
	if (tmp) {
		BMessage message;
		if (tmp->GetDecoratorSettings(&message)) {
			BRect tabFrame;
			message.FindRect("tab frame", &tabFrame);
			tabSize = tabFrame.bottom - tabFrame.top;
			message.FindFloat("border width", &borderSize);
		}
	}

	int32 length = window->Title() ? strlen(window->Title()) : 0;

	sender.StartMessage(B_OK);
	sender.Attach<int32>(sizeof(client_window_info) + length + 1);
	sender.Attach(&info, sizeof(window_info));
	sender.Attach<float>(tabSize);
	sender.Attach<float>(borderSize);

	if (length > 0)
		sender.Attach(window->Title(), length + 1);
	else
		sender.Attach<char>('\0');

	sender.Flush();
}


void
Desktop::WriteWindowOrder(int32 workspace, BPrivate::LinkSender& sender)
{
	LockSingleWindow();

	if (workspace < 0)
		workspace = fCurrentWorkspace;
	else if (workspace >= kMaxWorkspaces) {
		sender.StartMessage(B_BAD_VALUE);
		sender.Flush();
		UnlockSingleWindow();
		return;
	}

	int32 count = _Windows(workspace).Count();

	// write list

	sender.StartMessage(B_OK);
	sender.Attach<int32>(count);

	for (Window *window = _Windows(workspace).LastWindow(); window != NULL;
			window = window->PreviousWindow(workspace)) {
		sender.Attach<int32>(window->ServerWindow()->ServerToken());
	}

	sender.Flush();

	UnlockSingleWindow();
}


void
Desktop::WriteApplicationOrder(int32 workspace, BPrivate::LinkSender& sender)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// GitHub #4828: only the window lock. Haiku took fApplicationsLock
	// first, to count the apps, and then waited for the window lock; a
	// closing window with the focus takes them the other way around, and
	// the desktop stopped. The count was no limit either: an app that quits
	// is off that list while its windows are still here.
	std::vector<team_id> teams;

	LockSingleWindow();

	if (workspace < 0)
		workspace = fCurrentWorkspace;
	else if (workspace >= kMaxWorkspaces) {
		UnlockSingleWindow();
		sender.StartMessage(B_BAD_VALUE);
		sender.Flush();
		return;
	}

	// compute the list of applications on this workspace, each one once
	for (Window* window = _Windows(workspace).LastWindow(); window != NULL;
			window = window->PreviousWindow(workspace)) {
		team_id team = window->ServerWindow()->ClientTeam();
		if (std::find(teams.begin(), teams.end(), team) == teams.end())
			teams.push_back(team);
	}

	UnlockSingleWindow();

	// write list

	sender.StartMessage(B_OK);
	sender.Attach<int32>((int32)teams.size());

	for (team_id team : teams)
		sender.Attach<int32>(team);

	sender.Flush();
// SPDX-SnippetEnd
}


void
Desktop::_LaunchInputServer()
{
	BRoster roster;
	status_t status = roster.Launch("application/x-vnd.Be-input_server");
	if (status == B_OK || status == B_ALREADY_RUNNING)
		return;

	// Could not load input_server by signature, try well-known location

	BEntry entry;
	BPath inputServerPath;
	if (find_directory(B_SYSTEM_SERVERS_DIRECTORY, &inputServerPath) == B_OK
		&& inputServerPath.Append("input_server") == B_OK) {
		entry.SetTo(inputServerPath.Path());
	} else
		entry.SetTo("/system/servers/input_server");
	entry_ref ref;
	status_t entryStatus = entry.GetRef(&ref);
	if (entryStatus == B_OK)
		entryStatus = roster.Launch(&ref);
	if (entryStatus == B_OK || entryStatus == B_ALREADY_RUNNING) {
		syslog(LOG_ERR, "Failed to launch the input server by signature: %s!\n",
			strerror(status));
		return;
	}

	syslog(LOG_ERR, "Failed to launch the input server: %s!\n",
		strerror(entryStatus));
}


void
Desktop::_GetLooperName(char* name, size_t length)
{
	snprintf(name, length, "d:%d:%s", fUserID,
		fTargetScreen == NULL ? "baron" : fTargetScreen);
}


void
Desktop::_PrepareQuit()
{
	// let's kill all remaining applications

	fApplicationsLock.Lock();

	int32 count = fApplications.CountItems();
	for (int32 i = 0; i < count; i++) {
		ServerApp *app = fApplications.ItemAt(i);
		team_id clientTeam = app->ClientTeam();

		app->Quit();
		kill_team(clientTeam);
	}

	// wait for the last app to die
	if (count > 0) {
		acquire_sem_etc(fShutdownSemaphore, fShutdownCount, B_RELATIVE_TIMEOUT,
			250000);
	}

	fApplicationsLock.Unlock();
}


void
Desktop::_DispatchMessage(int32 code, BPrivate::LinkReceiver& link)
{
	switch (code) {
		case AS_CREATE_APP:
		{
			// Create the ServerApp to node monitor a new BApplication

			// Attached data:
			// 1) port_id - receiver port of a regular app
			// 2) port_id - client looper port - for sending messages to the
			//		client
			// 2) team_id - app's team ID
			// 3) int32 - handler token of the regular app
			// 4) char * - signature of the regular app

			// Find the necessary data
			team_id	clientTeamID = -1;
			port_id	clientLooperPort = -1;
			port_id clientReplyPort = -1;
			int32 htoken = B_NULL_TOKEN;
			char* appSignature = NULL;

			link.Read<port_id>(&clientReplyPort);
			link.Read<port_id>(&clientLooperPort);
			link.Read<team_id>(&clientTeamID);
			link.Read<int32>(&htoken);
			if (link.ReadString(&appSignature) != B_OK)
				break;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Fast user switching: verify from the kernel that both the port
			// message sender and the claimed clientTeamID belong to this
			// desktop's user (or uid 0). Prevents another person from joining
			// this desktop even if they enumerate its port via get_next_port_info.
			// BApplication sends AS_CREATE_APP as the first link message of a
			// new link, so refuse one that shares a port message with others.
			team_info clientInfo;
			bool senderAllowed = fLastSenderFirst
				&& (fLastSenderUid == 0 || fLastSenderUid == fUserID);
			bool teamAllowed = (get_team_info(clientTeamID, &clientInfo) == B_OK
				&& (clientInfo.uid == 0 || clientInfo.uid == fUserID)
				&& (fLastSenderUid == 0 || clientTeamID == fLastSenderTeam));
			if (!senderAllowed || !teamAllowed) {
				// Rare, and the only trace of why a program got no GUI
				// context (the registrar at shut down, 27 Nov 2026).
				syslog(LOG_WARNING, "app_server: desktop of uid %d refused "
					"AS_CREATE_APP from team %d (%s): first %d sender uid %d "
					"team %d, client uid %d",
					(int)fUserID, (int)clientTeamID,
					appSignature != NULL ? appSignature : "?",
					fLastSenderFirst ? 1 : 0, (int)fLastSenderUid,
					(int)fLastSenderTeam,
					get_team_info(clientTeamID, &clientInfo) == B_OK
						? (int)clientInfo.uid : -1);
				BPrivate::LinkSender reply(clientReplyPort);
				reply.StartMessage(B_PERMISSION_DENIED);
				reply.Flush();
				free(appSignature);
				break;
			}
// SPDX-SnippetEnd

			ObjectDeleter<ServerApp> app(new (std::nothrow) ServerApp(this, clientReplyPort,
				clientLooperPort, clientTeamID, htoken, appSignature));
			status_t status = B_OK;
			if (!app.IsSet())
				status = B_NO_MEMORY;
			if (status == B_OK)
				status = app->InitCheck();
			if (status == B_OK)
				status = app->Run();
			if (status == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				AppOrigin* origin = new (std::nothrow) AppOrigin;
				if (origin != NULL) {
					origin->app = app.Get();
					origin->clientReplyPort = clientReplyPort;
					origin->clientLooperPort = clientLooperPort;
					origin->clientToken = htoken;
					origin->relayReplyPort = -1;
					origin->handOff = false;
					if (!fOrigins.AddItem(origin))
						delete origin;
				}
// SPDX-SnippetEnd
				// add the new ServerApp to the known list of ServerApps
				fApplicationsLock.Lock();
				fApplications.AddItem(app.Detach());
				fApplicationsLock.Unlock();
			} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				syslog(LOG_WARNING, "app_server: desktop of uid %d: "
					"AS_CREATE_APP from team %d (%s) failed: %s", (int)fUserID,
					(int)clientTeamID, appSignature != NULL ? appSignature : "?",
					strerror(status));
// SPDX-SnippetEnd
				// if everything went well, ServerApp::Run() will notify
				// the client - but since it didn't, we do it here
				BPrivate::LinkSender reply(clientReplyPort);
				reply.StartMessage(status);
				reply.Flush();
			}

			// This is necessary because BPortLink::ReadString allocates memory
			free(appSignature);
			break;
		}

		case AS_DELETE_APP:
		{
			// Delete a ServerApp. Received only from the respective ServerApp
			// when a BApplication asks it to quit.

			// Attached Data:
			// 1) thread_id - thread ID of the ServerApp to be deleted

			thread_id thread = -1;
			if (link.Read<thread_id>(&thread) < B_OK)
				break;

			fApplicationsLock.Lock();

			// Run through the list of apps and nuke the proper one

			int32 count = fApplications.CountItems();
			ServerApp* removeApp = NULL;

			for (int32 i = 0; i < count; i++) {
				ServerApp* app = fApplications.ItemAt(i);

				if (app->Thread() == thread) {
					fApplications.RemoveItemAt(i);
					removeApp = app;
					break;
				}
			}

			fApplicationsLock.Unlock();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Fast user switching: a uid 0 program marked in B_QUIT_REQUESTED
			// goes to the shown desktop. Its ServerApp thread has stopped
			// reading the program's port (it sent this message), and the port
			// belongs to the program, so it still exists: the shown desktop
			// serves it from here on. Without this the program kept writing
			// to a port nobody read and waited for ever (registrar at shut
			// down, QEMU 25 Nov 2026).
			AppOrigin* origin = removeApp != NULL
				? _FindOrigin(removeApp) : NULL;
			if (origin != NULL) {
				if (origin->handOff && fHandoffPort >= 0) {
					BPrivate::LinkSender handOff(fHandoffPort);
					handOff.StartMessage(kMsgAdoptApp);
					handOff.Attach<port_id>(removeApp->MessagePort());
					handOff.Attach<port_id>(origin->clientReplyPort);
					handOff.Attach<port_id>(origin->clientLooperPort);
					handOff.Attach<team_id>(removeApp->ClientTeam());
					handOff.Attach<int32>(origin->clientToken);
					handOff.AttachString(removeApp->Signature());
					status_t sent = handOff.Flush(1000000);
					syslog(LOG_INFO, "app_server: hand %s (team %" B_PRId32
						") from desktop %" B_PRIu32 " to the shown desktop: %s\n",
						removeApp->Signature(), removeApp->ClientTeam(),
						(uint32)fUserID, strerror(sent));
				}
				// Replies already in the relay are still delivered; the relay
				// thread deletes the port once it is empty.
				if (origin->relayReplyPort >= 0)
					close_port(origin->relayReplyPort);
				fOrigins.RemoveItem(origin, true);
			}
// SPDX-SnippetEnd

			if (removeApp != NULL)
				removeApp->Quit(fShutdownSemaphore);

			if (fQuitting && count <= 1) {
				// wait for the last app to die
				acquire_sem_etc(fShutdownSemaphore, fShutdownCount,
					B_RELATIVE_TIMEOUT, 500000);
				PostMessage(kMsgQuitLooper);
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMsgAdoptApp:
			_AdoptApp(link);
			break;

		case kMsgHandoffSystemApps:
		{
			port_id targetPort = -1;
			if (link.Read<port_id>(&targetPort) != B_OK)
				break;
			if (fLastSenderTeam != getpid() || fQuitting || targetPort < 0
				|| targetPort == fMessagePort) {
				break;
			}
			fHandoffPort = targetPort;
			fApplicationsLock.Lock();
			for (int32 i = 0; i < fApplications.CountItems(); i++) {
				ServerApp* app = fApplications.ItemAt(i);
				team_info appTeamInfo;
				if (get_team_info(app->ClientTeam(), &appTeamInfo) != B_OK
					|| appTeamInfo.uid != 0) {
					continue;
				}
				if (!r5_is_shared_ui_service(app->Signature(),
						app->ClientTeam(), appTeamInfo)) {
					continue;
				}
				AppOrigin* origin = _FindOrigin(app);
				if (origin != NULL) {
					origin->handOff = true;
					app->PostMessage(B_QUIT_REQUESTED);
				}
			}
			fApplicationsLock.Unlock();
			break;
		}
// SPDX-SnippetEnd

		case AS_ACTIVATE_APP:
		{
			// Someone is requesting to activation of a certain app.

			// Attached data:
			// 1) port_id reply port
			// 2) team_id team

			status_t status;

			// get the parameters
			port_id replyPort;
			team_id team;
			if (link.Read(&replyPort) == B_OK
				&& link.Read(&team) == B_OK)
				status = _ActivateApp(team);
			else
				status = B_ERROR;

			// send the reply
			BPrivate::PortLink replyLink(replyPort);
			replyLink.StartMessage(status);
			replyLink.Flush();
			break;
		}

		case AS_APP_CRASHED:
		case AS_DUMP_ALLOCATOR:
		case AS_DUMP_BITMAPS:
		{
			BAutolock locker(fApplicationsLock);

			team_id team;
			if (link.Read(&team) != B_OK)
				break;

			for (int32 i = 0; i < fApplications.CountItems(); i++) {
				ServerApp* app = fApplications.ItemAt(i);

				if (app->ClientTeam() == team)
					app->PostMessage(code);
			}
			break;
		}

		case AS_EVENT_STREAM_CLOSED:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (fShown)
				_LaunchInputServer();
// SPDX-SnippetEnd
			break;

		case B_QUIT_REQUESTED:
			// We've been asked to quit, so (for now) broadcast to all
			// test apps to quit. This situation will occur only when the
			// server is compiled as a regular Be application.

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Fast user switching: a uid 0 program (such as debug_server or
			// bluetooth_server) that attached to a person's desktop does not
			// quit when that person logs out, so its ServerApp would never
			// send AS_DELETE_APP. Close that ServerApp the way a client that
			// quits does (B_QUIT_REQUESTED on its link): it sends
			// AS_DELETE_APP, is deleted below like any other, and no
			// ServerApp keeps a pointer to this Desktop. The program itself
			// keeps running, without its windows on this desktop, and
			// AS_DELETE_APP hands it to the shown desktop (fHandoffPort).
			fApplicationsLock.Lock();
			fShutdownSemaphore = create_sem(0, "desktop shutdown");
			fShutdownCount = fApplications.CountItems();
			fQuitting = true;
			for (int32 i = 0; i < fApplications.CountItems(); i++) {
				ServerApp* app = fApplications.ItemAt(i);
				team_info appTeamInfo;
				bool isForeignSystem = fUserID >= 1000
					&& get_team_info(app->ClientTeam(), &appTeamInfo) == B_OK
					&& appTeamInfo.uid == 0;
				if (isForeignSystem) {
					// Handed to the shown desktop in AS_DELETE_APP.
					AppOrigin* origin = _FindOrigin(app);
					if (origin != NULL)
						origin->handOff = true;
					app->PostMessage(B_QUIT_REQUESTED);
				} else
					app->PostMessage(AS_QUIT_APP);
			}
			fApplicationsLock.Unlock();
// SPDX-SnippetEnd

			// We now need to process the remaining AS_DELETE_APP messages.
			// We quit the looper when the last app is deleted.

			// if there are no apps to quit, shutdown directly
			if (fShutdownCount == 0)
				PostMessage(kMsgQuitLooper);

			break;

		case AS_ACTIVATE_WORKSPACE:
		{
			int32 index;
			link.Read<int32>(&index);
			if (index == -1)
				index = fPreviousWorkspace;

			bool moveFocusWindow;
			link.Read<bool>(&moveFocusWindow);

			SetWorkspace(index, moveFocusWindow);
			break;
		}

		case AS_TALK_TO_DESKTOP_LISTENER:
		{
			port_id clientReplyPort;
			if (link.Read<port_id>(&clientReplyPort) != B_OK)
				break;

			BPrivate::LinkSender reply(clientReplyPort);
			AutoWriteLocker locker(fWindowLock);
			if (MessageForListener(NULL, link, reply) != true) {
				// unhandled message, at least send an error if needed
				if (link.NeedsReply()) {
					reply.StartMessage(B_ERROR);
					reply.Flush();
				}
			}
			break;
		}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case AS_R5_SYSTEM_FONTS_CHANGED:
		{
			// a system font changed (ServerApp, #5284): every program
			// reads the fonts again and its windows follow
			BMessage clientMessage(B_FONTS_UPDATED);
			BroadcastToAllClients(&clientMessage);
			break;
		}

		case AS_R5_DEFAULT_FONTS_CHANGED:
		{
			// Display scaling (_R5AdoptScale()): the decorators, and the
			// programs as after AS_SET_MENU_INFO and AS_SET_SYSTEM_FONT. The
			// menus first: what a program measures again when its fonts
			// change can have menus in it.
			BroadcastToAllWindows(AS_SYSTEM_FONT_CHANGED);
			BMessage menus(B_MENU_INFO_UPDATED);
			BroadcastToAllClients(&menus);
			BMessage fonts(B_FONTS_UPDATED);
			BroadcastToAllClients(&fonts);
			break;
		}

		case AS_R5_HDR_ENDED:
		{
			AutoWriteLocker _(fWindowLock);
			_R5AdoptHDR();
			break;
		}

		case AS_R5_CURSOR_SCALE_CHANGED:
		{
			// the person's pointer size (ServerApp, #5670), as
			// FontsChanged() makes the cursors; the pointer shows the new
			// size at once (a view's own cursor comes back when the
			// pointer moves over it)
			{
				AutoWriteLocker _(fWindowLock);
				fCursorManager.InitializeCursors(_R5CursorScale());
			}
			SetCursor(NULL);
			break;
		}

// SPDX-SnippetEnd
		case AS_SET_UI_COLOR:
		{
			color_which which;
			rgb_color color;

			if (link.Read<color_which>(&which) == B_OK
					&& link.Read<rgb_color>(&color) == B_OK) {

				const char* colorName = ui_color_name(which);
				fPendingColors.SetColor(colorName, color);

				DelayedMessage delayed(AS_SET_UI_COLORS, DM_60HZ_DELAY);
				delayed.AddTarget(MessagePort());
				delayed.SetMerge(DM_MERGE_CANCEL);

				delayed.Attach<bool>(true);
				delayed.Flush();
			}

			break;
		}

		case AS_SET_UI_COLORS:
		{
			bool flushPendingOnly = false;

			if (link.Read<bool>(&flushPendingOnly) != B_OK
				|| (flushPendingOnly &&
						fPendingColors.CountNames(B_RGB_32_BIT_TYPE) == 0)) {
				break;
			}

			if (!flushPendingOnly) {
				// Client wants to set a color map
				color_which which = B_NO_COLOR;
				rgb_color color;

				do {
					if (link.Read<color_which>(&which) != B_OK
						|| link.Read<rgb_color>(&color) != B_OK)
						break;

					fPendingColors.SetColor(ui_color_name(which), color);
				} while (which != B_NO_COLOR);
			}

			_FlushPendingColors();
			break;
		}

		// ToDo: Remove this again. It is a message sent by the
		// invalidate_on_exit kernel debugger add-on to trigger a redraw
		// after exiting a kernel debugger session.
		case 'KDLE':
		{
			BRegion dirty;
			dirty.Include(fVirtualScreen.Frame());
			MarkDirty(dirty);
			break;
		}

		default:
			printf("Desktop %d:%s received unexpected code %" B_PRId32 "\n", 0,
				"baron", code);

			if (link.NeedsReply()) {
				// the client is now blocking and waiting for a reply!
				fLink.StartMessage(B_ERROR);
				fLink.Flush();
			}
			break;
	}
}


WindowList&
Desktop::CurrentWindows()
{
	return fWorkspaces[fCurrentWorkspace].Windows();
}


WindowList&
Desktop::AllWindows()
{
	return fAllWindows;
}


Window*
Desktop::WindowForClientLooperPort(port_id port)
{
	ASSERT_MULTI_LOCKED(fWindowLock);

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->ClientLooperPort() == port)
			return window;
	}
	return NULL;
}


WindowList&
Desktop::_Windows(int32 index)
{
	ASSERT(index >= 0 && index < kMaxWorkspaces);
	return fWorkspaces[index].Windows();
}


void
Desktop::_FlushPendingColors()
{
	// Update all windows while we are holding the write lock.

	int32 count = fPendingColors.CountNames(B_RGB_32_BIT_TYPE);
	if (count == 0)
		return;

	bool changed[count];
	LockedDesktopSettings settings(this);
	settings.SetUIColors(fPendingColors, &changed[0]);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// dark glass follows the panel colour (the compositor's thread does not
	// read the settings). #6044: before the programs draw in the new colours
	if (fCompositor != NULL) {
		fCompositor->SetDarkGlass(
			settings.UIColor(B_PANEL_BACKGROUND_COLOR).IsDark());
	}
// SPDX-SnippetEnd

	int32 index = 0;
	char* name = NULL;
	type_code type = B_RGB_32_BIT_TYPE;
	rgb_color color;
	color_which which = B_NO_COLOR;
	BMessage clientMessage(B_COLORS_UPDATED);

	while (fPendingColors.GetInfo(type, index, &name, &type) == B_OK) {
		which = which_ui_color(name);
		if (which == B_NO_COLOR || fPendingColors.FindColor(name,
				&color) != B_OK || !changed[index]) {
			++index;
			continue;
		}

		for (Window* window = fAllWindows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			ColorUpdated(window, which, color);
		}

		// Ensure client only gets list of changed colors
		clientMessage.AddColor(name, color);
		++index;
	}

	// Notify client applications
	BroadcastToAllClients(&clientMessage);

	fPendingColors.MakeEmpty();
}


void
Desktop::_UpdateFloating(int32 previousWorkspace, int32 nextWorkspace,
	Window* mouseEventWindow)
{
	if (previousWorkspace == -1)
		previousWorkspace = fCurrentWorkspace;
	if (nextWorkspace == -1)
		nextWorkspace = previousWorkspace;

	for (Window* floating = fSubsetWindows.FirstWindow(); floating != NULL;
			floating = floating->NextWindow(kSubsetList)) {
		// we only care about app/subset floating windows
		if (floating->Feel() != B_FLOATING_SUBSET_WINDOW_FEEL
			&& floating->Feel() != B_FLOATING_APP_WINDOW_FEEL)
			continue;

		if (fFront != NULL && fFront->IsNormal()
			&& floating->HasInSubset(fFront)) {
			// is now visible
			if (_Windows(previousWorkspace).HasWindow(floating)
				&& previousWorkspace != nextWorkspace
				&& !floating->InSubsetWorkspace(previousWorkspace)) {
				// but no longer on the previous workspace
				_Windows(previousWorkspace).RemoveWindow(floating);
				floating->SetCurrentWorkspace(-1);
			}

			if (!_Windows(nextWorkspace).HasWindow(floating)) {
				// but wasn't before
				_Windows(nextWorkspace).AddWindow(floating,
					floating->Frontmost(_Windows(nextWorkspace).FirstWindow(),
					nextWorkspace));
				floating->SetCurrentWorkspace(nextWorkspace);
				if (mouseEventWindow != fFront)
					_ShowWindow(floating);

				// TODO: put the floating last in the floating window list to
				// preserve the on screen window order
			}
		} else if (_Windows(previousWorkspace).HasWindow(floating)
			&& !floating->InSubsetWorkspace(previousWorkspace)) {
			// was visible, but is no longer

			_Windows(previousWorkspace).RemoveWindow(floating);
			floating->SetCurrentWorkspace(-1);
			_HideWindow(floating);

			if (FocusWindow() == floating)
				SetFocusWindow();
		}
	}
}


/*!	Search the visible windows for a valid back window
	(only desktop windows can't be back windows)
*/
void
Desktop::_UpdateBack()
{
	fBack = NULL;

	for (Window* window = CurrentWindows().FirstWindow(); window != NULL;
			window = window->NextWindow(fCurrentWorkspace)) {
		if (window->IsHidden() || window->Feel() == kDesktopWindowFeel)
			continue;

		fBack = window;
		break;
	}
}


/*!	Search the visible windows for a valid front window
	(only normal and modal windows can be front windows)

	The only place where you don't want to update floating windows is
	during a workspace change - because then you'll call _UpdateFloating()
	yourself.
*/
void
Desktop::_UpdateFront(bool updateFloating)
{
	fFront = NULL;

	for (Window* window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (window->IsHidden() || window->IsFloating()
			|| !window->SupportsFront())
			continue;

		fFront = window;
		break;
	}

	if (updateFloating)
		_UpdateFloating();
}


void
Desktop::_UpdateFronts(bool updateFloating)
{
	_UpdateBack();
	_UpdateFront(updateFloating);
}


bool
Desktop::_WindowHasModal(Window* window) const
{
	if (window == NULL)
		return false;

	for (Window* modal = fSubsetWindows.FirstWindow(); modal != NULL;
			modal = modal->NextWindow(kSubsetList)) {
		// only visible modal windows count
		if (!modal->IsModal() || modal->IsHidden())
			continue;

		if (modal->HasInSubset(window))
			return true;
	}

	return false;
}


/*!	Determines whether or not the specified \a window can have focus at all.
*/
bool
Desktop::_WindowCanHaveFocus(Window* window) const
{
	return window != NULL
		&& window->InWorkspace(fCurrentWorkspace)
		&& (window->Flags() & B_AVOID_FOCUS) == 0
		&& !_WindowHasModal(window)
		&& !window->IsHidden();
}


/*!	You must at least hold a single window lock when calling this method.
*/
void
Desktop::_WindowChanged(Window* window)
{
	ASSERT_MULTI_LOCKED(fWindowLock);

	BAutolock _(fWorkspacesLock);

	for (uint32 i = fWorkspacesViews.CountItems(); i-- > 0;) {
		WorkspacesView* view = fWorkspacesViews.ItemAt(i);
		view->WindowChanged(window);
	}
}


/*!	You must at least hold a single window lock when calling this method.
*/
void
Desktop::_WindowRemoved(Window* window)
{
	ASSERT_MULTI_LOCKED(fWindowLock);

	BAutolock _(fWorkspacesLock);

	for (uint32 i = fWorkspacesViews.CountItems(); i-- > 0;) {
		WorkspacesView* view = fWorkspacesViews.ItemAt(i);
		view->WindowRemoved(window);
	}
}


/*!	Shows the window on the screen - it does this independently of the
	Window::IsHidden() state.
*/
void
Desktop::_ShowWindow(Window* window, bool affectsOtherWindows)
{
	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);
	_WindowChanged(window);

	BRegion dirty(window->VisibleRegion());

	if (!affectsOtherWindows) {
		// everything that is now visible in the
		// window needs a redraw, but other windows
		// are not affected, we can call ProcessDirtyRegion()
		// of the window, and don't have to use MarkDirty()
		window->ProcessDirtyRegion(dirty);
	} else
		MarkDirty(dirty);

	if (window->ServerWindow()->HasDirectFrameBufferAccess()) {
		window->ServerWindow()->HandleDirectConnection(
			B_DIRECT_START | B_BUFFER_RESET);
	}
}


/*!	Hides the window from the screen - it does this independently of the
	Window::IsHidden() state.
*/
void
Desktop::_HideWindow(Window* window)
{
	if (window->ServerWindow()->IsDirectlyAccessing())
		window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);

	// after rebuilding the clipping,
	// this window will not have a visible
	// region anymore, so we need to remember
	// it now
	// (actually that's not true, since
	// hidden windows are excluded from the
	// clipping calculation, but anyways)
	BRegion dirty(window->VisibleRegion());

	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);
	_WindowChanged(window);

	MarkDirty(dirty);
}


/*!	Updates the workspaces of all subset windows with regard to the
	specified window.
	If newIndex is not -1, it will move all subset windows that belong to
	the specified window to the new workspace; this form is only called by
	SetWorkspace().
*/
void
Desktop::_UpdateSubsetWorkspaces(Window* window, int32 previousIndex,
	int32 newIndex)
{
	STRACE(("_UpdateSubsetWorkspaces(window %p, %s)\n", window,
		window->Title()));

	// if the window is hidden, the subset windows are up-to-date already
	if (!window->IsNormal() || window->IsHidden())
		return;

	for (Window* subset = fSubsetWindows.FirstWindow(); subset != NULL;
			subset = subset->NextWindow(kSubsetList)) {
		if (subset->Feel() == B_MODAL_ALL_WINDOW_FEEL
			|| subset->Feel() == B_FLOATING_ALL_WINDOW_FEEL) {
			// These windows are always visible on all workspaces,
			// no need to update them.
			continue;
		}

		if (subset->IsFloating()) {
			// Floating windows are inserted and removed to the current
			// workspace as the need arises - they are not handled here
			// but in _UpdateFront()
			continue;
		}

		if (subset->HasInSubset(window)) {
			// adopt the workspace change
			SetWindowWorkspaces(subset, subset->SubsetWorkspaces());
		}
	}
}


/*!	\brief Adds or removes the window to or from the workspaces it's on.
*/
void
Desktop::_ChangeWindowWorkspaces(Window* window, uint32 oldWorkspaces,
	uint32 newWorkspaces)
{
	if (oldWorkspaces == newWorkspaces)
		return;

	// apply changes to the workspaces' window lists

	LockAllWindows();

	// NOTE: we bypass the anchor-mechanism by intention when switching
	// the workspace programmatically.

	for (int32 i = 0; i < kMaxWorkspaces; i++) {
		if (workspace_in_workspaces(i, oldWorkspaces)) {
			// window is on this workspace, is it anymore?
			if (!workspace_in_workspaces(i, newWorkspaces)) {
				_Windows(i).RemoveWindow(window);
				if (fLastWorkspaceFocus[i] == window)
					fLastWorkspaceFocus[i] = NULL;

				if (i == CurrentWorkspace()) {
					// remove its appearance from the current workspace
					window->SetCurrentWorkspace(-1);

					if (!window->IsHidden())
						_HideWindow(window);
				}
			}
		} else {
			// window was not on this workspace, is it now?
			if (workspace_in_workspaces(i, newWorkspaces)) {
				_Windows(i).AddWindow(window,
					window->Frontmost(_Windows(i).FirstWindow(), i));

				if (i == CurrentWorkspace()) {
					// make the window visible in current workspace
					window->SetCurrentWorkspace(fCurrentWorkspace);

					if (!window->IsHidden()) {
						// This only affects other windows if this window has
						// floating or modal windows that need to be shown as
						// well
						// TODO: take care of this
						_ShowWindow(window, FrontWindow() == window);
					}
				}
			}
		}
	}

	// If the window is visible only on one workspace, we set it's current
	// position in that workspace (so that WorkspacesView will find us).
	int32 firstWorkspace = -1;
	for (int32 i = 0; i < kMaxWorkspaces; i++) {
		if ((newWorkspaces & (1L << i)) != 0) {
			if (firstWorkspace != -1) {
				firstWorkspace = -1;
				break;
			}
			firstWorkspace = i;
		}
	}
	if (firstWorkspace >= 0)
		window->Anchor(firstWorkspace).position = window->Frame().LeftTop();

	// take care about modals and floating windows
	_UpdateSubsetWorkspaces(window);

	NotifyWindowWorkspacesChanged(window, newWorkspaces);

	UnlockAllWindows();
}


void
Desktop::_BringWindowsToFront(WindowList& windows, int32 list, bool wereVisible)
{
	// we don't need to redraw what is currently
	// visible of the window
	BRegion clean;

	for (Window* window = windows.FirstWindow(); window != NULL;
			window = window->NextWindow(list)) {
		if (wereVisible)
			clean.Include(&window->VisibleRegion());

		CurrentWindows().AddWindow(window,
			window->Frontmost(CurrentWindows().FirstWindow(),
				fCurrentWorkspace));

		_WindowChanged(window);
	}

	BRegion dummy;
	_RebuildClippingForAllWindows(dummy);

	// redraw what became visible of the window(s)

	BRegion dirty;
	for (Window* window = windows.FirstWindow(); window != NULL;
			window = window->NextWindow(list)) {
		dirty.Include(&window->VisibleRegion());
	}

	dirty.Exclude(&clean);
	MarkDirty(dirty);

	_UpdateFront();

	if (windows.FirstWindow() == fBack || fBack == NULL)
		_UpdateBack();
}


/*!	Returns the last focussed non-hidden subset window belonging to the
	specified \a window.
*/
Window*
Desktop::_LastFocusSubsetWindow(Window* window)
{
	if (window == NULL)
		return NULL;

	for (Window* front = fFocusList.LastWindow(); front != NULL;
			front = front->PreviousWindow(kFocusList)) {
		if (front != window && !front->IsHidden()
			&& window->HasInSubset(front))
			return front;
	}

	return NULL;
}


/*!	\brief Checks whether or not a fake mouse moved message needs to be sent
	to the previous mouse window.

	You need to have the all window lock held when calling this method.
*/
bool
Desktop::_CheckSendFakeMouseMoved(const Window* lastWindowUnderMouse)
{
	Window* window = WindowAt(fLastMousePosition);
	return window != lastWindowUnderMouse;
}


/*!	\brief Sends a fake B_MOUSE_MOVED event to the window under the mouse,
		and also updates the current view under the mouse.

	This has only to be done in case the view changed without mouse movement,
	ie. because of a workspace change, a closing window, or programmatic window
	movement.

	You must not have locked any windows when calling this method.
*/
void
Desktop::_SendFakeMouseMoved(Window* window)
{
	int32 viewToken = B_NULL_TOKEN;
	EventTarget* target = NULL;

	LockAllWindows();

	if (window == NULL)
		window = WindowAt(fLastMousePosition);

	if (window != NULL) {
		BMessage message;
		window->MouseMoved(&message, fLastMousePosition, &viewToken, true,
			true);

		if (viewToken != B_NULL_TOKEN)
			target = &window->EventTarget();
	}

	if (viewToken != B_NULL_TOKEN)
		SetViewUnderMouse(window, viewToken);
	else {
		SetViewUnderMouse(NULL, B_NULL_TOKEN);
		SetCursor(NULL);
	}

	UnlockAllWindows();

	if (target != NULL)
		EventDispatcher().SendFakeMouseMoved(*target, viewToken);
}


Screen*
Desktop::_DetermineScreenFor(BRect frame)
{
	AutoReadLocker _(fScreenLock);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4: the screen with most of the area, as the TODO here asked.
	return fVirtualScreen.ScreenFor(frame);
// SPDX-SnippetEnd
}


void
Desktop::_RebuildClippingForAllWindows(BRegion& stillAvailableOnScreen)
{
	// the available region on screen starts with the entire screen area
	// each window on the screen will take a portion from that area

	// figure out what the entire screen area is
	stillAvailableOnScreen = fScreenRegion;

	// set clipping of each window
	for (Window* window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (!window->IsHidden()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			_R5SetHome(window);
			_R5SetClipping(window, stillAvailableOnScreen);
// SPDX-SnippetEnd
			window->SetScreen(_DetermineScreenFor(window->Frame()));

			if (window->ServerWindow()->IsDirectlyAccessing()) {
				window->ServerWindow()->HandleDirectConnection(
					B_DIRECT_MODIFY | B_CLIPPING_MODIFIED);
			}

			// that windows region is not available on screen anymore
			stillAvailableOnScreen.Exclude(&window->VisibleRegion());
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

	if (fCompositor != NULL)
		fCompositor->ClippingChanged();
// SPDX-SnippetEnd
}


void
Desktop::_TriggerWindowRedrawing(BRegion& dirtyRegion, BRegion& exposeRegion)
{
	// send redraw messages to all windows intersecting the dirty region
	for (Window* window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (!window->IsHidden()
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// in the GPU mode a window also draws its covered parts
			&& dirtyRegion.Intersects(window->DrawableRegion().Frame()))
// SPDX-SnippetEnd
			window->ProcessDirtyRegion(dirtyRegion, exposeRegion);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Display scaling: and the units that share the last pixels of the
		// screen with the dirty ones
		BRegion edge;
		if (!window->IsHidden() && _R5EdgeUnits(window, dirtyRegion, edge))
			window->ProcessDirtyRegion(edge, edge);
// SPDX-SnippetEnd
	}
}


void
Desktop::_SetBackground(BRegion& background)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	R5DirectAccessChanged();
// SPDX-SnippetEnd
	// NOTE: the drawing operation is carried out
	// in the clipping region rebuild, but it is
	// ok actually, because it also avoids trails on
	// moving windows

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fCompositor != NULL && fCompositor->IsActive()) {
		// The compose fills the background under the windows. If the
		// GPU mode ends, CompositorTurnedOff() forgets this region so
		// the CPU mode fills all of it.
		fBackgroundRegion = background;
		fCompositor->SetBackgroundColor(fWorkspaces[fCurrentWorkspace].Color());
		fCompositor->DamageLogical(background);
		return;
	}
// SPDX-SnippetEnd

	// remember the region not covered by any windows
	// and redraw the dirty background
	BRegion dirtyBackground(background);
	dirtyBackground.Exclude(&fBackgroundRegion);
	dirtyBackground.IntersectWith(&background);
	fBackgroundRegion = background;
	if (dirtyBackground.Frame().IsValid()) {
		if (GetDrawingEngine()->LockParallelAccess()) {
			GetDrawingEngine()->FillRegion(dirtyBackground,
				fWorkspaces[fCurrentWorkspace].Color());

			GetDrawingEngine()->UnlockParallelAccess();
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*!	GPU mode: moves a window without a blit and without redrawing the
	windows below; the compositor puts the window at its new place. Only a
	part that was at a negative screen coordinate, and so never drawn, is
	drawn now. All windows are locked.
*/
void
Desktop::_MoveWindowComposed(Window* window, int32 x, int32 y)
{
	BRegion before;
	window->GetFullRegion(&before);
	// display scaling: the units of the first pixel, before and after
	const r5_scale_map mapBefore = window->R5Map();

	bool direct = false;
	if (window->ServerWindow()->IsDirectlyAccessing()) {
		window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);
		direct = true;
	}

	window->MoveBy(x, y);

	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);

	// The part of the window that was left of or above the screen edge
	// has no pixels in the buffer yet. Scaled it has (Window::
	// _ClipToBuffer()), and a new scale draws all of the window.
	clipping_rect frame = before.FrameInt();
	const r5_scale_map map = window->R5Map();
	if ((frame.left < 0 || frame.top < 0) && mapBefore.scale == 1.0f
		&& map.scale == 1.0f) {
		BRegion wasOnScreen(BRect(mapBefore.UnitX(0), mapBefore.UnitY(0),
			32767, 32767));
		BRegion onScreen(BRect(map.UnitX(0), map.UnitY(0), 32767, 32767));
		BRegion drawn(before);
		drawn.IntersectWith(&wasOnScreen);
		drawn.OffsetBy(x, y);
		BRegion revealed;
		window->GetFullRegion(&revealed);
		revealed.IntersectWith(&onScreen);
		revealed.Exclude(&drawn);
		if (revealed.CountRects() > 0)
			window->ProcessDirtyRegion(revealed, revealed);
	}

	_WindowChanged(window);

	if (direct) {
		window->ServerWindow()->HandleDirectConnection(
			B_DIRECT_START | B_BUFFER_MOVED | B_CLIPPING_MODIFIED);
	}

	NotifyWindowMoved(window);
}


/*!	GPU mode: resizes a window. The compositor gives it a buffer of the new
	size with the old contents; the window draws its new parts. Windows
	below are not redrawn. All windows are locked.
*/
void
Desktop::_ResizeWindowComposed(Window* window, int32 x, int32 y)
{
	BRegion previousContent;
	window->GetContentRegion(&previousContent);

	bool direct = false;
	if (window->ServerWindow()->IsDirectlyAccessing()) {
		window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);
		direct = true;
	}

	BRegion dirty;
	window->ResizeBy(x, y, &dirty);

	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);

	BRegion expose;
	window->GetContentRegion(&expose);
	expose.Exclude(&previousContent);
	dirty.Include(&expose);
	dirty.IntersectWith(&window->DrawableRegion());
	if (dirty.CountRects() > 0)
		window->ProcessDirtyRegion(dirty, expose);

	_WindowChanged(window);

	if (direct) {
		window->ServerWindow()->HandleDirectConnection(
			B_DIRECT_START | B_BUFFER_RESIZED | B_CLIPPING_MODIFIED);
	}

	NotifyWindowResized(window);
}


/*!	The compositor ended the GPU mode. Every window's engine draws to the
	screen again; redraw the whole desktop the CPU-mode way.
*/
void
Desktop::CompositorTurnedOff()
{
	// Painter cannot scale (docs/design/SCALING.md): the desktop goes to
	// 100 % with the GPU mode, and back with it after a pause.
	if (!_R5HasWantedScales()) {
		_R5ChangeScale();
		return;
	}

	fBackgroundRegion.MakeEmpty();
	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);
	BRegion screen(fScreenRegion);
	MarkDirty(screen);
}


//!	The size of the system's pointers on the main screen, in pixels.
float
Desktop::_R5CursorScale() const
{
	return r5_cursor_scale(fSettings->DefaultBoldFont().Size() / 12.0f,
		fUserID) * fVirtualScreen.R5Scale();
}


/*!	Display scaling: a window has a grid of its own, so the first and the
	last pixel of a screen can lie in a unit of the window that is one
	outside the screen's units. Those next to \a region. False at 100 %, and
	for a window that is all on the screen.
*/
bool
Desktop::_R5EdgeUnits(Window* window, const BRegion& region,
	BRegion& edge) const
{
	if (!fVirtualScreen.R5IsScaled() || region.CountRects() == 0)
		return false;
	BRegion outside;
	window->GetFullRegion(&outside);
	outside.Exclude(&fScreenRegion);
	if (outside.CountRects() == 0)
		return false;
	for (int32 i = 0; i < region.CountRects(); i++) {
		clipping_rect rect = region.RectAtInt(i);
		rect.left--;
		rect.top--;
		rect.right++;
		rect.bottom++;
		edge.Include(rect);
	}
	edge.IntersectWith(&outside);
	return edge.CountRects() > 0;
}


//!	Window::SetClipping(), with the units _R5EdgeUnits() adds.
void
Desktop::_R5SetClipping(Window* window, BRegion& available) const
{
	BRegion edge;
	if (_R5EdgeUnits(window, available, edge)) {
		edge.Include(&available);
		window->SetClipping(&edge);
	} else
		window->SetClipping(&available);
}


//!	Display scaling: what the choice and the recommended step depend on.
/*static*/ void
Desktop::_R5ReadScreen(Screen* screen, scaled_screen& info)
{
	r5_screen_key(screen, info.key, sizeof(info.key));
	if (info.key[0] == '\0') {
		snprintf(info.key, sizeof(info.key), "screen-%" B_PRId32,
			(int32)screen->ID());
	}
	BRect frame = screen->R5RealFrame();
	info.width = frame.IntegerWidth() + 1;
	info.height = frame.IntegerHeight() + 1;
	monitor_info monitor;
	bool hasMonitor = screen->GetMonitorInfo(monitor) == B_OK;
	info.cmWidth = hasMonitor ? monitor.width : 0;
	info.cmHeight = hasMonitor ? monitor.height : 0;
}


/*!	The screen with that id, as the programs count them, and the scale it has
	now. A hidden desktop has no screens and answers for the main one. The
	windows are locked.
*/
bool
Desktop::_R5FindScreen(int32 clientID, scaled_screen& info, float& scale,
	bool& isMain)
{
	AutoReadLocker _(fScreenLock);
	if (fVirtualScreen.CountScreens() == 0) {
		info = fR5MainScreen;
		scale = fVirtualScreen.R5Scale();
		isMain = true;
		return true;
	}
	Screen* screen = fVirtualScreen.ScreenByExactID(
		fVirtualScreen.R5ClientScreenID(clientID));
	if (screen == NULL)
		return false;
	_R5ReadScreen(screen, info);
	scale = fVirtualScreen.R5ScaleByID(screen->ID());
	isMain = screen == fVirtualScreen.ScreenAt(fVirtualScreen.R5MainIndex());
	return true;
}


/*!	The person's choice for a screen, in percent, as far as its mode has room
	for it, or what r5_scale_without_choice() says.
*/
int32
Desktop::_R5ChosenScale(const scaled_screen& screen) const
{
	int32 percent = fSettings->ScreenScale(screen.key);
	if (percent == 0) {
		percent = r5_scale_without_choice(r5_scale_recommended(screen.width,
			screen.height, screen.cmWidth, screen.cmHeight));
	}
	return r5_scale_largest_fit(screen.width, screen.height, percent);
}


/*!	The scale of every screen (VirtualScreen::SetR5Scales()): the person's
	choices where the compositor can draw them now, 1 where it cannot. It is
	told the largest. All windows locked.
*/
void
Desktop::_R5WantedScales(std::vector<float>& scales, float& main)
{
	int32 count = fVirtualScreen.CountScreens();
	int32 mainIndex = fVirtualScreen.R5MainIndex();
	scales.assign(count, 1.0f);
	main = 1.0f;
	float largest = 1.0f;
	for (int32 i = 0; i < count; i++) {
		scaled_screen info;
		_R5ReadScreen(fVirtualScreen.ScreenAt(i), info);
		if (i == mainIndex)
			fR5MainScreen = info;
		// one whose monitor is unplugged is not on the desktop
		if (fVirtualScreen.R5RealFrameAt(i).IsValid())
			scales[i] = _R5ChosenScale(info) / 100.0f;
		largest = max_c(largest, scales[i]);
	}
	if (count == 0) {
		// hidden: as the main screen was
		main = _R5ChosenScale(fR5MainScreen) / 100.0f;
		largest = main;
	} else
		main = scales[mainIndex];

	if (fCompositor != NULL)
		fCompositor->SetChosenScale(largest);
	if (fCompositor == NULL || fCompositor->WantedScale() == 1.0f) {
		scales.assign(count, 1.0f);
		main = 1.0f;
	}
}


bool
Desktop::_R5HasWantedScales()
{
	std::vector<float> scales;
	float main;
	_R5WantedScales(scales, main);
	return fVirtualScreen.R5HasScales(scales, main);
}


/*!	Before a window's clipping is made: the screen it is drawn for. That is
	the one with most of it, but a window that is dragged over the edge keeps
	its own until the button is up (R5SettleHomes()), so it does not change its
	size under the pointer. Tracker's desktop window lies on every screen and
	is drawn for the main one, where its icons are. A screen with another scale
	gets the window's picture resampled (Compositor::ClippingChanged()).
*/
void
Desktop::_R5SetHome(Window* window)
{
	if (!fVirtualScreen.R5IsScaled()) {
		window->SetR5Home(-1);
		return;
	}
	int32 before = window->R5Home();
	const Screen* screen;
	{
		AutoReadLocker _(fScreenLock);
		screen = window->Feel() == kDesktopWindowFeel
			? fVirtualScreen.ScreenAt(fVirtualScreen.R5MainIndex())
			: fVirtualScreen.ScreenFor(window->Frame());
		BRect frame;
		if (before >= 0 && fMouseEventWindow != NULL && fLastMouseButtons != 0
			&& fVirtualScreen.ScreenFrameByID(before, frame)
			&& frame.IsValid())
			return;
	}
	int32 home = screen != NULL ? screen->ID() : -1;
	if (home == before)
		return;
	float scaleBefore = fVirtualScreen.R5ScaleByID(before);
	window->SetR5Home(home);
	if (before < 0 || fR5TellsScreens
		|| fVirtualScreen.R5ScaleByID(home) == scaleBefore)
		return;

	// for a program that makes its own bitmaps
	BRect frame = screen->Frame();
	{
		AutoReadLocker _(fScreenLock);
		fVirtualScreen.ScreenFrameByID(home, frame);
	}
	BMessage update(B_SCREEN_CHANGED);
	update.AddInt64("when", real_time_clock_usecs());
	update.AddRect("frame", fVirtualScreen.R5ToClient(frame));
	update.AddInt32("mode", screen->ColorSpace());
	update.AddFloat("r5:scale", window->R5Map().scale);
	window->ServerWindow()->SendMessageToClient(&update);
}


void
Desktop::R5SettleHomes()
{
	if (!fVirtualScreen.R5IsScaled())
		return;
	bool moved = false;
	for (Window* window = CurrentWindows().FirstWindow();
			window != NULL && !moved;
			window = window->NextWindow(fCurrentWorkspace)) {
		if (window->IsHidden() || window->Feel() == kDesktopWindowFeel)
			continue;
		Screen* screen = _DetermineScreenFor(window->Frame());
		moved = screen != NULL && screen->ID() != window->R5Home();
	}
	if (!moved)
		return;
	BRegion background;
	_RebuildClippingForAllWindows(background);
	_SetBackground(background);
}


/*!	A system pointer is drawn for the scale of the screen it is on, a program's
	own one enlarged for it (_R5CursorFor()).
*/
void
Desktop::R5PointerMoved(BPoint where)
{
	float scale = fVirtualScreen.R5ScaleAt(where);
	if (scale == fR5PointerScale)
		return;
	fR5PointerScale = scale;
	_R5ShowCursor();
}


void
Desktop::_R5ShowCursor()
{
	ServerCursor* cursor = fManagementCursor.IsSet()
		? fManagementCursor.Get() : fCursor.Get();
	if (cursor != NULL)
		HWInterface()->SetCursor(_R5CursorFor(cursor));
}


void
Desktop::R5Touch(int32 state, BPoint where, BPoint realWhere, bool circle)
{
	if (!LockAllWindows())
		return;

	if (state == R5_TOUCH_DOWN) {
		// The arrow does not jump to the finger: it goes, and the circle
		// comes.
		atomic_set(&fR5TouchState, R5_TOUCH_UP);
		_R5ShowCursor();
		fR5PointerScale = fVirtualScreen.R5ScaleAt(where);
		HWInterface()->MoveCursorTo(realWhere.x, realWhere.y);
	}
	fR5TouchCircle = circle;
	atomic_set(&fR5TouchState, state);
	_R5ShowCursor();

	UnlockAllWindows();
}


int32
Desktop::R5TouchTarget(BPoint where, bool finger, BMessenger& _window,
	int32& _view)
{
	_view = B_NULL_TOKEN;
	if (!LockAllWindows())
		return R5_TOUCH_CONTENT;

	int32 target = R5_TOUCH_CONTENT;
	// While a button of the mouse is held it is not asked.
	Window* window = MouseEventWindow() == NULL ? WindowAt(where) : NULL;
	if (window != NULL) {
		int32 tab;
		View* view = window->ViewAt(where);
		if (view != NULL) {
			if ((view->Flags() & B_TOUCH_DRAGS) != 0)
				target = R5_TOUCH_DRAGS;

			// The view that asks, or the nearest one it is in. A slider in a
			// drawing is still a slider.
			const uint32 kAsks = B_PINCH_EVENTS | B_TOUCH_EVENTS;
			if (target == R5_TOUCH_CONTENT) {
				while (view != NULL && (view->EventMask() & kAsks) == 0)
					view = view->Parent();
			}
			if (view != NULL && (view->EventMask() & kAsks) != 0
				&& !window->HasModal()) {
				if ((view->EventMask() & B_PINCH_EVENTS) != 0)
					target |= R5_TOUCH_PINCHES;
				if (finger && (view->EventMask() & B_TOUCH_EVENTS) != 0) {
					target = R5_TOUCH_RAW;
					window->R5ActivateForTouch();
				}
				if ((target & (R5_TOUCH_PINCHES | R5_TOUCH_RAW)) != 0) {
					_window = window->EventTarget().Messenger();
					_view = view->Token();
				}
			}
		} else if (window->Decorator() != NULL
			&& window->Decorator()->RegionAt(where, tab)
				!= Decorator::REGION_NONE) {
			target = R5_TOUCH_DRAGS;
		}
	}

	UnlockAllWindows();
	return target;
}


void
Desktop::R5LeaveTouch()
{
	if (atomic_get(&fR5TouchState) == 0 || !LockAllWindows())
		return;
	atomic_set(&fR5TouchState, 0);
	_R5ShowCursor();
	UnlockAllWindows();
}


/*!	The circle around the finger, for the screen it is on; nothing once the
	finger is lifted, or when the person does not want it. Its middle is the
	hot spot.
*/
ServerCursor*
Desktop::_R5TouchCursor()
{
	// a fingertip covers some 40 units, and the circle is to be seen
	// around it
	static const float kDiameter = 48;
	static const float kHeldDiameter = 72;
	static const float kLine = 2;

	if (fR5TouchState == R5_TOUCH_UP || !fR5TouchCircle)
		return fCursorManager.GetCursor(B_CURSOR_ID_NO_CURSOR);

	float diameter = floorf((fR5TouchState == R5_TOUCH_HELD
		? kHeldDiameter : kDiameter) * fR5PointerScale / 2) * 2 + 1;
	if (fR5TouchCursor.IsSet() && fR5TouchDiameter == diameter)
		return fR5TouchCursor.Get();

	int32 size = (int32)diameter;
	int32 middle = size / 2;
	ServerCursorReference cursor(new(std::nothrow) ServerCursor(
		BRect(0, 0, size - 1, size - 1), B_RGBA32, 0,
		BPoint(middle, middle)), true);
	if (!cursor.IsSet() || !cursor->IsValid())
		return fCursorManager.GetCursor(B_CURSOR_ID_NO_CURSOR);

	float radius = diameter / 2;
	float inner = radius - kLine * fR5PointerScale;
	for (int32 y = 0; y < size; y++) {
		uint8* pixel = cursor->Bits() + y * cursor->BytesPerRow();
		for (int32 x = 0; x < size; x++, pixel += 4) {
			// how much of the pixel is in the circle, and in the line
			float distance = hypotf(x - middle, y - middle);
			float circle = max_c(0.0f, min_c(1.0f, radius - distance));
			float line = max_c(0.0f, min_c(1.0f, distance - inner + 0.5f));
			float alpha = circle * (0.25f + 0.5f * line);
			// a cursor's pixels are premultiplied, for HWInterface and
			// for the display's own pointer
			pixel[0] = (uint8)(alpha * 255 + 0.5f);
			pixel[1] = (uint8)(alpha * 132 + 0.5f);
			pixel[2] = 0;
			pixel[3] = (uint8)(alpha * 255 + 0.5f);
		}
	}

	fR5TouchCursor = cursor;
	fR5TouchDiameter = diameter;
	return fR5TouchCursor.Get();
}


void
Desktop::_R5SetDefaultFontSize(float size)
{
	// without saving them
	const_cast<ServerFont&>(fSettings->DefaultPlainFont()).SetSize(size);
	const_cast<ServerFont&>(fSettings->DefaultBoldFont()).SetSize(size);
	const_cast<ServerFont&>(fSettings->DefaultFixedFont()).SetSize(size);
	const_cast<menu_info&>(fSettings->MenuInfo()).font_size = size;
}


/*!	The default font size a start at 100 % would choose for the mode the main
	screen has now. Hidden (no screen) keeps the size that is known.
*/
void
Desktop::_R5ReadLargeFontSize()
{
	Screen* screen = fVirtualScreen.ScreenAt(fVirtualScreen.R5MainIndex());
	if (screen == NULL)
		return;
	BRect frame = screen->R5RealFrame();
	fR5LargeFontSize = r5_default_font_size(fR5PlainFontSize,
		frame.IntegerWidth() + 1, frame.IntegerHeight() + 1);
}


/*!	A large screen has a larger default font at 100 %. Scaled, everything is
	larger already, so it has the normal one, and the other way round. False
	when nothing changed: a small screen, or fonts the person chose.
*/
bool
Desktop::_R5FollowDefaultFonts(bool scaled)
{
	if (fR5PlainFontSize == 0 || fSettings->DidLoadFontSettings())
		return false;
	if (!scaled)
		_R5ReadLargeFontSize();
	float size = scaled ? fR5PlainFontSize : fR5LargeFontSize;
	if (fSettings->DefaultPlainFont().Size() == size)
		return false;
	_R5SetDefaultFontSize(size);
	return true;
}


status_t
Desktop::R5GetScale(int32 screenID, float& scale, int32& chosen,
	int32& recommended, int32* steps, int32& count)
{
	AutoReadLocker _(fWindowLock);
	scaled_screen screen;
	bool isMain;
	if (!_R5FindScreen(screenID, screen, scale, isMain))
		return B_BAD_VALUE;
	chosen = fSettings->ScreenScale(screen.key);
	recommended = r5_scale_recommended(screen.width, screen.height,
		screen.cmWidth, screen.cmHeight);
	count = 0;
	if (fCompositor == NULL || !fCompositor->CanScale())
		return B_OK;
	for (int32 i = 0; i < kR5ScaleStepCount; i++) {
		if (r5_scale_fits(screen.width, screen.height, kR5ScaleSteps[i]))
			steps[count++] = kR5ScaleSteps[i];
	}
	return B_OK;
}


status_t
Desktop::R5GetHDR(int32 screenID, screen_hdr& hdr)
{
	AutoReadLocker windows(fWindowLock);
	Screen* screen = _R5ScreenForClient(screenID);
	if (screen == NULL)
		return B_BAD_VALUE;
	::HWInterface* interface = screen->HWInterface();
	r5_display_hdr_info light;
	status_t status = interface->R5GetHDR(&light);
	if (status != B_OK)
		return status;
	hdr.canSwitch = HDRScreen::CanSwitch(interface, &light);
	hdr.supported = light.supported;
	hdr.on = HDRScreen::IsOn(interface);
	hdr.white = _R5White(interface, light);
	char key[64];
	interface->R5MonitorKey(key, sizeof(key));
	hdr.chosenWhite = fSettings->ScreenWhite(key);
	hdr.mostWhite = (int32)light.brightestFull;
	return B_OK;
}


status_t
Desktop::R5SetHDR(int32 screenID, bool on)
{
	AutoWriteLocker windows(fWindowLock);
	Screen* screen = _R5ScreenForClient(screenID);
	if (screen == NULL || !fShown)
		return B_BAD_VALUE;
	::HWInterface* interface = screen->HWInterface();
	if (on && !HDRScreen::CanSwitch(interface))
		return B_NOT_SUPPORTED;
	HDRScreen::Ask(interface, on);
	if (!on)
		return _R5AdoptHDR();

	R5OutputHWInterface* further = dynamic_cast<R5OutputHWInterface*>(interface);
	if (further != NULL && !further->R5HasScanout()) {
		// The same mode again, now with a buffer that HDR can be converted from.
		_SuspendDirectFrameBufferAccess();
		status_t status;
		{
			AutoWriteLocker _(fScreenLock);
			display_mode mode;
			interface->GetMode(&mode);
			status = interface->SetMode(mode);
		}
		if (status == B_OK)
			_ScreenChanged(screen);
		_ResumeDirectFrameBufferAccess();
	} else
		_R5AdoptHDR();

	if (HDRScreen::IsOn(interface))
		return B_OK;
	HDRScreen::Ask(interface, false);
	_R5AdoptHDR();
	return B_ERROR;
}


status_t
Desktop::R5SetWhite(int32 screenID, int32 white, bool store)
{
	// Each step of the slider comes here (#6625): only the last one, that is
	// kept, changes something of the desktop.
	if (store) {
		AutoWriteLocker windows(fWindowLock);
		return _R5SetWhite(screenID, white, true);
	}
	AutoReadLocker windows(fWindowLock);
	return _R5SetWhite(screenID, white, false);
}


//!	fWindowLock is held, for writing when the choice is kept.
status_t
Desktop::_R5SetWhite(int32 screenID, int32 white, bool store)
{
	Screen* screen = _R5ScreenForClient(screenID);
	if (screen == NULL)
		return B_BAD_VALUE;
	::HWInterface* interface = screen->HWInterface();
	r5_display_hdr_info light;
	HDRScreen::GetLight(interface, light);
	if (white != 0) {
		white = min_c(max_c(white, (int32)HDRScreen::kLeastWhite),
			(int32)light.brightestFull);
	}
	if (store) {
		char key[64];
		interface->R5MonitorKey(key, sizeof(key));
		status_t status = fSettings->SetScreenWhite(key, white);
		if (status != B_OK) {
			// it is used all the same, as the scale is
			syslog(LOG_WARNING, "app_server: brightness in HDR not saved: %s\n",
				strerror(status));
		}
	}
	if (white == 0)
		white = _R5White(interface, light);
	HDRScreen::Update(interface, white, fMessagePort);
	return B_OK;
}


void
Desktop::R5DirectAccessChanged()
{
	if (!HDRScreen::Any() || fVirtualScreen.CountScreens() == 0)
		return;
	// They get the main screen's memory; scaled, a buffer of their own instead.
	BRegion region;
	for (Window* window = fAllWindows.FirstWindow(); window != NULL
			&& !fVirtualScreen.R5IsScaled();
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->IsDirectlyAccessing())
			region.Include(&window->VisibleContentRegion());
	}
	const BRect frame = fVirtualScreen.R5RealFrameAt(0);
	region.OffsetBy(-(int32)frame.left, -(int32)frame.top);
	HDRScreen::SetDirect(fVirtualScreen.HWInterface(), region);
}


Screen*
Desktop::_R5ScreenForClient(int32 clientID)
{
	AutoReadLocker _(fScreenLock);
	return fVirtualScreen.ScreenByExactID(
		fVirtualScreen.R5ClientScreenID(clientID));
}


//!	The light of ordinary white: the person's choice for this monitor, or 203 cd/m2.
int32
Desktop::_R5White(::HWInterface* screen, const r5_display_hdr_info& light) const
{
	char key[64];
	screen->R5MonitorKey(key, sizeof(key));
	int32 white = fSettings->ScreenWhite(key);
	if (white == 0)
		white = HDRScreen::kDefaultWhite;
	return min_c(max_c(white, (int32)HDRScreen::kLeastWhite),
		(int32)light.brightestFull);
}


/*!	Puts every screen in HDR or back, as it is wanted now: at the start, after another
	mode, when this desktop is shown, after the switch, and when HDR ended by itself.
	The main screen is ordinary as long as a BWindowScreen has it.
*/
status_t
Desktop::_R5AdoptHDR()
{
	if (!fShown)
		return B_OK;
	status_t result = B_OK;
	bool changed = false;
	for (int32 i = 0; i < fVirtualScreen.CountScreens(); i++) {
		::HWInterface* screen = fVirtualScreen.ScreenAt(i)->HWInterface();
		if (screen == NULL)
			continue;
		const bool paused = i == 0 && atomic_get(&fR5HDRPaused) > 0;
		bool wanted = screen->R5IsConnected() && HDRScreen::Wanted(screen);
		if (paused) {
			fR5HDRWaits = wanted;
			wanted = false;
		}
		const bool on = HDRScreen::IsOn(screen);
		if (!on || !wanted) {
			// also what is left of one that ended by itself
			changed |= HDRScreen::Exists(screen);
			status_t status = HDRScreen::Stop(screen);
			if (result == B_OK)
				result = status;
		}
		if (!wanted)
			continue;
		r5_display_hdr_info light;
		HDRScreen::GetLight(screen, light);
		const int32 white = _R5White(screen, light);
		if (on) {
			HDRScreen::Update(screen, white, fMessagePort);
			continue;
		}
		if (i == 0 && fCompositor != NULL)
			fCompositor->HDRStarting();
		status_t status = screen->R5StartHDR(white, fMessagePort);
		if (status != B_OK) {
			syslog(LOG_INFO, "app_server: screen %" B_PRId32 " stays without HDR:"
				" %s\n", i, strerror(status));
		}
		changed = true;
	}
	if (!changed)
		return result;
	if (fCompositor != NULL)
		fCompositor->HDRChanged();
	R5DirectAccessChanged();
	return result;
}


void
Desktop::_R5PauseHDR(bool pause)
{
	atomic_add(&fR5HDRPaused, pause ? 1 : -1);
	if (pause ? !HDRScreen::Any() : !fR5HDRWaits)
		return;
	AutoWriteLocker _(fWindowLock);
	if (!pause)
		fR5HDRWaits = false;
	_R5AdoptHDR();
}


/*!	The person chose another scale for a screen, stored for its monitor. It is
	on screen when this returns, unless a program draws to the screen itself:
	a BWindowScreen gives it back first, a BDirectWindow a moment later.
*/
status_t
Desktop::R5SetScale(int32 screenID, int32 percent)
{
	if (percent != 0 && !r5_scale_is_step(percent))
		return B_BAD_VALUE;
	if (!LockAllWindows())
		return B_ERROR;

	status_t status = B_OK;
	scaled_screen screen;
	float scale;
	bool isMain = false;
	if (!_R5FindScreen(screenID, screen, scale, isMain)
		|| !r5_scale_fits(screen.width, screen.height, percent))
		status = B_BAD_VALUE;
	if (status == B_OK && (fCompositor == NULL || !fCompositor->CanScale()))
		status = B_NOT_SUPPORTED;
	if (status != B_OK) {
		UnlockAllWindows();
		return status;
	}

	status = fSettings->SetScreenScale(screen.key, percent);
	if (status != B_OK) {
		// it is used all the same, as the window effects are
		syslog(LOG_WARNING, "app_server: display scale not saved: %s\n",
			strerror(status));
	}

	if (!_R5HasWantedScales())
		_R5ChangeScale();
	UnlockAllWindows();

	// other units lie under the pointer now
	_SendFakeMouseMoved();
	return B_OK;
}


/*!	Display scaling: takes over the scales the compositor can draw now, for
	the screens, the effects and the pointer. False when it did not change.
	The caller rebuilds the clipping.

	Locks. The caller has fWindowLock for writing; only the constructor calls
	without it, when no other thread knows the desktop. With more than one
	screen _ScreenChanged() has fScreenLock for writing as well. MultiLocker
	lets the writer in again, so taking either lock here waits for nobody.
	Below them this takes, one at a time: fR5PlacesLock; the locks of the mask
	cache and of the CursorManager; EventDispatcher's fCursorLock, with in it first the HWInterface's
	overlay lock and then fR5PlacesLock; and in SetCursor() the HWInterface's
	own lock with its overlay lock in it. Nobody who holds one of these waits
	for fScreenLock or fWindowLock: the cursor thread maps its point before it
	takes fCursorLock and then only moves the pointer, a screen shot lets go
	of fScreenLock before it locks the HWInterface, and fR5PlacesLock has
	nothing in it. A window's drawing has fWindowLock for reading, so none is
	going on.
*/
bool
Desktop::_R5AdoptScale()
{
	// another screen, or a mode in which the choice does not fit
	std::vector<float> scales;
	float main;
	_R5WantedScales(scales, main);
	float largest = main;
	for (size_t i = 0; i < scales.size(); i++)
		largest = max_c(largest, scales[i]);
	// before the programs hear of it: their next icons are made for it
	if (fServerReadOnlyMemory != NULL)
		fServerReadOnlyMemory->largest_scale = largest;
	if (fVirtualScreen.R5HasScales(scales, main))
		return false;
	const float before = fVirtualScreen.R5Scale();

	{
		AutoWriteLocker _(fScreenLock);
		fVirtualScreen.SetR5Scales(scales, main);
		fScreenRegion = fVirtualScreen.Frame();
		if (fVirtualScreen.CountScreens() > 1)
			fVirtualScreen.GetScreenRegion(fScreenRegion);
	}
	if (fCompositor != NULL)
		fCompositor->SetScale(largest);
	// masks of the size before
	AlphaMaskCache::Default()->Clear();

	// Between 100 % and a larger scale of the main screen the default fonts
	// change with it, for whatever reason the scale changed. The programs hear it a moment later,
	// from the Desktop's own thread, which holds no lock then; two changes in
	// a row are told once.
	if ((before == 1.0f || main == 1.0f)
		&& _R5FollowDefaultFonts(main != 1.0f)) {
		DelayedMessage delayed(AS_R5_DEFAULT_FONTS_CHANGED, DM_SHORT_DELAY);
		delayed.AddTarget(fMessagePort);
		delayed.SetMerge(DM_MERGE_CANCEL);
		delayed.Attach<bool>(true);
		delayed.Flush();
	}

	// The pointer keeps its pixel; its logical place is another one.
	fEventDispatcher.SetHWInterface(HWInterface());
	fLastMousePosition = fVirtualScreen.R5FromReal(
		HWInterface()->CursorPosition());
	fR5PointerScale = fVirtualScreen.R5ScaleAt(fLastMousePosition);
	fCursorManager.InitializeCursors(_R5CursorScale());
	SetManagementCursor(NULL);
	SetCursor(NULL);

	BRect frame = fVirtualScreen.Frame();
	char line[128];
	int length = snprintf(line, sizeof(line), "%d%%",
		(int)(main * 100 + 0.5f));
	for (size_t i = 0; scales.size() > 1 && i < scales.size()
			&& length < (int)sizeof(line); i++) {
		length += snprintf(line + length, sizeof(line) - length,
			", screen %d %d%%", (int)i, (int)(scales[i] * 100 + 0.5f));
	}
	syslog(LOG_INFO, "app_server: display scale %s, desktop %dx%d\n", line,
		(int)frame.IntegerWidth() + 1, (int)frame.IntegerHeight() + 1);
	return true;
}


/*!	How far a frame reaches past the right and the bottom edge of a screen; no
	more than moves its left top corner to the screen's.
*/
static BPoint
r5_outside(const BRect& frame, const BRect& screenFrame)
{
	return BPoint(
		max_c(0, min_c(frame.right - screenFrame.right,
			frame.left - screenFrame.left)),
		max_c(0, min_c(frame.bottom - screenFrame.bottom,
			frame.top - screenFrame.top)));
}


/*!	How far the window, with its border and its tab, reaches past the right and
	the bottom edge of its screen; no more than moves its left top corner to
	the screen's. (0, 0): nothing to move. \a workspace: where it is stored for
	another workspace, -1 for where it is.
*/
BPoint
Desktop::_R5OutsideScreen(Window* window, int32 workspace)
{
	BRegion full;
	window->GetFullRegion(&full);
	BRect frame = full.Frame();
	BRect screenFrame = fVirtualScreen.Frame();
	const Screen* screen = window->Screen();
	if (workspace >= 0) {
		BPoint offset = window->Anchor(workspace).position
			- window->Frame().LeftTop();
		frame.OffsetBy(offset);
		// it can be another one than on the current workspace
		screen = _DetermineScreenFor(window->Frame().OffsetByCopy(offset));
	}
	if (screen != NULL) {
		AutoReadLocker _(fScreenLock);
		fVirtualScreen.ScreenFrameByID(screen->ID(), screenFrame);
	}
	if (!screenFrame.IsValid() || !frame.IsValid())
		return B_ORIGIN;
	return r5_outside(frame, screenFrame);
}


/*!	More than one screen, after their frames changed and the windows moved
	along with the left top corner of theirs, before the clipping is rebuilt:
	that gives a window the screen it lies on. On a screen that became smaller
	(a larger scale, a smaller mode) a window at the right or the bottom edge
	lies on the next screen now, as the Deskbar does. It goes back onto its
	own.
*/
void
Desktop::_R5KeepOnScreens()
{
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		// a stack moves as one; the last two cover their screens
		Window* top = window->TopLayerStackWindow();
		if (window->Screen() == NULL || (top != NULL && top != window)
			|| window->IsOffscreenWindow()
			|| window->Feel() == kDesktopWindowFeel
			|| window->Feel() == kWindowScreenFeel)
			continue;
		BRect screenFrame;
		{
			AutoReadLocker _(fScreenLock);
			fVirtualScreen.ScreenFrameByID(window->Screen()->ID(),
				screenFrame);
		}
		if (!screenFrame.IsValid()
			|| _DetermineScreenFor(window->Frame()) == window->Screen())
			continue;
		BPoint outside = _R5OutsideScreen(window, -1);
		window->MoveBy(-(int32)outside.x, -(int32)outside.y);
	}
}


/*!	The same for the places windows have on other workspaces, after another
	scale. Not for another mode: a workspace can have a mode of its own, and
	its places belong to that.
*/
void
Desktop::_R5KeepPlaces(const std::vector<Screen*>& screens,
	const std::vector<BRect>& before)
{
	std::vector<BRect> after;
	{
		AutoReadLocker _(fScreenLock);
		for (size_t j = 0; j < screens.size(); j++) {
			BRect frame;
			fVirtualScreen.ScreenFrameByID(screens[j]->ID(), frame);
			after.push_back(frame);
		}
	}

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->IsOffscreenWindow()
			|| window->Feel() == kDesktopWindowFeel
			|| window->Feel() == kWindowScreenFeel)
			continue;
		BRegion full;
		window->GetFullRegion(&full);
		for (int32 i = 0; i < kMaxWorkspaces; i++) {
			BPoint& place = window->Anchor(i).position;
			if (i == fCurrentWorkspace || !window->InWorkspace(i)
				|| place == kInvalidWindowPosition)
				continue;
			// the screen it was on
			BRect frame = window->Frame().OffsetToCopy(place);
			int32 best = -1;
			float bestArea = 0;
			for (size_t j = 0; j < screens.size(); j++) {
				BRect part = before[j] & frame;
				if (!before[j].IsValid() || !part.IsValid())
					continue;
				float area = (part.Width() + 1) * (part.Height() + 1);
				if (area > bestArea) {
					bestArea = area;
					best = j;
				}
			}
			if (best < 0 || !after[best].IsValid())
				continue;
			place += after[best].LeftTop() - before[best].LeftTop();
			if (_DetermineScreenFor(window->Frame().OffsetToCopy(place))
					== screens[best])
				continue;
			BRect border = full.Frame().OffsetByCopy(
				place - window->Frame().LeftTop());
			place -= r5_outside(border, after[best]);
		}
	}
}


/*!	The scale the compositor can draw changed while windows are open: as a
	new screen mode, with the same pixels.
*/
void
Desktop::_R5ChangeScale()
{
	// a BDirectWindow writes to the screen at 100 %, else to fR5DirectBuffer
	_SuspendDirectFrameBufferAccess();
	fBackgroundRegion.MakeEmpty();

	// the windows that lie on their screen with all of their frame
	std::vector<std::pair<Window*, int32> > whole;
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->IsHidden() || window->IsOffscreenWindow()
			|| window->Feel() == kDesktopWindowFeel
			|| window->Feel() == kWindowScreenFeel)
			continue;
		if (_R5OutsideScreen(window, -1) == B_ORIGIN)
			whole.push_back(std::make_pair(window, (int32)-1));
		// the places it has on other workspaces
		for (int32 i = 0; i < kMaxWorkspaces; i++) {
			if (i != fCurrentWorkspace && window->InWorkspace(i)
				&& window->Anchor(i).position != kInvalidWindowPosition
				&& _R5OutsideScreen(window, i) == B_ORIGIN)
				whole.push_back(std::make_pair(window, i));
		}
	}

	std::vector<Screen*> screens;
	std::vector<BRect> before;
	{
		AutoReadLocker _(fScreenLock);
		for (int32 i = 0; i < fVirtualScreen.CountScreens(); i++) {
			screens.push_back(fVirtualScreen.ScreenAt(i));
			before.push_back(fVirtualScreen.ScreenFrameAt(i));
		}
	}

	Screen* screen = fVirtualScreen.ScreenAt(fVirtualScreen.R5MainIndex());
	if (screen != NULL) {
		_ScreenChanged(screen);
		if (screens.size() > 1)
			_R5KeepPlaces(screens, before);
	} else {
		// hidden: no screen, the programs hear the new size all the same
		_R5AdoptScale();
		BRegion background;
		_RebuildClippingForAllWindows(background);
		_SetBackground(background);
		BRegion dirty(fScreenRegion);
		MarkDirty(dirty);

		BMessage update(B_SCREEN_CHANGED);
		update.AddInt64("when", real_time_clock_usecs());
		update.AddRect("frame", fVirtualScreen.Frame());
		update.AddInt32("mode", B_RGB32);
		for (Window* window = fAllWindows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			window->ServerWindow()->ScreenChanged(&update);
		}
	}

	// They stay on it: a larger scale leaves fewer units.
	for (size_t i = 0; i < whole.size(); i++) {
		BPoint outside = _R5OutsideScreen(whole[i].first, whole[i].second);
		MoveWindowBy(whole[i].first, -outside.x, -outside.y, whole[i].second);
	}

	// A BWindowScreen and a full screen BDirectWindow cover their screen;
	// their programs do not size them again for a new mode.
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->Feel() != kWindowScreenFeel || window->Screen() == NULL)
			continue;
		BRect full = window->Screen()->Frame();
		{
			AutoReadLocker _(fScreenLock);
			fVirtualScreen.ScreenFrameByID(window->Screen()->ID(), full);
		}
		BRect frame = window->Frame();
		if (!full.IsValid() || frame == full)
			continue;
		MoveWindowBy(window, full.left - frame.left, full.top - frame.top);
		ResizeWindowBy(window, full.Width() - frame.Width(),
			full.Height() - frame.Height());
	}

	_ResumeDirectFrameBufferAccess();
}


/*!	The system's pointers are made at their real size: fCursorManager's for the
	main screen (_R5CursorScale()), fR5OtherCursors' under the same ids for
	the one with another scale the pointer was on last. A program's own one is
	a bitmap, enlarged with V7's filter. fCursor stays the one of the main
	screen or the program's, which is what it gets back.
*/
ServerCursor*
Desktop::_R5CursorFor(ServerCursor* cursor)
{
	float scale = fR5PointerScale;
	if (fR5TouchState != 0)
		return _R5TouchCursor();
	if (cursor == NULL)
		return NULL;
	if (cursor->OwningTeam() < 0) {
		if (scale == fVirtualScreen.R5Scale())
			return cursor;
		float size = _R5CursorScale() / fVirtualScreen.R5Scale() * scale;
		if (size != fR5OtherCursorsScale) {
			fR5OtherCursors.InitializeCursors(size);
			fR5OtherCursorsScale = size;
		}
		BAutolock _(fR5OtherCursors);
		ServerCursor* other = fR5OtherCursors.FindCursor(cursor->Token());
		return other != NULL ? other : cursor;
	}
	if (scale == 1.0f)
		return cursor;
	if (fR5CursorSource.Get() == cursor && fR5CursorScaledBy == scale
		&& fR5CursorScaled.IsSet())
		return fR5CursorScaled.Get();

	int32 width = max_c((int32)(cursor->Width() * scale + 0.5f), 1);
	int32 height = max_c((int32)(cursor->Height() * scale + 0.5f), 1);
	BReference<UtilityBitmap> bitmap(r5_scaled_bitmap(cursor, width, height),
		true);
	if (!bitmap.IsSet())
		return cursor;
	// the pixel in the middle of the hot spot's own
	BPoint hotSpot = cursor->GetHotSpot();
	hotSpot.x = min_c(floorf((hotSpot.x + 0.5f) * scale), width - 1);
	hotSpot.y = min_c(floorf((hotSpot.y + 0.5f) * scale), height - 1);
	ServerCursorReference scaled(new(std::nothrow) ServerCursor(
		BRect(0, 0, width - 1, height - 1), bitmap->ColorSpace(), 0, hotSpot),
		true);
	if (!scaled.IsSet() || !scaled->IsValid()
		|| scaled->ImportBits(bitmap->Bits(), bitmap->BitsLength(),
			bitmap->BytesPerRow(), bitmap->ColorSpace()) != B_OK)
		return cursor;
	fR5CursorSource.SetTo(cursor, false);
	fR5CursorScaled = scaled;
	fR5CursorScaledBy = scale;
	return fR5CursorScaled.Get();
}


RenderingBuffer*
Desktop::R5DirectBuffer(bool start)
{
	if (!fVirtualScreen.R5IsScaled())
		return NULL;
	if (!fR5DirectBuffer.IsSet()) {
		fR5DirectBuffer.SetTo(new(std::nothrow) DirectBuffer(this));
		if (!fR5DirectBuffer.IsSet())
			return NULL;
	}
	if (start) {
		BRect frame = fVirtualScreen.Frame();
		status_t status = fR5DirectBuffer->SetTo(frame.IntegerWidth() + 1,
			frame.IntegerHeight() + 1);
		if (status != B_OK) {
			syslog(LOG_ERR, "app_server: no memory for direct windows at"
				" this display scale: %s\n", strerror(status));
			return NULL;
		}
		fR5DirectBuffer->Wake();
	}
	fR5DirectBuffer->WindowsChanged();
	return fR5DirectBuffer.Get();
}


// SPDX-SnippetEnd


//!	The all window lock must be held when calling this function.
void
Desktop::RebuildAndRedrawAfterWindowChange(Window* changedWindow,
	BRegion& dirty)
{
	ASSERT_MULTI_WRITE_LOCKED(fWindowLock);
	if (!changedWindow->IsVisible() || dirty.CountRects() == 0)
		return;

	// The following loop is pretty much a copy of
	// _RebuildClippingForAllWindows(), but will also
	// take care about restricting our dirty region.

	// figure out what the entire screen area is
	BRegion stillAvailableOnScreen(fScreenRegion);

	// set clipping of each window
	for (Window* window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (!window->IsHidden()) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// M11 review: in the GPU mode the window's buffer is drawn in
			// full, its covered parts too (after ClippingChanged, below).
			bool composed = fCompositor != NULL && fCompositor->IsActive();
			if (window == changedWindow && !composed)
				dirty.IntersectWith(&stillAvailableOnScreen);

			_R5SetHome(window);
			_R5SetClipping(window, stillAvailableOnScreen);
// SPDX-SnippetEnd
			window->SetScreen(_DetermineScreenFor(window->Frame()));

			if (window->ServerWindow()->IsDirectlyAccessing()) {
				window->ServerWindow()->HandleDirectConnection(
					B_DIRECT_MODIFY | B_CLIPPING_MODIFIED);
			}

			// that windows region is not available on screen anymore
			stillAvailableOnScreen.Exclude(&window->VisibleRegion());
		}
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT

	// M11 (QEMU after the stack review): a new title, look or tab place
	// changes the window's shape too. Without this the compositor kept
	// the old shape, and a tab that got shorter left its old end on
	// screen until something else rebuilt the clipping.
	if (fCompositor != NULL)
		fCompositor->ClippingChanged();
	// M11 third review: the buffer has its new size only now, so a tab or
	// border that grew is cut to the new buffer, not the old one.
	if (fCompositor != NULL && fCompositor->IsActive())
		dirty.IntersectWith(&changedWindow->DrawableRegion());
// SPDX-SnippetEnd

	_SetBackground(stillAvailableOnScreen);
	_WindowChanged(changedWindow);

	_TriggerWindowRedrawing(dirty, dirty);
}


//! Suspend all windows with direct access to the frame buffer
void
Desktop::_SuspendDirectFrameBufferAccess()
{
	ASSERT_MULTI_LOCKED(fWindowLock);

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->ServerWindow()->IsDirectlyAccessing())
			window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);
	}
}


//! Resume all windows with direct access to the frame buffer
void
Desktop::_ResumeDirectFrameBufferAccess()
{
	ASSERT_MULTI_LOCKED(fWindowLock);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fShown)
		return;
// SPDX-SnippetEnd

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->IsHidden() || !window->InWorkspace(fCurrentWorkspace))
			continue;

		if (window->ServerWindow()->HasDirectFrameBufferAccess()) {
			window->ServerWindow()->HandleDirectConnection(
				B_DIRECT_START | B_BUFFER_RESET, B_MODE_CHANGED);
		}
	}
}


void
Desktop::ScreenChanged(Screen* screen)
{
	AutoWriteLocker windowLocker(fWindowLock);

	AutoWriteLocker screenLocker(fScreenLock);
	screen->SetPreferredMode();
	screenLocker.Unlock();

	_ScreenChanged(screen);
}


void
Desktop::_ScreenChanged(Screen* screen)
{
	ASSERT_MULTI_WRITE_LOCKED(fWindowLock);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Display scaling: with one screen its frame and the maps to its pixels
	// first; with more, below, once the old places are known.
	if (fVirtualScreen.CountScreens() <= 1) {
		_R5AdoptScale();
		if (fVirtualScreen.R5IsScaled()) {
			AutoWriteLocker _(fScreenLock);
			fVirtualScreen.UpdateFrame();
		}
	}

// SPDX-SnippetEnd
	// the entire screen is dirty, because we're actually
	// operating on an all new buffer in memory
	BRegion dirty(screen->Frame());

	// update our cached screen region
	fScreenRegion.Set(screen->Frame());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4 (docs/DISPLAY-CORE.md): with more than one screen the desktop is
	// all of them, and a new mode on one moves the ones beside it; the
	// whole desktop is redrawn and the pointer may go everywhere on it.
	// fScreenLock (write) around the frames, as for every other change of
	// fVirtualScreen; this thread may already hold it (MultiLocker nests).
	bool r5MultiScreen = fVirtualScreen.CountScreens() > 1;
	// input_server works in client coordinates; with more than one screen
	// it gets the whole desktop below, once the layout is known.
	if (!r5MultiScreen) {
		BRect clientFrame = fVirtualScreen.R5RealToInput(
			screen->R5RealFrame());
		BMessage update;
		update.AddRect("screen_bounds", clientFrame);
		update.AddRect("be:main_bounds", clientFrame);
		update.AddRect("be:screen_frame", clientFrame);
		update.AddInt32("be:screen_id", screen->ID());
		if (fVirtualScreen.R5IsScaled()) {
			update.AddFloat("be:screen_scale", fVirtualScreen.R5Scale());
			update.AddRect("be:screen_logical",
				fVirtualScreen.R5ToClient(screen->Frame()));
		}
		gInputManager->R5UpdateScreens(update);
	}
	if (r5MultiScreen) {
		// Client coordinates: where every window was in app_server, to
		// tell the ones that do not move when the client origin moves.
		BPoint r5OriginBefore = fVirtualScreen.R5Origin();
		std::map<Window*, BPoint> r5PlacesBefore;
		for (Window* window = fAllWindows.FirstWindow(); window != NULL;
				window = window->NextWindow(kAllWindowList)) {
			r5PlacesBefore[window] = window->Frame().LeftTop();
		}
		BRect desktopFrame;
		BMessage r5ScreensUpdate;
		// Any side and the main screen choice (owner, 30 Nov 2026): the
		// desktop starts at its top left screen, so a screen placed left
		// of or above another moves that one; its windows move with it.
		enum { kR5Screens = HWInterface::kR5MaxOutputs + 1 };
		Screen* r5Screens[kR5Screens];
		BRect r5Before[kR5Screens];
		BRect r5After[kR5Screens];
		int32 r5Count = 0;
		int32 r5MainBefore = 0;
		int32 r5MainAfter = 0;
		{
			AutoWriteLocker _(fScreenLock);
			r5MainBefore = fVirtualScreen.R5MainIndex();
			r5Count = min_c(fVirtualScreen.CountScreens(), (int32)kR5Screens);
			for (int32 i = 0; i < r5Count; i++) {
				r5Screens[i] = fVirtualScreen.ScreenAt(i);
				r5Before[i] = fVirtualScreen.ScreenFrameAt(i);
			}
			// the main screen can be another one now
			fVirtualScreen.UpdateFrame();
			_R5AdoptScale();
			fVirtualScreen.GetScreenRegion(fScreenRegion);
			desktopFrame = fVirtualScreen.Frame();
			for (int32 i = 0; i < r5Count; i++)
				r5After[i] = fVirtualScreen.ScreenFrameAt(i);
			r5MainAfter = fVirtualScreen.R5MainIndex();
			_R5AddScreens(r5ScreensUpdate);
		}
		{
			// One line per new layout, for the stick logs.
			char line[256];
			int length = snprintf(line, sizeof(line), "desktop %dx%d, main %d",
				(int)desktopFrame.IntegerWidth() + 1,
				(int)desktopFrame.IntegerHeight() + 1, (int)r5MainAfter);
			for (int32 i = 0; i < r5Count && length < (int)sizeof(line); i++) {
				length += snprintf(line + length, sizeof(line) - length,
					r5After[i].IsValid() ? ", %d at %d,%d" : ", %d off",
					(int)i, (int)r5After[i].left, (int)r5After[i].top);
			}
			syslog(LOG_INFO, "app_server: multi_screen: layout %s\n", line);
		}
		for (int32 i = 0; i < r5Count; i++) {
			if (!r5Before[i].IsValid() || !r5After[i].IsValid())
				continue;
			int32 dx = (int32)(r5After[i].left - r5Before[i].left);
			int32 dy = (int32)(r5After[i].top - r5Before[i].top);
			if (dx == 0 && dy == 0)
				continue;
			for (Window* window = fAllWindows.FirstWindow(); window != NULL;
					window = window->NextWindow(kAllWindowList)) {
				// MoveBy() moves the whole stack
				Window* top = window->TopLayerStackWindow();
				if (window->Screen() == r5Screens[i]
					&& (top == NULL || top == window))
					window->MoveBy(dx, dy);
			}
		}
		// Another main screen: the Deskbar and Tracker's desktop window go
		// with it (both follow the screen their window is on, BScreen(this),
		// and Tracker only resizes its desktop window).
		if (r5MainBefore != r5MainAfter && r5MainBefore < r5Count
			&& r5MainAfter < r5Count && r5After[r5MainBefore].IsValid()
			&& r5After[r5MainAfter].IsValid()) {
			int32 dx = (int32)(r5After[r5MainAfter].left
				- r5After[r5MainBefore].left);
			int32 dy = (int32)(r5After[r5MainAfter].top
				- r5After[r5MainBefore].top);
			for (Window* window = fAllWindows.FirstWindow(); window != NULL;
					window = window->NextWindow(kAllWindowList)) {
				if (window->Screen() != r5Screens[r5MainBefore])
					continue;
				ServerApp* app = window->ServerWindow()->App();
				bool deskbar = app != NULL && app->Signature() != NULL
					&& strcasecmp(app->Signature(),
						"application/x-vnd.Be-TSKB") == 0;
				if (!deskbar && window->Feel() != kDesktopWindowFeel)
					continue;
				window->MoveBy(dx, dy);
				window->SetScreen(r5Screens[r5MainAfter]);
			}
		}
		_R5KeepOnScreens();
		dirty = fScreenRegion;
		gInputManager->R5UpdateScreens(r5ScreensUpdate);
		_R5RescueWindows();

		// A window that stayed where it was in app_server while the client
		// origin moved is somewhere else for its application. A hidden one
		// (a menu, a window not shown yet) moves with the origin, so its
		// application finds it where it put it; a shown one stays on its
		// screen and hears B_WINDOW_MOVED (Window::MoveBy() told the ones
		// that moved).
		BPoint r5OriginAfter = fVirtualScreen.R5Origin();
		if (r5OriginAfter != r5OriginBefore) {
			syslog(LOG_INFO, "app_server: multi_screen: client origin %d,%d"
				" -> %d,%d\n", (int)r5OriginBefore.x, (int)r5OriginBefore.y,
				(int)r5OriginAfter.x, (int)r5OriginAfter.y);
			for (Window* window = fAllWindows.FirstWindow(); window != NULL;
					window = window->NextWindow(kAllWindowList)) {
				std::map<Window*, BPoint>::iterator found
					= r5PlacesBefore.find(window);
				if (window->IsOffscreenWindow() || found == r5PlacesBefore.end()
					|| found->second != window->Frame().LeftTop())
					continue;
				if (window->IsHidden()) {
					window->MoveBy((int32)(r5OriginAfter.x - r5OriginBefore.x),
						(int32)(r5OriginAfter.y - r5OriginBefore.y));
					continue;
				}
				BMessage moved(B_WINDOW_MOVED);
				moved.AddInt64("when", system_time());
				moved.AddPoint("where",
					fVirtualScreen.R5ToClient(window->Frame().LeftTop()));
				window->ServerWindow()->SendMessageToClient(&moved);
			}
		}
	}
// SPDX-SnippetEnd

	BRegion background;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// every window hears of its screen below
	fR5TellsScreens = true;
// SPDX-SnippetEnd
	_RebuildClippingForAllWindows(background);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fR5TellsScreens = false;
// SPDX-SnippetEnd

	fBackgroundRegion.MakeEmpty();
		// makes sure that the complete background is redrawn
	_SetBackground(background);

	// figure out dirty region
	dirty.Exclude(&background);
	_TriggerWindowRedrawing(dirty, dirty);

	// send B_SCREEN_CHANGED to windows on that screen
	BMessage update(B_SCREEN_CHANGED);
	update.AddInt64("when", real_time_clock_usecs());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// More than one screen: the screen's place on the desktop, which need
	// not start at (0, 0) (any side, 30 Nov 2026).
	BRect r5UpdateFrame = screen->Frame();
	if (r5MultiScreen)
		fVirtualScreen.ScreenFrameByID(screen->ID(), r5UpdateFrame);
	update.AddRect("frame", r5UpdateFrame);
// SPDX-SnippetEnd
	update.AddInt32("mode", screen->ColorSpace());

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Step 4: with more than one screen the frames were updated above.
	if (!r5MultiScreen)
// SPDX-SnippetEnd
	fVirtualScreen.UpdateFrame();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BRect screenFrame = screen->Frame();
	// Step 4: that screen's place on the desktop. Round 10: an unplugged
	// screen has none, its windows were moved by _R5RescueWindows().
	fVirtualScreen.ScreenFrameByID(screen->ID(), screenFrame);
	for (Window* window = fAllWindows.FirstWindow();
			window != NULL && screenFrame.IsValid();
			window = window->NextWindow(kAllWindowList)) {
		if (window->Screen() != screen || window->IsHidden()
			|| !window->IsNormal())
			continue;
		BRect frame = window->Frame();
		if (screenFrame.Intersects(frame))
			continue;
		float x = frame.left;
		float y = frame.top;
		if (frame.right < screenFrame.left)
			x = screenFrame.left;
		else if (frame.left > screenFrame.right)
			x = screenFrame.right - frame.Width();
		if (frame.bottom < screenFrame.top)
			y = screenFrame.top;
		else if (frame.top > screenFrame.bottom)
			y = screenFrame.bottom - frame.Height();
		window->MoveBy((int32)(x - frame.left), (int32)(y - frame.top));
	}

// SPDX-SnippetEnd
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->Screen() == screen)
			window->ServerWindow()->ScreenChanged(&update);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		else if (r5MultiScreen && window->Screen() != NULL) {
			// A change on one screen can move the others and the main
			// screen (the Deskbar follows BScreen()): every window hears
			// it, with the frame of its own screen.
			BMessage other(B_SCREEN_CHANGED);
			other.AddInt64("when", real_time_clock_usecs());
			BRect otherFrame = window->Screen()->Frame();
			fVirtualScreen.ScreenFrameByID(window->Screen()->ID(),
				otherFrame);
			other.AddRect("frame", otherFrame);
			other.AddInt32("mode", window->Screen()->ColorSpace());
			window->ServerWindow()->ScreenChanged(&other);
		}
// SPDX-SnippetEnd
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// a new mode is an ordinary picture
	_R5AdoptHDR();
// SPDX-SnippetEnd
}


/*!	\brief activate one of the app's windows.
*/
status_t
Desktop::_ActivateApp(team_id team)
{
	// search for an unhidden window in the current workspace

	AutoWriteLocker locker(fWindowLock);

	for (Window* window = CurrentWindows().LastWindow(); window != NULL;
			window = window->PreviousWindow(fCurrentWorkspace)) {
		if (!window->IsHidden() && window->IsNormal()
			&& window->ServerWindow()->ClientTeam() == team) {
			ActivateWindow(window);
			return B_OK;
		}
	}

	// search for an unhidden window to give focus to

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		// if window is a normal window of the team, and not hidden,
		// we've found our target
		if (!window->IsHidden() && window->IsNormal()
			&& window->ServerWindow()->ClientTeam() == team) {
			ActivateWindow(window);
			return B_OK;
		}
	}

	// TODO: we cannot maximize minimized windows here (with the window lock
	// write locked). To work-around this, we could forward the request to
	// the ServerApp of this team - it maintains its own window list, and can
	// therefore call ActivateWindow() without holding the window lock.
	return B_BAD_VALUE;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*!	The screens for input_server, in client coordinates: the bounds of the
	desktop, the main screen, and every screen on the desktop with its id
	(InputServer.cpp, IS_SCREEN_BOUNDS_UPDATED). In pixels, which is how
	input_server moves the pointer; scaled, each screen's scale and logical
	frame come with it, for the filters and set_mouse_position(). The caller holds
	fScreenLock.
*/
void
Desktop::_R5AddScreens(BMessage& update) const
{
	BRect bounds = fVirtualScreen.R5RealFrame();
	update.AddRect("screen_bounds", fVirtualScreen.R5RealToInput(bounds));
	BRect mainFrame = fVirtualScreen.R5RealFrameAt(
		fVirtualScreen.R5MainIndex());
	if (fVirtualScreen.CountScreens() == 0 || !mainFrame.IsValid())
		mainFrame = bounds;
	update.AddRect("be:main_bounds", fVirtualScreen.R5RealToInput(mainFrame));
	bool scaled = fVirtualScreen.R5IsScaled();
	for (int32 i = 0; i < fVirtualScreen.CountScreens(); i++) {
		Screen* screen = fVirtualScreen.ScreenAt(i);
		BRect frame = fVirtualScreen.R5RealFrameAt(i);
		if (screen == NULL || !frame.IsValid())
			continue;
		update.AddRect("be:screen_frame", fVirtualScreen.R5RealToInput(frame));
		update.AddInt32("be:screen_id", screen->ID());
		// for a touch screen: is this the one of the computer, and how large
		// is it (monitor_info has centimeters)
		update.AddInt32("be:screen_built_in",
			screen->HWInterface()->R5BuiltIn());
		monitor_info monitor;
		BPoint size(0, 0);
		if (screen->GetMonitorInfo(monitor) == B_OK)
			size.Set(monitor.width * 10, monitor.height * 10);
		update.AddPoint("be:screen_size", size);
		char key[64];
		r5_screen_key(screen, key, sizeof(key));
		update.AddString("be:screen_key", key);
		if (scaled) {
			update.AddFloat("be:screen_scale",
				fVirtualScreen.R5ScaleByID(screen->ID()));
			update.AddRect("be:screen_logical", fVirtualScreen.R5ToClient(
				fVirtualScreen.ScreenFrameAt(i)));
		}
	}
}


void
Desktop::R5SendScreensToInput()
{
	BMessage update;
	{
		AutoReadLocker _(fScreenLock);
		// A hidden desktop is one offscreen screen: the shown one tells
		// input_server where the screens are.
		if (!fShown)
			return;
		_R5AddScreens(update);
	}
	gInputManager->R5UpdateScreens(update);
}


/*!	The desktop was hidden as one screen at (0, 0) (the first screen's size)
	and is now shown over more than one screen. Windows made while it was
	hidden were placed on that one screen, which is the main screen: they
	move by the main screen's place on the desktop, get the screen they are
	on now, and hear B_SCREEN_CHANGED with that screen's frame (Tracker then
	puts its desktop window over the main screen, the Deskbar places itself
	again). The caller holds fWindowLock for writing, not fScreenLock.

	Client coordinates (1 Dec 2026): the windows move by as much as the
	client origin moved (from hiddenOrigin to the main screen's place), so
	their place as the application sees it does not change: a window made
	at (0, 0) while hidden is at (0, 0) of the main screen, and a move the
	application computed while hidden lands there too, also when it arrives
	after the show. After a hide and a show with the same layout nothing
	moves (before, every window moved by the main screen's place again).
*/
void
Desktop::_R5PlaceWindowsOnShow(BPoint hiddenOrigin)
{
	BPoint origin = fVirtualScreen.R5Origin();
	int32 dx = (int32)(origin.x - hiddenOrigin.x);
	int32 dy = (int32)(origin.y - hiddenOrigin.y);
	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (dx != 0 || dy != 0)
			window->MoveBy(dx, dy);
		window->SetScreen(_DetermineScreenFor(window->Frame()));
	}
	syslog(LOG_INFO, "app_server: multi_screen: shown, windows moved by %d,%d"
		" with the client origin (%d,%d)\n", (int)dx, (int)dy, (int)origin.x,
		(int)origin.y);

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		const ::Screen* screen = window->Screen();
		if (screen == NULL)
			continue;
		BRect frame = screen->Frame();
		{
			AutoReadLocker _(fScreenLock);
			fVirtualScreen.ScreenFrameByID(screen->ID(), frame);
		}
		BMessage update(B_SCREEN_CHANGED);
		update.AddInt64("when", real_time_clock_usecs());
		update.AddRect("frame", frame);
		update.AddInt32("mode", screen->ColorSpace());
		window->ServerWindow()->ScreenChanged(&update);
	}
}


/*!	A normal or modal window that is about to be shown and overlaps no
	screen moves onto the main screen: as near to where it was as fits
	(the same rule as _R5RescueWindows(), with the main screen as the
	target). A window on any screen stays where its application put it;
	windows that center themselves are not touched. The caller holds
	fWindowLock for writing.
*/
void
Desktop::_R5PlaceOnMainScreen(Window* window)
{
	window_feel feel = window->Feel();
	if (feel != B_NORMAL_WINDOW_FEEL && !Window::IsModalFeel(feel))
		return;

	BRegion screens;
	BRect target;
	{
		AutoReadLocker _(fScreenLock);
		if (fVirtualScreen.CountScreens() == 0)
			return;
		fVirtualScreen.GetScreenRegion(screens);
		target = fVirtualScreen.R5MainFrame();
	}
	BRect frame = window->Frame();
	if (!target.IsValid() || screens.Intersects(frame))
		return;

	float x = min_c(frame.left, target.right - frame.Width());
	float y = min_c(frame.top, target.bottom - frame.Height());
	x = max_c(x, target.left);
	y = max_c(y, target.top);
	syslog(LOG_INFO, "app_server: multi_screen: window \"%s\" at %d,%d is on"
		" no screen, moved to the main screen\n",
		window->Title() != NULL ? window->Title() : "",
		(int)(frame.left - fVirtualScreen.R5Origin().x),
		(int)(frame.top - fVirtualScreen.R5Origin().y));
	window->MoveBy((int32)(x - frame.left), (int32)(y - frame.top));
	window->SetScreen(_DetermineScreenFor(window->Frame()));
}


/*!	Round 10 (docs/DISPLAY-CORE.md): a window that is on no screen any more,
	because its monitor was unplugged, goes to the nearest screen that is
	left, inside it where it fits (the idea of air/OS DisplayNearest()).
	The caller holds fWindowLock for writing and has updated fScreenRegion.
*/
void
Desktop::_R5RescueWindows()
{
	BRect frames[HWInterface::kR5MaxOutputs + 1];
	int32 count = 0;
	{
		AutoReadLocker _(fScreenLock);
		for (int32 i = 0; i < fVirtualScreen.CountScreens()
				&& count < HWInterface::kR5MaxOutputs + 1; i++) {
			BRect frame = fVirtualScreen.ScreenFrameAt(i);
			if (frame.IsValid())
				frames[count++] = frame;
		}
	}
	if (count == 0)
		return;

	for (Window* window = fAllWindows.FirstWindow(); window != NULL;
			window = window->NextWindow(kAllWindowList)) {
		if (window->IsHidden() || !window->IsNormal())
			continue;
		BRect frame = window->Frame();
		if (fScreenRegion.Intersects(frame))
			continue;

		BPoint center((frame.left + frame.right) / 2,
			(frame.top + frame.bottom) / 2);
		int32 best = 0;
		float bestDistance = -1;
		for (int32 i = 0; i < count; i++) {
			float dx = center.x < frames[i].left ? frames[i].left - center.x
				: center.x > frames[i].right ? center.x - frames[i].right : 0;
			float dy = center.y < frames[i].top ? frames[i].top - center.y
				: center.y > frames[i].bottom ? center.y - frames[i].bottom : 0;
			float distance = dx * dx + dy * dy;
			if (bestDistance < 0 || distance < bestDistance) {
				bestDistance = distance;
				best = i;
			}
		}

		const BRect& target = frames[best];
		float x = min_c(frame.left, target.right - frame.Width());
		float y = min_c(frame.top, target.bottom - frame.Height());
		x = max_c(x, target.left);
		y = max_c(y, target.top);
		window->MoveBy((int32)(x - frame.left), (int32)(y - frame.top));
	}
}
// SPDX-SnippetEnd


void
Desktop::_SetCurrentWorkspaceConfiguration()
{
	ASSERT_MULTI_WRITE_LOCKED(fWindowLock);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// A hidden desktop's workspace change never touches the physical screen.
	if (!fShown)
		return;
// SPDX-SnippetEnd

	status_t status = fDirectScreenLock.LockWithTimeout(1000000L);
	if (status != B_OK) {
		// The application having the direct screen lock didn't give it up in
		// time, make it crash
		syslog(LOG_ERR, "Team %" B_PRId32 " did not give up its direct screen "
			"lock.\n", fDirectScreenTeam);

		debug_thread(fDirectScreenTeam);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// M11 review: the owner stays. Its thread still holds the lock,
		// and its UnlockDirectScreen (also the one when the app ends)
		// must still match, or the lock and the pause stay for good.
// SPDX-SnippetEnd
	} else
		fDirectScreenLock.Unlock();

	AutoWriteLocker _(fScreenLock);

	uint32 changedScreens;
	fVirtualScreen.SetConfiguration(*this,
		fWorkspaces[fCurrentWorkspace].StoredScreenConfiguration(),
		fWorkspaces[fCurrentWorkspace].CurrentScreenConfiguration(),
		&changedScreens);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Haiku's loop moved the bits and the test for them, so a new mode on the
	// second screen was never seen. All bits are set when it is not known which.
	for (int32 i = 0; i < fVirtualScreen.CountScreens(); i++) {
		if ((changedScreens & (1 << i)) != 0)
			_ScreenChanged(fVirtualScreen.ScreenAt(i));
	}
	// a mode that did not go in ended HDR all the same (#6625)
	_R5AdoptHDR();
// SPDX-SnippetEnd
}


/*!	Changes the current workspace to the one specified by \a index.
	You must hold the all window lock when calling this method.
*/
void
Desktop::_SetWorkspace(int32 index, bool moveFocusWindow)
{
	ASSERT_MULTI_WRITE_LOCKED(fWindowLock);

	int32 previousIndex = fCurrentWorkspace;
	rgb_color previousColor = fWorkspaces[fCurrentWorkspace].Color();
	bool movedMouseEventWindow = false;
	Window* movedWindow = NULL;
	if (moveFocusWindow) {
		if (fMouseEventWindow != NULL)
			movedWindow = fMouseEventWindow;
		else
			movedWindow = FocusWindow();
	}

	if (movedWindow != NULL) {
		if (movedWindow->IsNormal()) {
			if (!movedWindow->InWorkspace(index)) {
				// The window currently being dragged will follow us to this
				// workspace if it's not already on it.
				// But only normal windows are following
				uint32 oldWorkspaces = movedWindow->Workspaces();

				WindowStack* stack = movedWindow->GetWindowStack();
				if (stack != NULL) {
					for (int32 s = 0; s < stack->CountWindows(); s++) {
						Window* stackWindow = stack->LayerOrder().ItemAt(s);

						_Windows(previousIndex).RemoveWindow(stackWindow);
						_Windows(index).AddWindow(stackWindow,
							stackWindow->Frontmost(
								_Windows(index).FirstWindow(), index));

						// send B_WORKSPACES_CHANGED message
						stackWindow->WorkspacesChanged(oldWorkspaces,
							stackWindow->Workspaces());
					}
				}
				// TODO: subset windows will always flicker this way

				movedMouseEventWindow = true;

				NotifyWindowWorkspacesChanged(movedWindow,
					movedWindow->Workspaces());
			} else {
				// make sure it's frontmost
				_Windows(index).RemoveWindow(movedWindow);
				_Windows(index).AddWindow(movedWindow,
					movedWindow->Frontmost(_Windows(index).FirstWindow(),
					index));
			}
		}

		movedWindow->Anchor(index).position = movedWindow->Frame().LeftTop();
	}

	if (movedWindow == NULL || movedWindow->InWorkspace(previousIndex))
		fLastWorkspaceFocus[previousIndex] = FocusWindow();
	else
		fLastWorkspaceFocus[previousIndex] = NULL;

	// build region of windows that are no longer visible in the new workspace

	BRegion dirty;

	for (Window* window = CurrentWindows().FirstWindow();
			window != NULL; window = window->NextWindow(previousIndex)) {
		// store current position in Workspace anchor
		window->Anchor(previousIndex).position = window->Frame().LeftTop();

		if (!window->IsHidden()
			&& window->ServerWindow()->IsDirectlyAccessing())
			window->ServerWindow()->HandleDirectConnection(B_DIRECT_STOP);

		window->WorkspaceActivated(previousIndex, false);

		if (window->InWorkspace(index))
			continue;

		if (!window->IsHidden()) {
			// this window will no longer be visible
			dirty.Include(&window->VisibleRegion());
		}

		window->SetCurrentWorkspace(-1);
	}

	fPreviousWorkspace = fCurrentWorkspace;
	fCurrentWorkspace = index;

	// Change the display modes, if needed
	_SetCurrentWorkspaceConfiguration();

	// Show windows, and include them in the changed region - but only
	// those that were not visible before (or whose position changed)

	WindowList windows(kWorkingList);
	BList previousRegions;

	for (Window* window = _Windows(index).FirstWindow();
			window != NULL; window = window->NextWindow(index)) {
		BPoint position = window->Anchor(index).position;

		window->SetCurrentWorkspace(index);

		if (window->IsHidden())
			continue;

		if (position == kInvalidWindowPosition) {
			// if you enter a workspace for the first time, the position
			// of the window in the previous workspace is adopted
			position = window->Frame().LeftTop();
				// TODO: make sure the window is still on-screen if it
				//	was before!
		}

		if (!window->InWorkspace(previousIndex)) {
			// This window was not visible before, make sure its frame
			// is up-to-date
			if (window->Frame().LeftTop() != position) {
				BPoint offset = position - window->Frame().LeftTop();
				window->MoveBy((int32)offset.x, (int32)offset.y);
			}
			continue;
		}

		if (window->Frame().LeftTop() != position) {
			// the window was visible before, but its on-screen location changed
			BPoint offset = position - window->Frame().LeftTop();
			MoveWindowBy(window, offset.x, offset.y);
				// TODO: be a bit smarter than this...
		} else {
			// We need to remember the previous visible region of the
			// window if they changed their order
			ObjectDeleter<BRegion> region(new (std::nothrow)
				BRegion(window->VisibleRegion()));
			if (region.IsSet()) {
				if (previousRegions.AddItem(region.Detach()))
					windows.AddWindow(window);
			}
		}
	}

	_UpdateFronts(false);
	_UpdateFloating(previousIndex, index,
		movedMouseEventWindow ? movedWindow : NULL);

	BRegion stillAvailableOnScreen;
	_RebuildClippingForAllWindows(stillAvailableOnScreen);
	_SetBackground(stillAvailableOnScreen);

	for (Window* window = _Windows(index).FirstWindow(); window != NULL;
			window = window->NextWindow(index)) {
		// send B_WORKSPACE_ACTIVATED message
		window->WorkspaceActivated(index, true);

		if (!window->IsHidden()
			&& window->ServerWindow()->HasDirectFrameBufferAccess()) {
			window->ServerWindow()->HandleDirectConnection(
				B_DIRECT_START | B_BUFFER_RESET, B_MODE_CHANGED);
		}

		if (window->InWorkspace(previousIndex) || window->IsHidden()
			|| (window == movedWindow && movedWindow->IsNormal())
			|| (!window->IsNormal()
				&& window->HasInSubset(movedWindow))) {
			// This window was visible before, and is already handled in the
			// above loop
			continue;
		}

		dirty.Include(&window->VisibleRegion());
	}

	// Catch order changes in the new workspaces window list
	int32 i = 0;
	for (Window* window = windows.FirstWindow(); window != NULL;
			window = window->NextWindow(kWorkingList), i++) {
		BRegion* region = (BRegion*)previousRegions.ItemAt(i);
		region->ExclusiveInclude(&window->VisibleRegion());
		dirty.Include(region);
		delete region;
	}

	// Set new focus, but keep focus to a floating window if still visible
	if (movedWindow != NULL)
		SetFocusWindow(movedWindow);
	else if (!_Windows(index).HasWindow(FocusWindow())
		|| (FocusWindow() != NULL && !FocusWindow()->IsFloating()))
		SetFocusWindow(fLastWorkspaceFocus[index]);

	_WindowChanged(NULL);
	MarkDirty(dirty);

#if 0
	// Show the dirty regions of this workspace switch
	if (GetDrawingEngine()->LockParallelAccess()) {
		GetDrawingEngine()->FillRegion(dirty, (rgb_color){255, 0, 0});
		GetDrawingEngine()->UnlockParallelAccess();
		snooze(100000);
	}
#endif

	if (previousColor != fWorkspaces[fCurrentWorkspace].Color())
		RedrawBackground();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
Desktop::HandoffSystemApps(port_id targetPort)
{
	if (targetPort < 0 || targetPort == fMessagePort)
		return;
	BPrivate::LinkSender link(fMessagePort);
	link.StartMessage(kMsgHandoffSystemApps);
	link.Attach<port_id>(targetPort);
	link.Flush();
}


Desktop::AppOrigin*
Desktop::_FindOrigin(ServerApp* app)
{
	for (int32 i = 0; i < fOrigins.CountItems(); i++) {
		if (fOrigins.ItemAt(i)->app == app)
			return fOrigins.ItemAt(i);
	}
	return NULL;
}


/*!	Fast user switching: serve a uid 0 program whose desktop quit (a person
	logged out, or their session was stopped at shut down). The program keeps
	its BApplication link: it writes to the port of its first ServerApp and
	reads answers on its own reply port. A new ServerApp here gets its own
	ports, and two relay threads connect them. Its windows on the old desktop
	are gone; new ones open here, on the shown desktop.
*/
void
Desktop::_AdoptApp(BPrivate::LinkReceiver& link)
{
	port_id clientPort = -1;
	port_id clientReplyPort = -1;
	port_id clientLooperPort = -1;
	team_id team = -1;
	int32 token = 0;
	char* signature = NULL;
	link.Read<port_id>(&clientPort);
	link.Read<port_id>(&clientReplyPort);
	link.Read<port_id>(&clientLooperPort);
	link.Read<team_id>(&team);
	link.Read<int32>(&token);
	if (link.ReadString(&signature) != B_OK)
		return;
	MemoryDeleter signatureDeleter(signature);

	// Only another desktop of this app_server may hand over a program, and
	// only a uid 0 program whose ports are its own.
	team_info teamInfo;
	port_info portInfo;
	if (fLastSenderTeam != getpid() || fQuitting
		|| get_team_info(team, &teamInfo) != B_OK || teamInfo.uid != 0
		|| get_port_info(clientPort, &portInfo) != B_OK
		|| portInfo.team != team
		|| get_port_info(clientReplyPort, &portInfo) != B_OK
		|| portInfo.team != team) {
		syslog(LOG_ERR, "app_server: hand over of team %" B_PRId32
			" refused\n", team);
		return;
	}

	port_id relayReplyPort = create_port(100, "r5 relay reply");
	if (relayReplyPort < 0)
		return;
	ObjectDeleter<ServerApp> app(new (std::nothrow) ServerApp(this,
		relayReplyPort, clientLooperPort, team, token, signature));
	AppOrigin* origin = new (std::nothrow) AppOrigin;
	status_t status = app.IsSet() && origin != NULL ? B_OK : B_NO_MEMORY;
	if (status == B_OK)
		status = app->InitCheck();
	if (status == B_OK)
		status = app->Run();
	// The ServerApp's first message goes into the relay port and is dropped
	// there; the program's messages wait in its port until the relay runs.
	if (status == B_OK
		&& (!r5_start_relay(relayReplyPort, clientReplyPort, true,
				"r5 relay to client")
			|| !r5_start_relay(clientPort, app->MessagePort(), false,
				"r5 relay to server"))) {
		syslog(LOG_ERR, "app_server: no relay for team %" B_PRId32 "\n",
			team);
	}
	if (status != B_OK) {
		syslog(LOG_ERR, "app_server: hand over of team %" B_PRId32
			" failed: %s\n", team, strerror(status));
		delete origin;
		// The relay to the client deletes its port when that is closed.
		close_port(relayReplyPort);
		return;
	}

	origin->app = app.Get();
	origin->clientReplyPort = clientReplyPort;
	origin->clientLooperPort = clientLooperPort;
	origin->clientToken = token;
	origin->relayReplyPort = relayReplyPort;
	origin->handOff = false;
	if (!fOrigins.AddItem(origin))
		delete origin;

	fApplicationsLock.Lock();
	fApplications.AddItem(app.Detach());
	fApplicationsLock.Unlock();
	syslog(LOG_INFO, "app_server: desktop %" B_PRIu32 " serves %s (team %"
		B_PRId32 ")\n", (uint32)fUserID, signature, team);
}
// SPDX-SnippetEnd
