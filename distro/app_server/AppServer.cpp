/*
 * Copyright 2001-2016, Haiku, Inc.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Axel Dörfler, axeld@pinc-software.de
 *		Stephan Aßmus <superstippi@gmx.de>
 * 		Christian Packmann
 */


#include "AppServer.h"

#include <string.h>
#include <syslog.h>

#include <OS.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <syscalls.h>
// SPDX-SnippetEnd

#include <Autolock.h>

#include <AutoDeleter.h>
#include <LaunchRoster.h>
#include <PortLink.h>
#include <RosterPrivate.h>

#include "BitmapManager.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "Compositor.h"
#include <MessagePrivate.h>
#include <MessengerPrivate.h>
#include <R5Admin.h>
#include <fcntl.h>
#include <stdlib.h>
#include <unistd.h>
// SPDX-SnippetEnd
#include "Desktop.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "DrawingEngine.h"
#include "HWInterface.h"
#include "RenderingBuffer.h"
#include "ServerBitmap.h"
// SPDX-SnippetEnd
#include "GlobalFontManager.h"
#include "InputManager.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "R5ScaleBits.h"
#include <R5ServerProtocol.h>
#include <r5_display_outputs.h>
// SPDX-SnippetEnd
#include "ScreenManager.h"
#include "ServerProtocol.h"


//#define DEBUG_SERVER
#ifdef DEBUG_SERVER
#	include <stdio.h>
#	define STRACE(x) printf x
#else
#	define STRACE(x) ;
#endif


// Globals
port_id gAppServerPort;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static AppServer* sR5AppServer = NULL;
// SPDX-SnippetEnd
BTokenSpace gTokenSpace;
uint32 gAppServerSIMDFlags = 0;


/*!	\brief Constructor

	This loads the default fonts, allocates all the major global variables,
	spawns the main housekeeping threads, loads user preferences for the UI
	and decorator, and allocates various locks.
*/
AppServer::AppServer(status_t* status)
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	SERVER_BASE("application/x-vnd.Haiku-app_server", "picasso", -1, false,
		status),
	fDesktopLock("AppServerDesktopLock"),
	fAdminPort(-1),
	fPublicPort(-1),
	fProxyThread(-1)
// SPDX-SnippetEnd
{
	openlog("app_server", 0, LOG_DAEMON);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	sR5AppServer = this;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	memset(fProxySecret, 0, sizeof(fProxySecret));
	{
		bool seeded = false;
		int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (fd >= 0) {
			ssize_t got = read(fd, fProxySecret, sizeof(fProxySecret));
			close(fd);
			seeded = (got == (ssize_t)sizeof(fProxySecret));
		}
		for (int32 attempt = 0; !seeded && attempt < 50; attempt++) {
			// Accounts and privilege audit P22 (9 Dec 2026, R5 Operating
			// System Contributors): the fallback was the time and the
			// thread id, which can be guessed. /dev/urandom is asked
			// again for five seconds; without it the secret stays all
			// zero, which the check refuses (fail closed).
			snooze(100000);
			int retry = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
			if (retry >= 0) {
				seeded = read(retry, fProxySecret, sizeof(fProxySecret))
					== (ssize_t)sizeof(fProxySecret);
				close(retry);
			}
		}
		if (!seeded) {
			memset(fProxySecret, 0, sizeof(fProxySecret));
			syslog(LOG_CRIT, "app_server: no random numbers, verified senders refused");
		}
	}
	// No port proxy in front of app_server. launch_daemon pre-registers
	// app_server, and BApplication then always takes the pre-registered
	// launch port for its looper (Application.cpp, "replace the looper port
	// with a port created by the roster"), so a proxy can never own the port
	// that clients reach (booted in QEMU, 25 Nov 2026: no Sign in). The
	// registrar can use a proxy because it is not pre-registered.
	// AS_GET_DESKTOP only hands out a desktop port, which grants nothing:
	// every program must still pass Desktop's AS_CREATE_APP check, which uses
	// the kernel-verified sender of that port message (MessageLooper).
	r5_admin_port_start("app_server admin", &_AdminHandler, this, &fAdminPort);
// SPDX-SnippetEnd

	gInputManager = new InputManager();

	// Create the font server and scan the proper directories.
	gFontManager = new GlobalFontManager;
	if (gFontManager->InitCheck() != B_OK)
		debugger("font manager could not be initialized!");

	gFontManager->Run();

	gScreenManager = new ScreenManager();
	gScreenManager->Run();

	// Create the bitmap allocator. Object declared in BitmapManager.cpp
	gBitmapManager = new BitmapManager();

#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
#if 0
	// This is not presently needed, as app_server is launched from the login session.
	// TODO: check the attached displays, and launch login session for them
	BMessage data;
	data.AddString("name", "app_server");
	data.AddInt32("session", 0);
	BLaunchRoster().Target("login", data);
#endif

	// Inform the registrar we've (re)started.
	BMessage request(kMsgAppServerStarted);
	BRoster::Private().SendTo(&request, NULL, false);
#endif
}


