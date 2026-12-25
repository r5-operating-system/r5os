/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Counts and erases beside the window.
 */
#ifndef CLEAN_LOOPER_H
#define CLEAN_LOOPER_H


#include <Looper.h>
#include <Message.h>
#include <Messenger.h>

#include <atomic>
#include <vector>

#include "CleanItems.h"


enum {
	kMsgCount = 'fwct',
	kMsgErase = 'fwer',
		// "item": int32, one for each. Only what the last count found goes.

	// to the window
	kMsgCounted = 'fwcd',
		// "item": int32, "files", "folders", "bytes", "failed": int64
		// and "disk": string, for each disk that has some of it, when not all
		// is on the start disk
	kMsgCountDone = 'fwco',
	kMsgProgress = 'fwpr',
		// "files": int64
	kMsgErased = 'fwed'
		// "files", "folders", "bytes", "failed": int64, "path": string,
		// "error": int32
		// and "open": string, a program that was opened meanwhile
};


class CleanLooper : public BLooper {
public:
							CleanLooper(const BMessenger& target);

	virtual	void			MessageReceived(BMessage* message);

			// From the window, when nothing runs. A Stop() that comes after
			// it counts, also when the work has not begun yet.
			void			Start(BMessage message);
			// From any thread. What runs ends after the file it is at.
			void			Stop();
			// With the looper locked: the last kMsgErased, also when the
			// window has not read it. Empty when nothing was erased.
			const BMessage&	Report() const { return fReport; }

private:
			void			_Count();
			void			_Erase(const BMessage* message);

			BMessenger		fTarget;
			std::atomic<bool> fStop;
			std::vector<CleanTarget> fCounted[kItemCount];
				// the places that had something in them
			BMessage		fReport;
};


#endif	// CLEAN_LOOPER_H
