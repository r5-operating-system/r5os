/*
 * Copyright 2003-2009, Haiku, Inc. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Jonas Sundström, jonas@kirilla.com
 */

/*
 * R5 modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above
 * still cover the original work.
 */
#ifndef _ZIPPER_THREAD_H
#define _ZIPPER_THREAD_H


#include <stdio.h>
#include <stdlib.h>

#include <Entry.h>
#include <Message.h>
#include <Messenger.h>
#include <String.h>
#include <Window.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <deque>

#include <R5Archive.h>
// SPDX-SnippetEnd

#include "GenericThread.h"


class ZipperThread : public GenericThread {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// "format" is an Archive Kit format name, such as "zip" (#5005): the
	// archive is made with BArchiveWriter, no longer with /bin/zip.
							ZipperThread(BMessage* refsMessage,
								BWindow* window, const char* format);
							~ZipperThread();

			// Pause and go on between two entries, while the window asks
			// whether to stop.
			void			PauseZipping();
			void			ResumeZipping();
// SPDX-SnippetEnd

protected:
	virtual	status_t		ThreadStartup();
	virtual	status_t		ExecuteUnit();
	virtual	status_t		ThreadShutdown();

	virtual	void			ThreadStartupFailed(status_t status);
	virtual	void			ExecuteUnitFailed(status_t status);
	virtual	void			ThreadShutdownFailed(status_t status);

private:
			void			_SendMessageToWindow(uint32 what,
								const char* name = NULL,
								const char* value = NULL);

			status_t		_SelectInTracker();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// One entry still to add: where it is, and its path in the
			// archive.
			struct Pending {
				entry_ref	ref;
				BString		path;
			};

			status_t		_Add(const Pending& pending);

			BMessenger		fWindowMessenger;
			BString			fFormat;
			BArchiveKit::BArchiveWriter* fWriter;
			std::deque<Pending> fPending;
			bool			fFinished;
			int32			fPaused;
// SPDX-SnippetEnd
			entry_ref		fOutputEntryRef;
};

#endif	// _ZIPPER_THREAD_H
