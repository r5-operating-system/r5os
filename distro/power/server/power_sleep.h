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

#include "sleep_decision.h"


/*!	Who has to know about a sleep. PowerPolicy is one. */
class PowerSleepListener {
public:
	virtual						~PowerSleepListener() {}

	virtual	void				GetSleepWatchers(
									std::vector<BMessenger>& watchers) = 0;
	virtual	bool				SleepStillWanted(sleep_cause cause) = 0;
									// after the programs had their time
	virtual	void				AboutToSleep() = 0;
									// the last thing before the kernel
	virtual	status_t			SleepScreens(bool sleep) = 0;
									// all screens off, and on again.
									// B_NOT_SUPPORTED: not with this
									// graphics card. B_DEV_NOT_READY:
									// they stay dark, whatever was tried
	virtual	uint32				WakeSources() = 0;
									// what may wake the computer:
									// R5_WAKE_CHOICES
	virtual	void				DidWake(const BMessage& message,
									sleep_cause cause) = 0;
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

			status_t			Start(sleep_cause cause, uint32 wakeAfter,
									BString& reason);
									// B_OK: under way, the watchers hear how
									// it ends. Else: awake, and why
			bool				IsBusy();
			status_t			Allow();
									// again, after a wake that failed
			void				Recover();
	static	void				GetOffReason(BString& reason);

private:
	static	status_t			_Thread(void* self);
	static	status_t			_RecoverThread(void* self);
			void				_Sleep();
			status_t			_Enter(char* text, size_t size);
			status_t			_ScreensOn();

			PowerSleepListener*	fListener;
			BLocker				fLock;
			thread_id			fThread;
			bool				fBusy;
			sleep_cause			fCause;
			uint32				fWakeAfter;
};


#endif	// _POWER_SLEEP_H
