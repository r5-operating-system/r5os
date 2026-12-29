/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): nothing runs.
#ifndef _LOOPER_H
#define _LOOPER_H


#include <Handler.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>


class BLooper : public BHandler {
public:
								BLooper(const char* name = NULL) {}
	virtual						~BLooper() {}

			bool				Lock() { return true; }
			void				Unlock() {}
			thread_id			Run() { return 1; }
	virtual	void				Quit() { delete this; }
	virtual	void				MessageReceived(BMessage* message) {}
};


#endif	// _LOOPER_H
