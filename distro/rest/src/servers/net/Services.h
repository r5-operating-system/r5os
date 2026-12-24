/*
 * Copyright 2006-2015, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef SERVICES_H
#define SERVICES_H


#include <Handler.h>
#include <Locker.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
// SPDX-SnippetEnd

#include <map>
#include <string>
#include <sys/select.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <vector>
// SPDX-SnippetEnd


struct service;
struct service_connection;
typedef std::map<std::string, service*> ServiceNameMap;
typedef std::map<int, service_connection*> ServiceSocketMap;


class Services : public BHandler {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Starts no service yet: send kMsgUpdateServices with the settings
			// after AddHandler(). A service that ends by itself is reported
			// to this handler, which needs its looper for that.
								Services();
// SPDX-SnippetEnd
	virtual						~Services();

			status_t			InitCheck() const;

	virtual void				MessageReceived(BMessage* message);

private:
			void				_NotifyListener(bool quit = false);
			void				_UpdateMinMaxSocket(int socket);
			status_t			_StartService(struct service& service);
			status_t			_StopService(struct service* service);
			status_t			_ToService(const BMessage& message,
									struct service*& service);
			void				_Update(const BMessage& services);
			status_t			_LaunchService(struct service& service,
									int socket);
			status_t			_Listener();
	static	status_t			_Listener(void* self);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			void				_WatchProcess(pid_t process);
	static	status_t			_ProcessWaiter(void* data);
			void				_ProcessExited(pid_t process);
			void				_NotifyWatchers();
// SPDX-SnippetEnd

private:
			thread_id			fListener;
			BLocker				fLock;
			ServiceNameMap		fNameMap;
			ServiceSocketMap	fSocketMap;
			uint32				fUpdate;
			int					fReadPipe;
			int					fWritePipe;
			int					fMinSocket;
			int					fMaxSocket;
			fd_set				fSet;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			std::vector<BMessenger> fWatchers;
// SPDX-SnippetEnd
};


const static uint32 kMsgUpdateServices = 'srvU';


#endif	// SERVICES_H
