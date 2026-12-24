/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _POWER_SLEEP_H
#define _POWER_SLEEP_H


#include <vector>

#include <Locker.h>
#include <Message.h>
#include <Messenger.h>
#include <OS.h>
#include <String.h>


/*!	Who has to know about a sleep. PowerPolicy is one. */
class PowerSleepListener {
public:
	virtual						~PowerSleepListener() {}

	virtual	void				GetSleepWatchers(
									std::vector<BMessenger>& watchers) = 0;
	virtual	void				DidWake(const BMessage& message) = 0;
									// kMsgPowerChanged, for every watcher
};


/*!	The power service's part of a sleep (docs/POWER.md, section 6): asks the
	kernel whether the computer can sleep, tells the programs, gives them five
	seconds in all, and tells them when it is over. The kernel does the rest.

	It runs in a thread of its own: the service's looper and its admin port
	stay free, for the programs that let go of a hold before the sleep.
*/
class PowerSleep {
public:
								PowerSleep(PowerSleepListener* listener);
								~PowerSleep();

			status_t			Start(uint32 wakeAfter, BString& reason);
									// B_OK: under way, the watchers hear how
									// it ends. Else: awake, and why
			status_t			Allow();
									// again, after a wake that failed

private:
	static	status_t			_Thread(void* self);
			void				_Sleep();

			PowerSleepListener*	fListener;
			BLocker				fLock;
			thread_id			fThread;
			bool				fBusy;
			uint32				fWakeAfter;
};


#endif	// _POWER_SLEEP_H
