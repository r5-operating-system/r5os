/*
 * Copyright 2003-2015, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */


#include "listener_output.h"

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <new>
// SPDX-SnippetEnd


static BLocker sLocker;
static BList sListeners;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A listener is a copy, owned here (the messenger given was on the
// caller's stack). At most this many; a listener whose port is full
// misses a line instead of stopping the log (root services audit R18).
static const int32 kMaxListeners = 16;
// SPDX-SnippetEnd


static void
listener_output(syslog_message& message)
{
	// compose the message to be sent to all listeners; just convert
	// the syslog_message into a BMessage
	BMessage output(SYSLOG_MESSAGE);

	output.AddInt32("from", message.from);
	output.AddInt32("when", message.when);
	output.AddString("ident", message.ident);
	output.AddString("message", message.message);
	output.AddInt32("options", message.options);
	output.AddInt32("priority", message.priority);

	sLocker.Lock();

	for (int32 i = sListeners.CountItems(); i-- > 0;) {
		BMessenger* target = (BMessenger*)sListeners.ItemAt(i);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status_t status = target->SendMessage(&output, (BHandler*)NULL, 0);
		if (status < B_OK && status != B_WOULD_BLOCK
			&& status != B_TIMED_OUT) {
			// remove targets once they can't be reached anymore
			sListeners.RemoveItem(target);
			delete target;
		}
// SPDX-SnippetEnd
	}

	sLocker.Unlock();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
remove_listener(BMessenger* messenger)
{
	if (sLocker.Lock()) {
		for (int32 i = sListeners.CountItems(); i-- > 0;) {
			BMessenger* target = (BMessenger*)sListeners.ItemAt(i);
			if (*target == *messenger) {
				sListeners.RemoveItem(i);
				delete target;
			}
		}

		sLocker.Unlock();
	}
}


status_t
add_listener(BMessenger* messenger)
{
	if (!messenger->IsValid())
		return B_BAD_VALUE;
	if (!sLocker.Lock())
		return B_ERROR;

	status_t status = B_OK;
	for (int32 i = 0; i < sListeners.CountItems(); i++) {
		if (*(BMessenger*)sListeners.ItemAt(i) == *messenger) {
			sLocker.Unlock();
			return B_OK;
		}
	}
	if (sListeners.CountItems() >= kMaxListeners)
		status = B_NO_MEMORY;
	else {
		BMessenger* copy = new(std::nothrow) BMessenger(*messenger);
		if (copy == NULL || !sListeners.AddItem(copy)) {
			delete copy;
			status = B_NO_MEMORY;
		}
	}

	sLocker.Unlock();
	return status;
}
// SPDX-SnippetEnd


void
init_listener_output(SyslogDaemon* daemon)
{
	daemon->AddHandler(listener_output);
}

