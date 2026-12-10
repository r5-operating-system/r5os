/*
 * Copyright 2006-2020, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Michael Lotz <mmlr@mlotz.ch>
 */

#include "usb_private.h"


Object::Object(Stack *stack, BusManager *bus)
	:	fParent(NULL),
		fBusManager(bus),
		fStack(stack),
		fUSBID(fStack->GetUSBID(this))
{
}


Object::Object(Object *parent)
	:	fParent(parent),
		fBusManager(parent->GetBusManager()),
		fStack(parent->GetStack()),
		fUSBID(fStack->GetUSBID(this))
{
}


Object::~Object()
{
	PutUSBID();
}


void
Object::PutUSBID(bool waitForIdle)
{
	if (fUSBID != UINT32_MAX) {
		fStack->PutUSBID(this);
		fUSBID = UINT32_MAX;
	}

	if (waitForIdle)
		WaitForIdle();
}


void
Object::WaitForIdle()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// An isochronous transfer can finish several frames after it was
	// cancelled. Two milliseconds is not enough. 5000 tries is half a
	// second. Do not use the 2 second budget from the original note.
	int32 retries = 5000;
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	while (CountReferences() != 1 && retries-- > 0)
	// SPDX-SnippetEnd
		snooze(100);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The post-decrement is skipped when the count test short-circuits,
	// so an object that went idle on the last try left retries at 0 and
	// the old test panicked on a wait that had succeeded.
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 David Beckman
	// SPDX-License-Identifier: MIT
	if (CountReferences() != 1)
	// SPDX-SnippetEnd
		panic("USB object did not become idle! @! calling -m usb");
}


status_t
Object::SetFeature(uint16 selector)
{
	// to be implemented in subclasses
	TRACE_ERROR("set feature called\n");
	return B_ERROR;
}


status_t
Object::ClearFeature(uint16 selector)
{
	// to be implemented in subclasses
	TRACE_ERROR("clear feature called\n");
	return B_ERROR;
}


status_t
Object::GetStatus(uint16 *status)
{
	// to be implemented in subclasses
	TRACE_ERROR("get status called\n");
	return B_ERROR;
}