/*!	\brief Destructor
	Reached only when the server is asked to shut down in Test mode.
*/
AppServer::~AppServer()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fPublicPort >= 0) {
		delete_port(fPublicPort);
		fPublicPort = -1;
	}
	if (fProxyThread >= 0) {
		status_t threadStatus;
		wait_for_thread(fProxyThread, &threadStatus);
		fProxyThread = -1;
	}
	if (fAdminPort >= 0) {
		r5_admin_port_stop(fAdminPort);
		fAdminPort = -1;
	}
// SPDX-SnippetEnd
	delete gBitmapManager;

	gScreenManager->Lock();
	gScreenManager->Quit();

	gFontManager->Lock();
	gFontManager->Quit();

	closelog();
}


void
AppServer::MessageReceived(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (r5_admin_port_reply(message, fAdminPort))
		return;
	// A reply (input_server answering a desktop switch's update; BMessage
	// falls back to be_app_messenger when no reply target is given) is not
	// a request. Its what 0 would read as AS_GET_DESKTOP and log a protocol
	// error at every switch.
	if (message->IsReply())
		return;
// SPDX-SnippetEnd
	switch (message->what) {
		case AS_GET_DESKTOP:
		{
			port_id desktopPort = -1;

			int32 userID = message->GetInt32("user", 0);
			int32 version = message->GetInt32("version", 0);
			const char* targetScreen = message->GetString("target");

			if (version != AS_PROTOCOL_VERSION) {
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
				// SPDX-License-Identifier: MIT
				// Name the sender, so a refused program can be found in the log.
				team_id team = message->ReturnAddress().Team();
				team_info info;
				if (get_team_info(team, &info) != B_OK)
					strlcpy(info.args, "?", sizeof(info.args));
				syslog(LOG_ERR, "Application for user %" B_PRId32 " does not "
					"support the current server protocol (%" B_PRId32 "), "
					"team %" B_PRId32 " (%s).\n", userID, version, team,
					info.args);
				// SPDX-SnippetEnd
			} else {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				// Fast user switching: the "user" field only chooses which
				// desktop port is returned; it grants nothing. Every program
				// must still pass Desktop's AS_CREATE_APP check (kernel-
				// verified sender: uid 0 or the desktop's owner), so a program
				// that names another uid gets a port it cannot use. A uid 0
				// program (debug_server crash alerts; Login at boot, when
				// desktop 0 is the shown one) attaches to the shown desktop,
				// so its dialogs reach the person at the keyboard.

				// Hold fDesktopLock across lookup and MessagePort() so a
				// concurrent _DestroyDesktop() cannot free desktop in between.
				BAutolock locker(fDesktopLock);
				Desktop* desktop = NULL;
				if (userID == 0 && targetScreen == NULL) {
					for (int32 i = 0; i < fDesktops.CountItems(); i++) {
						Desktop* existing = fDesktops.ItemAt(i);
						if (existing->TargetScreen() == NULL
							&& existing->IsShown()) {
							desktop = existing;
							break;
						}
					}
				}
				if (desktop == NULL)
					desktop = _FindDesktop(userID, targetScreen);
				if (desktop == NULL && userID != 0 && targetScreen == NULL
					&& fDesktops.CountItems() > 0) {
					// A person's program goes to that person's own desktop,
					// shown or hidden; Login makes it at Sign in
					// (AS_R5_CREATE_DESKTOP). Without one there is no place
					// for it: the uid 0 desktop refuses it (Desktop's
					// AS_CREATE_APP check), and libbe stopped it in the
					// debugger. This was a fall back to uid 0's desktop from
					// before Login made a desktop per person; it made
					// cddb_lookup stop in the debugger over the installer
					// (X1, 16 Dec 2026). No port: BApplication ends quietly,
					// and a new desktop is not shown over the person on
					// screen either.
					team_id team = message->ReturnAddress().Team();
					team_info info;
					if (get_team_info(team, &info) != B_OK)
						strlcpy(info.args, "?", sizeof(info.args));
					syslog(LOG_NOTICE, "app_server: no desktop of uid %"
						B_PRId32 " for team %" B_PRId32 " (%s), it gets none",
						userID, team, info.args);
				} else if (desktop == NULL) {
					// we need to create a new desktop object for this user
					// TODO: test if the user exists on the system
					// TODO: maybe have a separate AS_START_DESKTOP_SESSION for
					// authorizing the user
					desktop = _CreateDesktop(userID, targetScreen);
				}
				if (desktop != NULL)
					desktopPort = desktop->MessagePort();
// SPDX-SnippetEnd
			}

			BMessage reply;
			if (desktopPort >= 0)
				reply.AddInt32("port", desktopPort);
			else
				reply.what = (uint32)B_ERROR;

			message->SendReply(&reply);
			break;
		}

		default:
			// We don't allow application scripting
			STRACE(("AppServer received unexpected code %" B_PRId32 "\n",
				message->what));
			break;
	}
}


