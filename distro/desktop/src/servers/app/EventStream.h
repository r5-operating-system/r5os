/*
 * Copyright 2005, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Axel Dörfler, axeld@pinc-software.de
 */
#ifndef EVENT_STREAM_H
#define EVENT_STREAM_H


#include <LinkReceiver.h>
#include <MessageQueue.h>
#include <Messenger.h>


struct shared_cursor;


class EventStream {
	public:
		EventStream();
		virtual ~EventStream();

		virtual bool IsValid() = 0;
		virtual void SendQuit() = 0;

		virtual bool SupportsCursorThread() const;

		virtual void UpdateScreenBounds(BRect bounds) = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// IS_SCREEN_BOUNDS_UPDATED with the R5 fields (the main screen and
		// every screen, docs/DISPLAY-CORE.md). The default sends only the
		// bounds through UpdateScreenBounds().
		virtual void R5UpdateScreens(const BMessage& update);
// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Tells input_server's touch filter what is under the finger of
		// this touch (r5_touch_target, R5TouchEvents.h).
		virtual void R5TouchTarget(int32 serial, int32 target);
		// SPDX-SnippetEnd

		virtual bool GetNextEvent(BMessage** _event) = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT
			// _event is NULL when there was none within the timeout
		void SetEventTimeout(bigtime_t timeout) { fEventTimeout = timeout; }
// SPDX-SnippetEnd
		virtual status_t GetNextCursorPosition(BPoint& where,
				bigtime_t timeout = B_INFINITE_TIMEOUT);

		virtual status_t InsertEvent(BMessage* event) = 0;

		virtual BMessage* PeekLatestMouseMoved() = 0;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 DruSatori
// SPDX-License-Identifier: MIT

	protected:
		// only used by the event loop
		bigtime_t fEventTimeout;
// SPDX-SnippetEnd
};


class InputServerStream : public EventStream {
	public:
		InputServerStream(BMessenger& inputServerMessenger);
#if TEST_MODE
		InputServerStream();
#endif

		virtual ~InputServerStream();

		virtual bool IsValid();
		virtual void SendQuit();

		virtual bool SupportsCursorThread() const { return fCursorSemaphore >= B_OK; }

		virtual void UpdateScreenBounds(BRect bounds);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		virtual void R5UpdateScreens(const BMessage& update);
// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		virtual void R5TouchTarget(int32 serial, int32 target);
		// SPDX-SnippetEnd

		virtual bool GetNextEvent(BMessage** _event);
		virtual status_t GetNextCursorPosition(BPoint& where,
				bigtime_t timeout = B_INFINITE_TIMEOUT);

		virtual status_t InsertEvent(BMessage* event);

		virtual BMessage* PeekLatestMouseMoved();

	private:
		status_t _MessageFromPort(BMessage** _message,
			bigtime_t timeout = B_INFINITE_TIMEOUT);

		BMessenger fInputServer;
		BMessageQueue fEvents;
		port_id	fPort;
		bool	fQuitting;
		sem_id	fCursorSemaphore;
		area_id	fCursorArea;
		shared_cursor* fCursorBuffer;
		BMessage* fLatestMouseMoved;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		port_id	fAdminPort;
// SPDX-SnippetEnd
};

#endif	/* EVENT_STREAM_H */
