/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * When the computer goes to sleep by itself (docs/POWER.md, section 6, "When it
 * sleeps"): after a time without use, when the lid closes, and with the power
 * button. It only decides: it asks no device and calls no service, so that
 * scripts/test-sleep-order.sh can play a whole day in a moment.
 */
#ifndef _SLEEP_DECISION_H
#define _SLEEP_DECISION_H


#include <SupportDefs.h>


enum sleep_cause {
	kSleepAsked = 0,
		// a program of an administrator, the power button or the sleep button
	kSleepUnused,
	kSleepLid
};

enum lid_action {
	kLidNothing,
	kLidDisplayOff,
	kLidSleep
};

enum sleep_step {
	kStepNone,
	kStepSleep,
	kStepDisplayOff,
	kStepDisplayOn
};


/*!	What the service knows when it asks. */
struct sleep_facts {
	bigtime_t	now;
	bigtime_t	idle;
		// since the last key, click or movement
	bool		sleepWorks;
	int32		minutes;
		// "Put the computer to sleep after", for the power source; 0 is never
	bool		held;
		// a program keeps the computer awake, sound plays, files are copied
	lid_action	lid;
	bool		externalDisplay;
		// the lid may be closed: "Stay awake when an external display is
		// connected" is on,
		// and there is one. Only looked at while NeedsDisplays()
};


class SleepDecision {
public:
	static const bigtime_t	kMinute = 60000000;
	static const bigtime_t	kLidAgain = 30000000;
		// awake with the lid closed and nobody there: it was woken in a bag
	static const bigtime_t	kWakeInput = 2000000;
		// input this soon after a wake is what woke it, not somebody who
		// works, and so is a press of the button

	SleepDecision()
		:
		fQuietSince(0),
		fWokeAt(0),
		fCauseAt(0),
		fLidClosed(false),
		fLidPending(false),
		fLidAgain(false),
		fLidTurnedOff(false),
		fAsleep(false),
		fSaidHeld(false)
	{
	}

	/*!	Something other than input starts the time again: the plug was put in or
		pulled out.
	*/
	void Used(bigtime_t now)
	{
		fQuietSince = now;
	}

	bool LidClosed() const
	{
		return fLidClosed;
	}

	/*!	Whether the next answer depends on the displays. The service asks
		app_server only then.
	*/
	bool NeedsDisplays() const
	{
		return fLidPending || fLidAgain || fLidTurnedOff;
	}

	//!	The lid at the start. A computer that starts with it closed stays on.
	void SetLid(bool closed)
	{
		fLidClosed = closed;
	}

	sleep_step CloseLid(const sleep_facts& facts)
	{
		fLidClosed = true;
		fLidPending = true;
		return _Lid(facts);
	}

	void OpenLid()
	{
		fLidClosed = false;
		fLidPending = false;
		fLidAgain = false;
		fLidTurnedOff = false;
	}

	//!	The display went off because the lid is closed.
	void LidTurnedOff()
	{
		fLidTurnedOff = true;
	}

	/*!	Every few seconds. "_cause" is set with kStepSleep. */
	sleep_step Tick(const sleep_facts& facts, sleep_cause* _cause)
	{
		if (fAsleep)
			return kStepNone;

		if (fLidTurnedOff && facts.externalDisplay) {
			// An external display was connected with the lid closed. Without
			// this it stays dark, because input does not turn it on either.
			fLidTurnedOff = false;
			fLidPending = true;
			fQuietSince = facts.now;
			return kStepDisplayOn;
		}

		if (fLidPending) {
			// The external display was pulled out with the lid closed, or the
			// lid closed during a sleep that did not go on.
			sleep_step step = _Lid(facts);
			if (step != kStepNone) {
				*_cause = kSleepLid;
				return step;
			}
		}

		if (fLidAgain) {
			bigtime_t awake = facts.now - fWokeAt;
			if (facts.externalDisplay) {
				// As when the lid closed: it waits until that is pulled out.
				fLidAgain = false;
				fLidPending = true;
			} else if (facts.idle + kWakeInput < awake) {
				// Somebody uses it like this.
				fLidAgain = false;
			} else if (awake >= kLidAgain) {
				fLidAgain = false;
				if (facts.lid == kLidSleep && facts.sleepWorks) {
					*_cause = kSleepLid;
					return kStepSleep;
				}
			}
		}

		if (facts.held)
			fQuietSince = facts.now;
		bigtime_t quiet = facts.now - fQuietSince;
		if (facts.idle < quiet)
			quiet = facts.idle;
		if (!facts.sleepWorks || facts.minutes <= 0
			|| quiet < (bigtime_t)facts.minutes * kMinute)
			return kStepNone;

		*_cause = kSleepUnused;
		return kStepSleep;
	}

	/*!	Whether the hold is the reason that it does not sleep. True once for each
		time, for the syslog.
	*/
	bool HeldBack(const sleep_facts& facts)
	{
		bool held = facts.held && facts.sleepWorks && facts.minutes > 0
			&& facts.idle >= (bigtime_t)facts.minutes * kMinute;
		bool first = held && !fSaidHeld;
		fSaidHeld = held;
		return first;
	}

	//!	A press of the power button that is not the one that woke it.
	bool IsPress(bigtime_t now) const
	{
		return !fAsleep && (fWokeAt == 0 || now - fWokeAt >= kWakeInput);
	}

	//!	The programs are told now.
	void Started(bigtime_t now)
	{
		fAsleep = true;
		fCauseAt = now;
	}

	/*!	Whether the reason is still there after the programs had their time:
		somebody touched the computer, or opened the lid. A hold that began
		meanwhile does not count: a program cannot refuse a sleep.
	*/
	bool StillWanted(sleep_cause cause, bigtime_t now, bigtime_t idle) const
	{
		switch (cause) {
			case kSleepUnused:
				return idle >= now - fCauseAt;
			case kSleepLid:
				return fLidClosed;
			default:
				return true;
		}
	}

	/*!	It is over. "slept": it did sleep and woke. Otherwise it stayed awake,
		and the time starts again: a driver that cannot sleep is not asked every
		few seconds.
	*/
	void Ended(bigtime_t now, bool slept, lid_action lid)
	{
		fAsleep = false;
		fQuietSince = now;
		if (!slept)
			return;
		fWokeAt = now;
		fLidAgain = fLidClosed && lid == kLidSleep;
		if (fLidAgain)
			fLidPending = false;
	}

private:
	sleep_step _Lid(const sleep_facts& facts)
	{
		if (facts.lid == kLidNothing) {
			fLidPending = false;
			return kStepNone;
		}
		if (facts.externalDisplay)
			return kStepNone;
				// asked again on every tick
		if (fAsleep)
			return kStepNone;
		fLidPending = false;
		return facts.lid == kLidSleep && facts.sleepWorks
			? kStepSleep : kStepDisplayOff;
	}

	bigtime_t	fQuietSince;
		// the time without use counts from here at the earliest
	bigtime_t	fWokeAt;
	bigtime_t	fCauseAt;
	bool		fLidClosed;
	bool		fLidPending;
		// it closed, and what that does still waits for the displays
	bool		fLidAgain;
		// the computer woke with the lid closed
	bool		fLidTurnedOff;
	bool		fAsleep;
	bool		fSaidHeld;
};


/*!	When the person hears that the computer stayed awake (owner, 25 Dec 2026:
	always). A notification is on screen for a few seconds, so it waits until
	somebody is there. That also keeps the time without use, which can be
	refused every few minutes, to one notification: the last one, when somebody
	uses the computer again.
*/
class SleepNotice {
public:
	SleepNotice()
		:
		fSince(0),
		fCause(kSleepAsked),
		fPending(false)
	{
	}

	void Refused(sleep_cause cause, bigtime_t now)
	{
		fSince = now;
		fCause = cause;
		fPending = true;
	}

	//!	It was told, or the computer did sleep after all.
	void Clear()
	{
		fPending = false;
	}

	bool IsPending() const
	{
		return fPending;
	}

	/*!	"idle": since the last input. Whoever asked for the sleep is there; an
		open lid, or input after the refusal, says so for the other causes.
	*/
	bool IsDue(bigtime_t now, bigtime_t idle, bool lidClosed) const
	{
		if (!fPending)
			return false;
		return fCause == kSleepAsked || (fCause == kSleepLid && !lidClosed)
			|| now - idle > fSince;
	}

private:
	bigtime_t	fSince;
	sleep_cause	fCause;
	bool		fPending;
};


#endif	// _SLEEP_DECISION_H
