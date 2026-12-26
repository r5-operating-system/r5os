/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "power_sleep.h"

#include <string.h>
#include <syslog.h>

#include <AutoLocker.h>
#include <PowerRoster.h>

#include <PowerProtocol.h>
#include <PowerTell.h>
#include <r5_sleep_request.h>
#include <syscalls.h>


PowerSleep::PowerSleep(PowerSleepListener* listener)
	:
	fListener(listener),
	fLock("power sleep"),
	fThread(-1),
	fBusy(false),
	fCause(kSleepAsked),
	fWakeAfter(0)
{
}


PowerSleep::~PowerSleep()
{
	status_t result;
	if (fThread >= 0)
		wait_for_thread(fThread, &result);
}


status_t
PowerSleep::Start(sleep_cause cause, uint32 wakeAfter, BString& reason)
{
	AutoLocker<BLocker> locker(fLock);
	if (fBusy) {
		reason = "the computer is already going to sleep";
		return B_BUSY;
	}

	// Before any program hears about it: a computer that cannot sleep says
	// so at once.
	char text[R5_SLEEP_REASON_LENGTH] = "";
	status_t status = _kern_r5_sleep(R5_SLEEP_CHECK, 0, 0, text,
		sizeof(text));
	if (status != B_OK) {
		reason = text[0] != '\0' ? text : strerror(status);
		syslog(LOG_INFO, "power_daemon: staying awake: %s\n",
			reason.String());
		return status;
	}

	if (fThread >= 0) {
		status_t result;
		wait_for_thread(fThread, &result);
			// the one of the last sleep, which is done
	}
	fCause = cause;
	fWakeAfter = wakeAfter;
	fBusy = true;
	fThread = spawn_thread(&_Thread, "power sleep", B_NORMAL_PRIORITY, this);
	status = fThread < 0 ? fThread : resume_thread(fThread);
	if (status != B_OK) {
		if (fThread >= 0)
			kill_thread(fThread);
		fThread = -1;
		fBusy = false;
		reason = strerror(status);
	}
	return status;
}


bool
PowerSleep::IsBusy()
{
	AutoLocker<BLocker> locker(fLock);
	return fBusy;
}


status_t
PowerSleep::Allow()
{
	return _kern_r5_sleep(R5_SLEEP_ALLOW, 0, 0, NULL, 0);
}


/*!	Once, when the service starts. The one before it may have ended while the
	screens were off for a sleep, and then nobody else turns them on. They stay
	as they are when they are on. When they do not come on, the computer
	restarts as after a sleep of this service (_ScreensOn()). In the thread of
	the sleeps: Start() waits for it, so no sleep comes in between.
*/
void
PowerSleep::Recover()
{
	if (_kern_r5_sleep(R5_SLEEP_IS_S0IX, 0, 0, NULL, 0) != 1)
		return;
	AutoLocker<BLocker> locker(fLock);
	if (fThread >= 0)
		return;
	fThread = spawn_thread(&_RecoverThread, "power screens on",
		B_NORMAL_PRIORITY, this);
	if (fThread >= 0 && resume_thread(fThread) != B_OK) {
		kill_thread(fThread);
		fThread = -1;
	}
}


/*!	Why sleep is off after a wake that failed, in the kernel's words. Only while
	BPowerRoster::WakeFailed(): then the kernel asks no driver for this.
*/
/*static*/ void
PowerSleep::GetOffReason(BString& reason)
{
	char text[R5_SLEEP_REASON_LENGTH] = "";
	_kern_r5_sleep(R5_SLEEP_CHECK, 0, 0, text, sizeof(text));
	reason = text;
}


/*static*/ status_t
PowerSleep::_RecoverThread(void* self)
{
	((PowerSleep*)self)->_ScreensOn();
	return B_OK;
}


/*static*/ status_t
PowerSleep::_Thread(void* self)
{
	((PowerSleep*)self)->_Sleep();
	return B_OK;
}


