/*	
 * Copyright (c) 2000-2008, Ingo Weinhold <ingo_weinhold@gmx.de>,
 * Copyright (c) 2000-2008, Stephan Aßmus <superstippi@gmx.de>,
 * All Rights Reserved. Distributed under the terms of the MIT license.
 */
#include <Message.h>

#include "MessageEvent.h"


MessageEvent::MessageEvent(bigtime_t time, BHandler* handler, uint32 command)
	: Event(time),
	  AbstractLOAdapter(handler),
	  fMessage(command)
{
}


MessageEvent::MessageEvent(bigtime_t time, BHandler* handler,
		const BMessage& message)
	: Event(time),
	  AbstractLOAdapter(handler),
	  fMessage(message)
{
}


MessageEvent::MessageEvent(bigtime_t time, const BMessenger& messenger)
	: Event(time),
	  AbstractLOAdapter(messenger)
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Delivers \a message through \a messenger, which fails quietly when its
	looper is gone, unlike a BHandler pointer (#3647).
*/
MessageEvent::MessageEvent(bigtime_t time, const BMessenger& messenger,
		const BMessage& message)
	: Event(time),
	  AbstractLOAdapter(messenger),
	  fMessage(message)
{
}
// SPDX-SnippetEnd


MessageEvent::~MessageEvent()
{
}


void
MessageEvent::Execute()
{
	BMessage msg(fMessage);
	msg.AddInt64("time", Time());
	DeliverMessage(msg);
}

