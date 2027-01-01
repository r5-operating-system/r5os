/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5OS modifications in this file are MIT, like the original work. They are
 * wrapped in SPDX-Snippet markers. The copyright and license notice above still
 * cover the original work. The original is air/OS's power_policy.h (commit
 * a4ddc48124a9).
 */
#ifndef _POWER_POLICY_H
#define _POWER_POLICY_H


#include <Locker.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Message.h>
#include <Messenger.h>
#include <vector>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <set>

#include "power_holds.h"
#include "power_sleep.h"
// SPDX-SnippetEnd
#include <SupportDefs.h>


class BPath;
class BServer;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*!	What the power daemon does when the power source changes, the lid is
	closed, the power button is pressed or nobody used the computer for a
	while, from the machine's settings file (docs/POWER.md, section 3):
	"power" in B_SYSTEM_SETTINGS_DIRECTORY. Only this service writes it,
	after an admin request (libr5admin.so) from an administrator.

	air/OS's sleep, its deep sleep, its wired-network handling and its
	app_server display layout are not here: sleep is in power_sleep.cpp,
	and R5's app_server has no display layout call.
	Dimming on battery is step 3.

	Every public call takes the policy's lock itself.
*/
class PowerPolicy : public PowerSleepListener {
public:
								PowerPolicy(BServer* server);

			void				Start();
				// after the monitors: the first profile when no AC
				// monitor told the power source
			void				LoadSettings();
			status_t			SetSettings(const BMessage& settings);
			void				GetSettings(BMessage& settings);

			void				SetOnAC(bool onAC);
			void				SetLidOpen(bool open);
			void				PowerButtonPressed();
			void				SleepButtonPressed();
			void				Tick();
				// from the service's timer: the display-off timeout, and
				// the power source once more (an event can be missed)
			bigtime_t			TickInterval();

			void				AddWatcher(const BMessenger& target);
			void				RemoveWatcher(const BMessenger& target);

	static	status_t			SettingsPath(BPath& path);

	// Added 15 Dec 2026 (docs/design/KEEP-SCREEN-ON.md): the holds that
	// keep the screen on or the computer awake, from the admin port.
			status_t			AddHold(const r5_admin_sender& sender,
									uint32 flags, const char* reason,
									int32* _token);
			status_t			ReleaseHold(const r5_admin_sender& sender,
									int32 token);
			void				GetHolds(const r5_admin_sender& sender,
									BMessage* reply);
			void				HoldsChanged(uid_t uid);
				// on the looper, from kMsgPowerHoldsChanged

	// Added 24 Dec 2026: PowerSleepListener, on the sleep's thread
	virtual	void				GetSleepWatchers(
									std::vector<BMessenger>& watchers);
	virtual	bool				SleepStillWanted(sleep_cause cause);
	virtual	void				AboutToSleep();
	virtual	status_t			SleepScreens(bool sleep);
	virtual	uint32				WakeSources();
	virtual	void				DidWake(const BMessage& message,
									sleep_cause cause);

			void				SetSleep(PowerSleep* sleep);
				// before the monitors: who puts the computer to sleep

	// Added 25 Dec 2026, from the admin port
			bool				MayAskForSleep(uid_t uid);
				// the person on screen, as with the power button
			status_t			RequestSleep(uint32 wakeAfter,
									BString& reason);
			void				SleepAllowed();
				// an administrator turned it on again

private:
			void				_PostHoldsChanged(uid_t uid);
			bool				_DisplayHeld();
			void				_TellInputServer(bool everyTick);
			void				_BroadcastHolds(uid_t uid);
			lid_action			_LidAction();
			bool				_AccountOnScreen(uid_t& uid);
			bool				_SleepHeld();
			void				_SleepTick(bigtime_t idle);
			status_t			_Sleep(sleep_cause cause);
			status_t			_Sleep(sleep_cause cause, uint32 wakeAfter,
									BString& reason);
			void				_NoteRefusal(sleep_cause cause,
									status_t status, const char* reason);
			void				_TellPerson(bigtime_t idle);
			int32				_SendToAccount(uid_t uid,
									const BMessage& message);
			bool				_LockScreen();
			void				_LidDisplayOff();
			void				_ReadLid();

			void				_ApplyProfile();
			status_t			_AskScreens(const bool* on,
									bigtime_t& _idle, int32& _screens);
			bool				_HasExternalDisplay();
			status_t			_SetDisplay(bool on);
			void				_TurnDisplayOn();
			void				_Broadcast(int32 change, int32 profile = -1);
			void				_BroadcastMessage(const BMessage& message);
			bool				_SleepWorks();
			status_t			_Write(const BMessage& settings);

			BServer*			fServer;
			BLocker				fLock;
			BMessage			fSettings;
			bool				fOnAC;
			bool				fKnowSource;
			bool				fKnowLid;
			int32				fProfile;
				// the one last applied, -1 none yet
			bool				fDisplayOffByTimer;
			bool				fDisplayOffByLid;
			std::vector<BMessenger>	fWatchers;

			PowerHolds			fHolds;
			bigtime_t			fLastHeld;
				// when a display hold of the person on screen last counted;
				// the display-off time starts again from there
			std::set<uid_t>		fToldInputServer;
			bool				fInputServerFailed;
				// the last list did not reach input_server (logged once)
			PowerSleep*			fSleep;
			SleepDecision		fDecision;
			SleepNotice			fNotice;
			BString				fNoticeReason;
			std::set<uid_t>		fToldSleepOff;
				// who heard that the last wake failed
			bool				fLockAfterWake;
				// the lock screen did not come before the sleep
};
// SPDX-SnippetEnd


#endif // _POWER_POLICY_H