/*!	B_TIMED_OUT: app_server may still be at it, so it is asked once more. When
	it is done by then, this one does nothing.

	B_DEV_NOT_READY: its driver has no picture after all it could try. Nobody can
	use the computer then, whether it slept or not, so it restarts. The kernel
	only does that when this service turned the screens off, or the one before
	it that is gone, and says why after the start. No other error is a reason:
	with no answer the screens may be on.
*/
status_t
PowerSleep::_ScreensOn()
{
	status_t status = fListener->SleepScreens(false);
	if (status == B_TIMED_OUT)
		status = fListener->SleepScreens(false);
	if (status == B_OK || status == B_NOT_SUPPORTED)
		_kern_r5_sleep(R5_SLEEP_SCREENS_ON, 0, 0, NULL, 0);
	else if (status == B_DEV_NOT_READY) {
		status_t restart = _kern_r5_sleep(R5_SLEEP_RESTART, 0, 0, NULL, 0);
		syslog(LOG_ERR, "power_daemon: the screens did not come back; "
			"restarting the computer: %s\n", strerror(restart));
	}
	return status;
}


/*!	The sleep itself. In S0ix nothing turns the screens off but their own
	driver, which is a part of app_server: so they go off while the programs
	still run, and on again once they run again, whatever came of the sleep. The
	kernel hears it before they go off, so that it also knows it when this
	service ends in between.
	\a text: why it stayed awake, or what did not come back.
*/
status_t
PowerSleep::_Enter(char* text, size_t size)
{
	bool screens = false;
	if (_kern_r5_sleep(R5_SLEEP_IS_S0IX, 0, 0, NULL, 0) == 1) {
		_kern_r5_sleep(R5_SLEEP_SCREENS_OFF, 0, 0, NULL, 0);
		status_t status = fListener->SleepScreens(true);
		screens = status == B_OK;
		if (status == B_NOT_SUPPORTED)
			_kern_r5_sleep(R5_SLEEP_SCREENS_ON, 0, 0, NULL, 0);
		else if (status != B_OK) {
			// It may have been too late to answer only: then they are off.
			_ScreensOn();
			strlcpy(text, "the screens do not turn off", size);
			return status;
		}
	}

	status_t status = _kern_r5_sleep(R5_SLEEP_ENTER, fWakeAfter,
		fListener->WakeSources(), text, size);

	if (screens && _ScreensOn() != B_OK && text[0] == '\0')
		strlcpy(text, "the screens did not come back", size);
	return status;
}


void
PowerSleep::_Sleep()
{
	std::vector<BMessenger> watchers;
	fListener->GetSleepWatchers(watchers);

	BMessage message(kMsgPowerChanged);
	message.AddInt32("change", B_POWER_WILL_SLEEP);
	std::vector<BMessenger> late;
	power_tell_and_wait(watchers, message, kPowerSleepNotice, &late);
	for (size_t i = 0; i < late.size(); i++) {
		team_info info;
		if (get_team_info(late[i].Team(), &info) != B_OK)
			continue;
		syslog(LOG_INFO, "power_daemon: not ready for the sleep after %d s: "
			"%s (team %d)\n", (int)(kPowerSleepNotice / 1000000), info.args,
			(int)info.team);
	}

	// This thread stands still in here while the computer sleeps.
	char text[R5_SLEEP_REASON_LENGTH] = "";
	status_t status = B_CANCELED;
	if (fListener->SleepStillWanted(fCause)) {
		fListener->AboutToSleep();
		status = _Enter(text, sizeof(text));
	} else
		strlcpy(text, "somebody uses the computer", sizeof(text));
	if (status == B_OK) {
		syslog(LOG_INFO, "power_daemon: slept and woke%s%s\n",
			text[0] != '\0' ? ", but " : "", text);
	} else {
		if (text[0] == '\0')
			strlcpy(text, strerror(status), sizeof(text));
		syslog(LOG_INFO, "power_daemon: stayed awake: %s\n", text);
	}

	sleep_cause cause = fCause;
	{
		// Before the watchers hear it: one of them may ask for the next.
		AutoLocker<BLocker> locker(fLock);
		fBusy = false;
	}

	BMessage wake(kMsgPowerChanged);
	wake.AddInt32("change", B_POWER_DID_WAKE);
	wake.AddInt32("status", status);
	if (text[0] != '\0')
		wake.AddString("reason", text);
			// after a wake: a device that did not come back
	fListener->DidWake(wake, cause);
}
