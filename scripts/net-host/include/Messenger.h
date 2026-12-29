/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md).
#ifndef _MESSENGER_H
#define _MESSENGER_H


#include <SupportDefs.h>


class BHandler;
class BMessage;


class BMessenger {
public:
								BMessenger() {}
			status_t			SendMessage(BMessage* message,
									BHandler* reply = NULL,
									bigtime_t timeout = 0) const
									{ return B_OK; }
			bool				operator==(const BMessenger& other) const
									{ return true; }

private:
			int32				fReserved[6];
};


#endif	// _MESSENGER_H