bool
AppServer::QuitRequested()
{
#if TEST_MODE
	while (fDesktops.CountItems() > 0) {
		Desktop *desktop = fDesktops.RemoveItemAt(0);

		thread_id thread = desktop->Thread();
		desktop->PostMessage(B_QUIT_REQUESTED);

		// we just wait for the desktop to kill itself
		status_t status;
		wait_for_thread(thread, &status);
	}

	delete this;
	exit(0);

	return SERVER_BASE::QuitRequested();
#else
	return false;
#endif

}


/*!	\brief Creates a desktop object for an authorized user
*/
Desktop*
AppServer::_CreateDesktop(uid_t userID, const char* targetScreen,
	bool startHidden)
{
	BAutolock locker(fDesktopLock);
	ObjectDeleter<Desktop> desktop;
	try {
		desktop.SetTo(new Desktop(userID, targetScreen));

		status_t status = desktop->Init(startHidden);
		if (status == B_OK)
			status = desktop->Run();
		if (status == B_OK && !fDesktops.AddItem(desktop.Get()))
			status = B_NO_MEMORY;

		if (status != B_OK) {
			syslog(LOG_ERR, "Cannot initialize Desktop object: %s\n",
				strerror(status));
			return NULL;
		}
	} catch (...) {
		// there is obviously no memory left
		return NULL;
	}

	return desktop.Detach();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// True when every one of 64 pixels spread over a 32-bit bitmap is black.
static bool
r5_bitmap_looks_black(const ServerBitmap* bitmap, int32 width, int32 height)
{
	color_space space = bitmap->ColorSpace();
	const uint8* bits = bitmap->Bits();
	if (bits == NULL || width <= 0 || height <= 0
		|| (space != B_RGB32 && space != B_RGBA32)) {
		return false;
	}
	for (int32 y = 0; y < 8; y++) {
		for (int32 x = 0; x < 8; x++) {
			const uint8* pixel = bits
				+ (int64)(height * (2 * y + 1) / 16) * bitmap->BytesPerRow()
				+ (width * (2 * x + 1) / 16) * 4;
			if ((pixel[0] | pixel[1] | pixel[2]) != 0)
				return false;
		}
	}
	return true;
}


/*static*/ bool
AppServer::R5ReadShownScreen(Desktop* reader, ServerBitmap* bitmap,
	bool drawCursor, BRect bounds)
{
	AppServer* server = sR5AppServer;
	if (server == NULL || reader == NULL || bitmap == NULL)
		return false;

	// #5033: `bounds` is the part asked for (Login reads strips of 64
	// rows); it is clipped to the reader's main screen and to the bitmap,
	// and lands at the bitmap's top left, as in r5_read_desktop_screen()
	// and DrawingEngine::ReadBitmap().
	BRect frame;
	BRect readerReal;
	r5_scale_map map;
	reader->R5MainScreen(frame, readerReal, map);
	if (!frame.IsValid() || !readerReal.IsValid())
		return false;
	BRect area = reader->VirtualScreen().R5FromClient(bounds) & frame;
	if (!area.IsValid())
		return false;
	int32 width = min_c(bitmap->Width(), area.IntegerWidth() + 1);
	int32 height = min_c(bitmap->Height(), area.IntegerHeight() + 1);
	if (width <= 0 || height <= 0)
		return false;
	area.right = area.left + width - 1;
	area.bottom = area.top + height - 1;

	// Under the desktop lock: no switch and no desktop removed meanwhile.
	BAutolock locker(server->fDesktopLock);
	Desktop* shown = NULL;
	for (int32 i = 0; i < server->fDesktops.CountItems(); i++) {
		Desktop* desktop = server->fDesktops.ItemAt(i);
		if (desktop->TargetScreen() == NULL && desktop->IsShown()) {
			shown = desktop;
			break;
		}
	}
	if (shown == NULL)
		return false;

	// Stick 58 (2 Dec 2026): Sign in's own screen frame is its hidden
	// desktop's, which after a change of the screen layout is not the
	// shown desktop's main screen. The picture is always of the shown main
	// screen. With display scaling the two have other units too, so the
	// place goes through the pixels.
	BRect shownReal;
	bool mainIsFirst;
	{
		AutoReadLocker _(shown->ScreenLocker());
		const ::VirtualScreen& screens = shown->VirtualScreen();
		mainIsFirst = screens.R5MainIndex() == 0;
		shownReal = screens.R5RealFrameAt(screens.R5MainIndex());
	}
	if (!shownReal.IsValid())
		return false;
	BRect real = r5_scale_onto(area, map, readerReal, shownReal);
	if (!real.IsValid()
		|| !r5_read_desktop_pixels(shown, bitmap, drawCursor, real, width,
			height))
		return false;
	if (!r5_bitmap_looks_black(bitmap, width, height) || !mainIsFirst)
		return true;

	// The desktop in memory reads black; the main screen is the first
	// screen here, so read what it shows (its front buffer) instead, the
	// same part to the bitmap's top left. That buffer starts at the
	// screen's own first pixel.
	bool success = false;
	::HWInterface* interface = shown->HWInterface();
	if (interface != NULL
		&& shown->GetDrawingEngine()->LockExclusiveAccess()) {
		RenderingBuffer* front = interface->FrontBuffer();
		if (front != NULL && front->Bits() != NULL) {
			success = r5_import_scaled(bitmap, front, real.OffsetByCopy(
				-shownReal.left, -shownReal.top), B_ORIGIN, width, height)
				== B_OK;
		}
		shown->GetDrawingEngine()->UnlockExclusiveAccess();
	}
	// One line per picture, not per strip: only the read that starts at
	// the top of the screen logs (a whole picture, or Login's first strip).
	if (area.top == frame.top) {
		syslog(LOG_INFO, "app_server: administrator prompt picture: the "
			"desktop in memory is black, the screen itself %s",
			success ? (r5_bitmap_looks_black(bitmap, width, height)
				? "is black too" : "was read") : "could not be read");
	}
	return true;
}


status_t
AppServer::_ActivateDesktop(Desktop* target)
{
	if (target == NULL)
		return B_BAD_VALUE;

	BAutolock locker(fDesktopLock);
	if (!fDesktops.HasItem(target))
		return B_NAME_NOT_FOUND;
	if (target->IsShown())
		return B_OK;

	Desktop* current = NULL;
	for (int32 i = 0; i < fDesktops.CountItems(); i++) {
		Desktop* desktop = fDesktops.ItemAt(i);
		if (desktop->TargetScreen() == NULL && desktop->IsShown()) {
			current = desktop;
			break;
		}
	}

	bigtime_t deactMs = 0;
	if (current != NULL && current != target) {
		bigtime_t tDeact = system_time();
		status_t status = current->Deactivate();
		deactMs = (system_time() - tDeact) / 1000;
		if (status != B_OK) {
			syslog(LOG_ERR, "app_server: switch to %d: deactivate %d: %s\n",
				(int)target->UserID(), (int)current->UserID(),
				strerror(status));
			return status;
		}
	}
	bigtime_t tAct = system_time();
	status_t status = target->Activate();
	bigtime_t actMs = (system_time() - tAct) / 1000;
	syslog(LOG_DEBUG, "switch-timing: app_server %d->%d deactivate=%lld ms "
		"activate=%lld ms status=%s\n",
		current != NULL ? (int)current->UserID() : -1,
		(int)target->UserID(), (long long)deactMs, (long long)actMs,
		strerror(status));
	if (status != B_OK) {
		syslog(LOG_ERR, "app_server: switch %d->%d: activate %s\n",
			current != NULL ? (int)current->UserID() : -1,
			(int)target->UserID(), strerror(status));
	}
	if (status != B_OK && current != NULL && current != target) {
		// Roll back to the previously shown desktop if activation failed.
		current->Activate();
	}
	if (status == B_OK && target->UserID() >= 1000) {
		// Move only the shared uid 0 UI system services (print_server,
		// debug_server, bluetooth_server, registrar; see
		// r5_is_shared_ui_service() in Desktop.cpp) from hidden desktops onto
		// the newly shown user desktop, reusing Desktop::_AdoptApp().
		for (int32 i = 0; i < fDesktops.CountItems(); i++) {
			Desktop* other = fDesktops.ItemAt(i);
			if (other != target && other->TargetScreen() == NULL)
				other->HandoffSystemApps(target->MessagePort());
		}
	}
	return status;
}


status_t
AppServer::_DestroyDesktop(uid_t userID)
{
	if (userID == 0)
		return B_PERMISSION_DENIED;

	thread_id thread = -1;
	{
		BAutolock locker(fDesktopLock);
		for (int32 i = 0; i < fDesktops.CountItems(); i++) {
			Desktop* item = fDesktops.ItemAt(i);
			if (item->UserID() == userID && item->TargetScreen() == NULL) {
				if (item->IsShown())
					return B_BUSY;
				fDesktops.RemoveItemAt(i);
				thread = item->Thread();
				// uid 0 programs attached to this desktop (the registrar,
				// debug_server) go to the shown desktop, so they can still
				// open windows (Desktop::_AdoptApp()).
				for (int32 j = 0; j < fDesktops.CountItems(); j++) {
					Desktop* shown = fDesktops.ItemAt(j);
					if (shown->TargetScreen() == NULL && shown->IsShown()) {
						item->SetHandoffPort(shown->MessagePort());
						break;
					}
				}
				// Desktop deletes itself on its own looper thread via
				// B_QUIT_REQUESTED -> kMsgQuitLooper -> MessageLooper::Quit()
				// -> delete this. Do not dereference or delete item after
				// posting B_QUIT_REQUESTED.
				item->PostMessage(B_QUIT_REQUESTED);
				break;
			}
		}
	}

	if (thread < 0)
		return B_NAME_NOT_FOUND;

	// Bounded wait policy: wait up to 5 s for the desktop thread to exit so
	// normal teardown finishes before returning B_OK, without blocking the
	// admin port forever if a client app refuses to quit. On timeout, return
	// B_TIMED_OUT and let the desktop finish quitting in the background.
	const bigtime_t kDestroyTimeout = 5000000;
	bigtime_t deadline = system_time() + kDestroyTimeout;
	thread_info info;
	while (get_thread_info(thread, &info) == B_OK) {
		if (system_time() >= deadline)
			return B_TIMED_OUT;
		snooze(50000);
	}
	return B_OK;
}


void
AppServer::_FillDesktopInfo(BMessage* reply)
{
	BAutolock locker(fDesktopLock);
	int32 activeUser = -1;
	for (int32 i = 0; i < fDesktops.CountItems(); i++) {
		Desktop* desktop = fDesktops.ItemAt(i);
		if (desktop->TargetScreen() != NULL)
			continue;
		if (desktop->IsShown())
			activeUser = (int32)desktop->UserID();
		int32 workspace = 0;
		int32 count = 0;
		int32 columns = 0;
		int32 rows = 0;
		int64 windowBytes = 0;
		if (desktop->LockSingleWindow()) {
			DesktopSettings settings(desktop);
			workspace = desktop->CurrentWorkspace();
			count = settings.WorkspacesCount();
			columns = settings.WorkspacesColumns();
			rows = settings.WorkspacesRows();
			Compositor* compositor = desktop->GetCompositor();
			windowBytes = compositor != NULL
				? (int64)compositor->WindowBytes() : 0;
			desktop->UnlockSingleWindow();
		}
		reply->AddInt32("user", (int32)desktop->UserID());
		reply->AddBool("shown", desktop->IsShown());
		reply->AddInt32("workspace", workspace);
		reply->AddInt32("workspaces_count", count);
		reply->AddInt32("workspaces_columns", columns);
		reply->AddInt32("workspaces_rows", rows);
		reply->AddInt64("window_bytes", windowBytes);
	}
	reply->AddInt32("active_user", activeUser);
	reply->AddInt64("total_window_bytes",
		(int64)Compositor::TotalWindowBytes());
}


/*static*/ void
AppServer::_AdminHandler(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	((AppServer*)cookie)->_HandleAdminRequest(request, sender, reply);
}


void
AppServer::_HandleAdminRequest(BMessage* request,
	const r5_admin_sender& sender, BMessage* reply)
{
	// Only uid 0 (Login / privileged tools) may manage desktops.
	if (sender.uid != 0) {
		reply->what = (uint32)B_PERMISSION_DENIED;
		return;
	}

	switch (request->what) {
		case AS_R5_CREATE_DESKTOP:
		{
			int32 userID = -1;
			if (request->FindInt32("user", &userID) != B_OK || userID < 0) {
				reply->what = (uint32)B_BAD_VALUE;
				return;
			}
			bool activate = request->GetBool("activate", false);
			Desktop* desktop = _FindDesktop((uid_t)userID, NULL);
			if (desktop == NULL) {
				bool startHidden = true;
				{
					BAutolock locker(fDesktopLock);
					if (fDesktops.CountItems() == 0)
						startHidden = false;
				}
				desktop = _CreateDesktop((uid_t)userID, NULL, startHidden);
			}
			if (desktop == NULL) {
				reply->what = (uint32)B_ERROR;
				return;
			}
			status_t status = B_OK;
			if (activate && !desktop->IsShown())
				status = _ActivateDesktop(desktop);
			reply->what = (uint32)status;
			if (status == B_OK)
				reply->AddInt32("port", desktop->MessagePort());
			break;
		}

		case AS_R5_ACTIVATE_DESKTOP:
		{
			int32 userID = -1;
			if (request->FindInt32("user", &userID) != B_OK || userID < 0) {
				reply->what = (uint32)B_BAD_VALUE;
				return;
			}
			Desktop* desktop = _FindDesktop((uid_t)userID, NULL);
			if (desktop == NULL) {
				reply->what = (uint32)B_NAME_NOT_FOUND;
				return;
			}
			reply->what = (uint32)_ActivateDesktop(desktop);
			break;
		}

		case AS_R5_DESTROY_DESKTOP:
		{
			int32 userID = -1;
			if (request->FindInt32("user", &userID) != B_OK || userID < 0) {
				reply->what = (uint32)B_BAD_VALUE;
				return;
			}
			reply->what = (uint32)_DestroyDesktop((uid_t)userID);
			break;
		}

		case AS_R5_DESKTOP_INFO:
		{
			_FillDesktopInfo(reply);
			reply->what = (uint32)B_OK;
			break;
		}

		case AS_R5_SLEEP_SCREENS:
		{
			bool sleep;
			if (request->FindBool("sleep", &sleep) != B_OK) {
				reply->what = (uint32)B_BAD_VALUE;
				return;
			}
			// The hook turns every screen of the graphics card off, so any
			// desktop that has the hardware now will do. fDesktopLock is for
			// the list and for which desktop is shown (_ActivateDesktop() has
			// it for a whole switch), not for the hook, which can take
			// seconds: a program that starts or a switch of desktops would
			// wait. The hook stays there without the lock. It is a function
			// of the accelerant, and ScreenManager keeps that one loaded for
			// as long as app_server runs, whatever happens to the desktop.
			// It has a lock of its own against the other hooks.
			r5_display_sleep_hook hook = NULL;
			BAutolock locker(fDesktopLock);
			for (int32 i = 0; i < fDesktops.CountItems() && hook == NULL;
					i++) {
				Desktop* desktop = fDesktops.ItemAt(i);
				if (desktop->TargetScreen() == NULL && desktop->IsShown()
					&& desktop->HWInterface() != NULL) {
					hook = (r5_display_sleep_hook)desktop->HWInterface()
						->R5AccelerantHook(R5_DISPLAY_SLEEP);
				}
			}
			locker.Unlock();
			reply->what = (uint32)(hook != NULL ? hook(sleep)
				: B_NOT_SUPPORTED);
			break;
		}

		case AS_R5_SCREENS_IN_USE:
		{
			bool on;
			bool set = request->FindBool("on", &on) == B_OK;
			HWInterface* interface = NULL;
			int32 screens = 0;
			// Input goes to the desktop on screen, so the last input is the
			// latest of all desktops.
			bigtime_t idle = B_INFINITE_TIMEOUT;
			{
				BAutolock locker(fDesktopLock);
				for (int32 i = 0; i < fDesktops.CountItems(); i++) {
					Desktop* desktop = fDesktops.ItemAt(i);
					if (desktop->TargetScreen() != NULL)
						continue;
					idle = min_c(idle, desktop->EventDispatcher().IdleTime());
					if (!desktop->IsShown())
						continue;
					AutoReadLocker _(desktop->ScreenLocker());
					interface = desktop->HWInterface();
					screens = desktop->VirtualScreen().CountScreens();
				}
			}
			if (interface == NULL) {
				reply->what = (uint32)B_NAME_NOT_FOUND;
				return;
			}
			// Without fDesktopLock, as above. The interface belongs to
			// ScreenManager, which keeps the one of the main screen.
			reply->what = (uint32)(set
				? interface->SetDPMSMode(on ? B_DPMS_ON : B_DPMS_OFF) : B_OK);
			reply->AddInt64("idle", idle);
			reply->AddInt32("screens", screens);
			break;
		}

		default:
			reply->what = (uint32)B_BAD_VALUE;
			break;
	}
}
// SPDX-SnippetEnd


/*!	\brief Finds the desktop object that belongs to a certain user
*/
Desktop*
AppServer::_FindDesktop(uid_t userID, const char* targetScreen)
{
	BAutolock locker(fDesktopLock);

	for (int32 i = 0; i < fDesktops.CountItems(); i++) {
		Desktop* desktop = fDesktops.ItemAt(i);

		if (desktop->UserID() == userID
			&& ((desktop->TargetScreen() == NULL && targetScreen == NULL)
				|| (desktop->TargetScreen() != NULL && targetScreen != NULL
					&& strcmp(desktop->TargetScreen(), targetScreen) == 0))) {
			return desktop;
		}
	}

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*static*/ status_t
AppServer::_PortProxyThread(void* data)
{
	((AppServer*)data)->_PortProxyLoop();
	return B_OK;
}


void
AppServer::_PortProxyLoop()
{
	port_id innerPort = BMessenger::Private(be_app_messenger).Port();
	team_id selfTeam = Team();
	while (true) {
		port_message_info info;
		status_t status;
		do {
			status = get_port_message_info_etc(fPublicPort, &info, 0, 0);
		} while (status == B_INTERRUPTED);
		if (status != B_OK)
			break;

		char* buffer = info.size > 0 ? (char*)malloc(info.size) : NULL;
		if (info.size > 0 && buffer == NULL) {
			char discard[256];
			int32 dropCode = 0;
			ssize_t dropped = read_port_etc(fPublicPort, &dropCode, discard,
				sizeof(discard), B_RELATIVE_TIMEOUT, 0);
			if (dropped > 0 && dropped <= (ssize_t)sizeof(discard)) {
				BMessage droppedMsg;
				if (droppedMsg.Unflatten(discard, dropped) == B_OK
					&& droppedMsg.IsSourceWaiting()) {
					droppedMsg.SendReply(B_NO_REPLY);
				}
			}
			continue;
		}

		int32 code = 0;
		// Accounts audit P2: the sender stamped below comes from the message
		// that is read, in the same step (docs/KERNEL.md, "Ports").
		// B_BUFFER_OVERFLOW: a larger message is first now; look again.
		ssize_t bytesRead = _kern_r5_read_port_with_info_etc(fPublicPort,
			&code, buffer, info.size, &info, sizeof(info), B_RELATIVE_TIMEOUT,
			0);
		if (bytesRead < 0) {
			free(buffer);
			if (bytesRead == B_BAD_PORT_ID)
				break;
			continue;
		}

		if (bytesRead > 0 && buffer != NULL) {
			BMessage msg;
			if (msg.Unflatten(buffer, bytesRead) == B_OK) {
				free(buffer);
				buffer = NULL;

				msg.RemoveName("_r5_sender_uid");
				msg.RemoveName("_r5_sender_team");
				msg.RemoveName("_r5_proxy_secret");
				status_t stampErr = msg.AddInt32("_r5_sender_uid",
					(int32)info.sender);
				if (stampErr == B_OK) {
					stampErr = msg.AddInt32("_r5_sender_team",
						(int32)info.sender_team);
				}
				if (stampErr == B_OK) {
					stampErr = msg.AddData("_r5_proxy_secret", B_RAW_TYPE,
						fProxySecret, sizeof(fProxySecret));
				}

				if (stampErr == B_OK) {
					BMessage::Private msgPriv(msg);
					bool replyRequired = msg.IsSourceWaiting();
					BMessenger replyTo;
					status_t sendErr = msgPriv.SendMessage(innerPort, selfTeam,
						msgPriv.GetTarget(), B_INFINITE_TIMEOUT, replyRequired,
						replyTo);
					if (sendErr != B_OK && msg.IsSourceWaiting())
						msg.SendReply(B_NO_REPLY);
				} else if (msg.IsSourceWaiting()) {
					msg.SendReply(B_NO_REPLY);
				}
				continue;
			}
		}

		status_t writeErr;
		do {
			writeErr = write_port_etc(innerPort, code, buffer, bytesRead,
				B_RELATIVE_TIMEOUT, 5000000);
		} while (writeErr == B_INTERRUPTED);
		(void)writeErr;
		free(buffer);
	}
}


bool
AppServer::_VerifiedSender(const BMessage* message, uid_t& _uid,
	team_id& _team) const
{
	if (message == NULL)
		return false;
	const void* secret = NULL;
	ssize_t secretSize = 0;
	if (message->FindData("_r5_proxy_secret", B_RAW_TYPE, &secret, &secretSize)
			!= B_OK
		|| secret == NULL
		|| secretSize != (ssize_t)sizeof(fProxySecret)) {
		return false;
	}
	const uint8* got = (const uint8*)secret;
	uint8 diff = 0;
	// Audit P22: a secret that was never seeded is all zero and proves nothing.
	uint8 seededBits = 0;
	for (size_t i = 0; i < sizeof(fProxySecret); i++)
		seededBits |= fProxySecret[i];
	if (seededBits == 0)
		return false;
	for (size_t i = 0; i < sizeof(fProxySecret); i++)
		diff |= got[i] ^ fProxySecret[i];
	if (diff != 0)
		return false;

	int32 uid = -1;
	int32 team = -1;
	if (message->FindInt32("_r5_sender_uid", &uid) != B_OK || uid < 0
		|| message->FindInt32("_r5_sender_team", &team) != B_OK || team < 0) {
		return false;
	}
	_uid = (uid_t)uid;
	_team = (team_id)team;
	return true;
}
// SPDX-SnippetEnd


//	#pragma mark -


int
main(int argc, char** argv)
{
	srand(real_time_clock_usecs());

	status_t status;
	AppServer* server = new AppServer(&status);
	if (status == B_OK)
		server->Run();

	return status == B_OK ? EXIT_SUCCESS : EXIT_FAILURE;
}
