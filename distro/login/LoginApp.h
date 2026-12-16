/*
 * Copyright 2008, François Revol, <revol@free.fr>. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _LOGINAPP_H_
#define _LOGINAPP_H_


#include <Application.h>
#include <List.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Locker.h>
#include <Message.h>
// SPDX-SnippetEnd
#include <Path.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <R5Security.h>
// SPDX-SnippetEnd


const uint32 kAttemptLogin = 'logi';
const uint32 kHaltAction = 'halt';
const uint32 kRebootAction = 'rebo';
const uint32 kSuspendAction = 'susp';
const uint32 kLogoutAction = 'lout';
const uint32 kLockAction = 'lokc';
const uint32 kUnlockAction = 'unlk';
const uint32 kLoginBad = 'lgba';
const uint32 kLoginOk = 'lgok';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Issue #4644: Sign in shows how far the first walk of /boot/home is
// (string "text"); the walk thread tells Login when it is done.
const uint32 kLoginProgress = 'lgpr';
const uint32 kHomeWalkDone = 'lghw';
// Fast user switching (part 2):
const uint32 kSwitchUserAction = 'swtu';
const uint32 kQuerySessionsAction = 'qses';
// Safe mode administrator password reset (#4778):
const uint32 kSafeModeResetPassword = 'smrp';
const uint32 kSafeModeResetDone = 'smrd';
// Accounts and privilege audit P1 (9 Dec 2026): the team monitor in the
// input_server (uid 0) asks Login to start Terminal or the desktop as the
// shown person. String "program" ("terminal", "desktop"), int32 "uid".
// Only from a uid 0 sender, on the admin port.
const uint32 kTeamMonitorLaunchAction = 'r5tm';

// Issue #4639: a message from Login's own windows. Every message that
// signs in, unlocks, locks, logs out, restarts or shuts down carries
// Login's token (r5_admin_mark_local()); another team cannot make one.
BMessage* login_local_message(uint32 what);
// SPDX-SnippetEnd


class LoginWindow;
class DesktopWindow;
class LockWindow;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class BMessageRunner;
class ElevationWindow;
// SPDX-SnippetEnd


class LoginApp : public BApplication {
public:
					LoginApp();
	virtual			~LoginApp();
	void			ReadyToRun();
	void			MessageReceived(BMessage* message);
	void			ArgvReceived(int32 argc, char** argv);

private:
	void			TryLogin(BMessage* message);
	void			Logout(uid_t targetUid = 0);
	void			Lock(uid_t targetUid = 0);
	void			SwitchUser(uid_t targetUid = 0);
	void			Unlock(BMessage* message);
	void			_CloseLock();
	void			HandleAdmin(BMessage* message);
	status_t		ValidateLogin(const char* login, const char* password);
	void			_EnableDesktopJobs();
	status_t		_LaunchSessionAppFor(const char* login,
						const char* program,
						const char* argument = NULL,
						const char* argument2 = NULL,
						const char* argument3 = NULL,
						const char* argument4 = NULL);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	status_t		_LaunchSessionAppGetTeamFor(const char* login,
						const char* program, team_id* _outTeam);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Issue #5530: the desktop environment of a session, read once per
	// sign-in as the person (r5-desktop --print-env) and handed to every
	// later r5-desktop call of that person (--env-fd).
	void			_LoadSessionEnvironment(const char* login, uid_t uid);
	void			_ForgetSessionEnvironment(uid_t uid);
	int				_SessionEnvironmentPipe(const char* login,
						bool& recorded);
	BLocker			fSessionEnvironmentLock;
	BMessage		fSessionEnvironments;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	void			_StartAndUnlockKeyStore(const char* login,
						const char* password);
	void			_StopKeyStoreOfUid(uid_t uid);
	status_t		_AppServerCreateDesktop(uid_t uid, bool activate);
	status_t		_AppServerActivateDesktop(uid_t uid);
	status_t		_AppServerDestroyDesktop(uid_t uid);
	void			_SetActiveAudioUid(uid_t uid, uid_t keymapUid = 0);
	void			_NotifySessionVisible(uid_t uid, bool visible);
	status_t		_WaitSessionTeamFor(const char* signature, uid_t uid,
						const char* path = NULL);
	void			_QuitUserAppsFor(uid_t uid);
	int32			_CountUserApps(uid_t uid) const;
	void			_FillOtherSessions(uid_t excludeUid,
						BMessage& reply) const;
	bool			_ConfirmShutdownIfOthers(bool reboot, uid_t requesterUid);
	void			_PerformShutdown(bool reboot, bool confirm,
						uid_t requesterUid);
// SPDX-SnippetEnd
	void			_LaunchSessionHooks(const char* login);
	void			_StartVirtualBoxGuest(const char* login);
	status_t		_SessionHomeFor(const char* login, BPath& path) const;
	status_t		_WaitRunning(const char* signature);
	void			_HideLogin();
	void			_ShowLogin();
	void			_OpenLoginWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	status_t		_StartHomeWalk(BMessage* message, const char* name,
						uid_t uid, gid_t gid);
	void			_HomeWalkDone(BMessage* message);
// SPDX-SnippetEnd
	status_t		_WaitGoneFor(const char* signature, uid_t uid);

	DesktopWindow*	fDesktopWindow;
	LoginWindow*	fLoginWindow;
	LockWindow*		fLockWindow;
	bool			fEditShelfMode;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Requests that change the machine: on this port the kernel names
	// the sender (libr5admin.so).
	static	void	_AdminRequest(BMessage* request,
						const struct r5_admin_sender& sender, BMessage* reply,
						void* cookie);
	port_id			fAdminPort;
	// The sign-in that waits for the first walk of /boot/home.
	thread_id		fHomeWalkThread;
	BMessage*		fPendingLogin;
	// Fast user switching: currently shown desktop uid (0 = Login desktop),
	// lock state (atomic for _AdminRequest), and the login name shown on
	// fLockWindow.
	int32			fActiveUid;
	int32			fLocked;
	BString			fLockedLogin;
	// Who input_server was last told is on screen (0 for Sign in and the
	// lock). A restarted input_server knows nothing: Login tells it again.
	uid_t			fInputUid;
	// Whose keymap input_server uses: the person on screen, the locked
	// person on the lock, else 0 (Sign in's own).
	uid_t			fInputKeymapUid;
	void			_SendInputState();
	// Tells media_addon_server who is on screen (fInputUid, the same person
	// as the sound). A media_addon_server that started after the last
	// switch asks for it (kMsgActiveAudioUidRequest, r5_active_audio.h).
	void			_SendAudioUid();

	// The administrator prompt (2 Dec 2026, ElevationWindow.cpp): the
	// questions programs asked (one shown at a time), on the admin port
	// thread and the looper, both under the looper's lock.
	void			_ElevationRequest(BMessage* request,
						const struct r5_admin_sender& sender, BMessage* reply);
	void			_ElevationStatus(BMessage* request,
						const struct r5_admin_sender& sender, BMessage* reply);
	void			_ShowNextElevation();
	void			_ElevationAnswer(BMessage* message);
	void			_ElevationTick();
	void			_CloseElevation(status_t result, bool switchBack);
	void			_CancelElevations(uid_t uid);
	BList			fElevations;
	ElevationWindow* fElevationWindow;
	int32			fNextTicket;
	int32			fShownTicket;
	bigtime_t		fShownSince;
	BMessageRunner*	fElevationRunner;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Accounts and privilege audit P1 (9 Dec 2026): the team monitor is
	// open on Login's own desktop (the secure screen), so Login does not
	// switch back to the person's desktop until it closes.
	bool			fTeamMonitorOpen;
	// #4702: the passwords of fPendingLogin while the first walk of
	// /boot/home runs, in locked memory instead of the message's heap.
	BSecurityKit::BSecureBuffer fPendingPassword;
	BSecurityKit::BSecureBuffer fPendingNewPassword;
// SPDX-SnippetEnd
};


#endif	// _LOGINAPP_H_
