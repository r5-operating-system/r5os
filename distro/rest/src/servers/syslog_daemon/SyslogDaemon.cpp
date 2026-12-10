/*
 * Copyright 2003-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */


#include "SyslogDaemon.h"

#include <stdio.h>
#include <string.h>

#include <Alert.h>
#include <Catalog.h>
#include <FindDirectory.h>
#include <Font.h>
#include <Path.h>
#include <TextView.h>

#include <LaunchRoster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd
#include <syscalls.h>
#include <syslog_daemon.h>

#include "listener_output.h"
#include "syslog_output.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "SyslogDaemon"


static const int32 kQuitDaemon = 'quit';


SyslogDaemon::SyslogDaemon()
	:
	BServer(B_SYSTEM_LOGGER_SIGNATURE, false, NULL),
	fHandlerLock("handler lock")
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	,
	fAdminPort(-1)
// SPDX-SnippetEnd
{
}


void
SyslogDaemon::ReadyToRun()
{
	fPort = BLaunchRoster().GetPort("logger");
	fDaemon = spawn_thread(_DaemonThread, "daemon", B_NORMAL_PRIORITY, this);

	if (fPort >= 0 && fDaemon >= 0) {
		_kern_register_syslog_daemon(fPort);

		init_syslog_output(this);
		init_listener_output(this);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (r5_admin_port_start("syslog admin", &SyslogDaemon::_AdminRequest,
				this, &fAdminPort) != B_OK) {
			fAdminPort = -1;
		}
// SPDX-SnippetEnd

		resume_thread(fDaemon);
	} else
		Quit();
}


void
SyslogDaemon::AboutRequested()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// This daemon runs as uid 0 and any program can send it
	// B_ABOUT_REQUESTED: it shows no window (root services audit R18).
// SPDX-SnippetEnd
}


bool
SyslogDaemon::QuitRequested()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Any program can send B_QUIT_REQUESTED, and the log would stop for
	// everyone (root services audit R18). The daemon stops with the system;
	// the registrar's shutdown goes on without waiting for it.
	return false;
// SPDX-SnippetEnd
}


void
SyslogDaemon::MessageReceived(BMessage* message)
{
	switch (message->what) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Every log line goes to a listener, also those of other accounts:
		// listeners are taken only on the admin port, from uid 0 (root
		// services audit R18). Here only the port is answered.
		case R5_ADMIN_PORT_REQUEST:
			r5_admin_port_reply(message, fAdminPort);
			break;
		case SYSLOG_ADD_LISTENER:
		case SYSLOG_REMOVE_LISTENER:
			break;
// SPDX-SnippetEnd

		default:
			BApplication::MessageReceived(message);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*static*/ void
SyslogDaemon::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* /*cookie*/)
{
	if (sender.uid != 0) {
		reply->AddInt32("error", B_NOT_ALLOWED);
		return;
	}
	BMessenger messenger;
	if (request->FindMessenger("target", &messenger) != B_OK) {
		reply->AddInt32("error", B_BAD_VALUE);
		return;
	}
	status_t status = B_BAD_VALUE;
	if (request->what == SYSLOG_ADD_LISTENER)
		status = add_listener(&messenger);
	else if (request->what == SYSLOG_REMOVE_LISTENER) {
		remove_listener(&messenger);
		status = B_OK;
	}
	reply->AddInt32("error", status);
}


// SPDX-SnippetEnd
void
SyslogDaemon::AddHandler(handler_func function)
{
	fHandlers.AddItem((void*)function);
}


void
SyslogDaemon::_Daemon()
{
	char buffer[SYSLOG_MESSAGE_BUFFER_SIZE + 1];
	syslog_message& message = *(syslog_message*)buffer;
	int32 code;

	while (true) {
		ssize_t bytesRead = read_port(fPort, &code, &message, sizeof(buffer));
		if (bytesRead == B_INTERRUPTED)
			continue;
		if (bytesRead == B_BAD_PORT_ID) {
			// we've been quit
			break;
		}

		if (code == kQuitDaemon)
			return;

		// if we don't get what we want, ignore it
		if (bytesRead < (ssize_t)(offsetof(syslog_message, message) + 1)
			|| code != SYSLOG_MESSAGE)
			continue;

		// add terminating null byte
		message.message[bytesRead - offsetof(syslog_message, message)] = '\0';

		if (message.message[0] == '\0') {
			// ignore empty messages
			continue;
		}

		fHandlerLock.Lock();

		for (int32 i = fHandlers.CountItems(); i-- > 0;) {
			handler_func handle = (handler_func)fHandlers.ItemAt(i);
			handle(message);
		}

		fHandlerLock.Unlock();
	}
}


int32
SyslogDaemon::_DaemonThread(void* data)
{
	((SyslogDaemon*)data)->_Daemon();
	return B_OK;
}


// #pragma mark -


int
main(int argc, char** argv)
{
	SyslogDaemon daemon;
	daemon.Run();

	return 0;
}
