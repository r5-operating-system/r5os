/*
 * Copyright 2001-2015, Haiku, Inc.
 * Distributed under the terms of the MIT license.
 *
 * Authors:
 *		DarkWyrm <bpmagic@columbus.rr.com>
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef	APP_SERVER_H
#define	APP_SERVER_H


#include <Application.h>
#include <List.h>
#include <Locker.h>
#include <ObjectList.h>
#include <OS.h>
#include <String.h>
#include <Window.h>

#include "MessageLooper.h"
#include "ServerConfig.h"


#ifndef HAIKU_TARGET_PLATFORM_LIBBE_TEST
#	include <Server.h>
#	define SERVER_BASE BServer
#else
#	include "TestServerLoopAdapter.h"
#	define SERVER_BASE TestServerLoopAdapter
#endif


class ServerApp;
class BitmapManager;
class Desktop;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
struct r5_admin_sender;
class ServerBitmap;

// Reads the screen of a desktop into a bitmap (AS_READ_BITMAP); the area is
// in client coordinates (ServerApp.cpp).
bool r5_read_desktop_screen(Desktop* desktop, ServerBitmap* bitmap,
	bool drawCursor, BRect bounds);
// SPDX-SnippetEnd


class AppServer : public SERVER_BASE {
public:
								AppServer(status_t* status);
	virtual						~AppServer();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// The administrator prompt (2 Dec 2026): Sign in (uid 0, on its hidden
	// desktop) reads the desktop that is on screen, to show it dimmed
	// behind the question. No switch happens during the read.
	static	bool				R5ReadShownScreen(ServerBitmap* bitmap,
									bool drawCursor, BRect bounds);
// SPDX-SnippetEnd

private:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			Desktop*			_CreateDesktop(uid_t userID,
									const char* targetScreen,
									bool startHidden = false);
			status_t			_ActivateDesktop(Desktop* target);
			status_t			_DestroyDesktop(uid_t userID);
			void				_FillDesktopInfo(BMessage* reply);
	static	void				_AdminHandler(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
			void				_HandleAdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);
	static	status_t			_PortProxyThread(void* data);
			void				_PortProxyLoop();
			bool				_VerifiedSender(const BMessage* message,
									uid_t& _uid, team_id& _team) const;
// SPDX-SnippetEnd
	virtual	Desktop*			_FindDesktop(uid_t userID,
									const char* targetScreen);

			void				_LaunchInputServer();

private:
			BObjectList<Desktop> fDesktops;
			BLocker				fDesktopLock;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			port_id				fAdminPort;
			port_id				fPublicPort;
			thread_id			fProxyThread;
			uint8				fProxySecret[16];
// SPDX-SnippetEnd
};


extern BitmapManager *gBitmapManager;
extern port_id gAppServerPort;


#endif	/* APP_SERVER_H */
