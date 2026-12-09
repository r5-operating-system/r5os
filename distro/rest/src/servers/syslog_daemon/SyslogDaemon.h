/*
 * Copyright 2003-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef _SYSLOG_DAEMON_H_
#define _SYSLOG_DAEMON_H_


#include <Locker.h>
#include <List.h>
#include <Server.h>
#include <OS.h>

#include <syslog_daemon.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Admin.h>
// SPDX-SnippetEnd


typedef void (*handler_func)(syslog_message&);


class SyslogDaemon : public BServer {
public:
								SyslogDaemon();

	virtual	void				ReadyToRun();
	virtual	void				AboutRequested();
	virtual	bool				QuitRequested();
	virtual	void				MessageReceived(BMessage* message);

			void				AddHandler(handler_func function);

private:
			void				_Daemon();
	static	int32				_DaemonThread(void* data);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	static	void				_AdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
// SPDX-SnippetEnd

private:
			thread_id			fDaemon;
			port_id				fPort;

			BLocker				fHandlerLock;
			BList				fHandlers;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			port_id				fAdminPort;
// SPDX-SnippetEnd
};


#endif	/* _SYSLOG_DAEMON_H_ */
