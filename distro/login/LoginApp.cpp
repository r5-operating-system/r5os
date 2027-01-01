/*
 * Copyright 2008, François Revol, <revol@free.fr>. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "LoginApp.h"

#include "AccountAdmin.h"
#include "DesktopWindow.h"
#include "DriverAdmin.h"
#include "DriverSettingsAdmin.h"
#include "ElevationWindow.h"
#include "HomeLock.h"
#include "LockWindow.h"
#include "LoginWindow.h"
#include "SessionLog.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <AdminLock.h>
#include <MountServer.h>
#include <R5Admin.h>
#include <r5_active_audio.h>
#include <R5Security.h>
#include <R5UI.h>
#include <R5Update.h>
#include <Button.h>
#include <InputServerTypes.h>
#include <LayoutBuilder.h>
#include <ServerProtocol.h>
#include <StringFormat.h>
#include <TextView.h>
#include <WindowEffects.h>
#include "KeyStoreCrypto.h"
#include "KeyStoreProtocol.h"
// SPDX-SnippetEnd

#include <Alert.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <AutoLocker.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Directory.h>
// SPDX-SnippetEnd
#include <FindDirectory.h>
#include <LaunchRoster.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <driver_settings.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Bitmap.h>
#include <MessageRunner.h>
#include <Node.h>
#include <fs_info.h>
#include <package/PackageInfo.h>
// SPDX-SnippetEnd
#include <List.h>
#include <OS.h>
#include <Path.h>
#include <Roster.h>
#include <RosterPrivate.h>
#include <Screen.h>
#include <String.h>
#include <StringList.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ctype.h>
#include <dirent.h>
// SPDX-SnippetEnd
#include <errno.h>
#include <fcntl.h>
#include <image.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <poll.h>
// SPDX-SnippetEnd
#include <new>
#include <pwd.h>
#include <shadow.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <strings.h>
// SPDX-SnippetEnd
#include <syslog.h>
#include <unistd.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <r5_gpu_node.h>
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Login: Application"
// SPDX-SnippetEnd

extern char** environ;

const char* kLoginAppSig = "application/x-vnd.Haiku-Login";


static bool
keep_team(const app_info& info, team_id self)
{
	if (info.team == self)
		return true;
	if ((info.flags & B_BACKGROUND_APP) != 0)
		return true;

	const char* signature = info.signature;
	if (signature == NULL || signature[0] == '\0')
		return true;
	if (strcmp(signature, kLoginAppSig) == 0)
		return true;
	if (strcmp(signature, "application/x-vnd.Be-TRAK") == 0)
		return true;
	if (strcmp(signature, "application/x-vnd.Be-TSKB") == 0)
		return true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// keystore_server runs per-session as the signed-in account and must stop
	// at Log out so its master key is wiped from memory.
	if (strcmp(signature, "application/x-vnd.Haiku-keystore_server") == 0)
		return false;
// SPDX-SnippetEnd
	if (strstr(signature, "server") != NULL
		|| strstr(signature, "daemon") != NULL
		|| strstr(signature, "launch") != NULL
		|| strstr(signature, "registrar") != NULL
		|| strstr(signature, "ROST") != NULL)
		return true;

	BPath path(&info.ref);
	if (path.InitCheck() == B_OK && path.Path() != NULL
		&& strstr(path.Path(), "/servers/") != NULL)
		return true;
	return false;
}


static bool
team_named(const char* needle)
{
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Audit P8's mistake elsewhere: the program the kernel loaded, not
		// argv, which any program sets (one called "VBoxService" kept the
		// real one from starting).
		image_info image;
		int32 imageCookie = 0;
		while (get_next_image_info(info.team, &imageCookie, &image) == B_OK) {
			if (image.type != B_APP_IMAGE)
				continue;
			if (strstr(image.name, needle) != NULL)
				return true;
			break;
		}
// SPDX-SnippetEnd
	}
	return false;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static void stop_teams_of_uid(uid_t uid);
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static void release_shares_of_uid(uid_t uid);
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	app_server's list of desktops ("user", one per desktop) and the uid of
	the one it shows ("active_user"). app_server answers under its desktop
	lock, which creating or switching a desktop holds until it is done, and
	its admin requests are answered one after the other, so an answer is the
	state after such a request. B_TIMED_OUT: no answer yet.
*/
static status_t
app_server_desktop_info(BMessage& reply, bigtime_t timeout)
{
	BMessenger appServer("application/x-vnd.Haiku-app_server");
	if (!appServer.IsValid())
		return B_BAD_PORT_ID;
	BMessage req(AS_R5_DESKTOP_INFO);
	status_t status = r5_admin_send(appServer, &req, &reply, timeout);
	if (status != B_OK)
		return status;
	return (status_t)reply.what;
}


/*!	The CPU time app_server's team used so far, or -1. */
static bigtime_t
app_server_time()
{
	team_id team = BMessenger("application/x-vnd.Haiku-app_server").Team();
	team_usage_info usage;
	if (team < 0
		|| get_team_usage_info(team, B_TEAM_USAGE_SELF, &usage) != B_OK)
		return -1;
	return usage.user_time + usage.kernel_time;
}


/*!	app_server's desktop list (app_server_desktop_info()), waiting for it
	while app_server works. Creating or switching a desktop can take long on
	a slow or busy computer (7 Dec 2026, QEMU: the Sign in desktop waited
	58 s for Lavapipe frames before it could hide, and creating a desktop
	took over 10 s), and app_server answers only after it. No answer in time
	is not a failure while app_server's team still uses the processor; after
	30 s in which it used less than 0.1 s, it hangs, and this gives up with
	B_TIMED_OUT, so Login never hangs with it. \a action and \a wanted only
	name the request in the log.
*/
static status_t
wait_for_desktop_info(BMessage& reply, const char* action, uid_t wanted)
{
	const bigtime_t kStallWindow = 30000000LL;
	const bigtime_t kMinimumWork = 100000LL;
	bigtime_t start = system_time();
	bigtime_t windowStart = start;
	bigtime_t windowTime = app_server_time();
	while (true) {
		reply.MakeEmpty();
		status_t status = app_server_desktop_info(reply, 10000000LL);
		if (status == B_OK) {
			if (system_time() - start >= 10000000LL) {
				syslog(LOG_INFO, "Login: app_server answered after %lld s "
					"(%s desktop %d), it shows desktop %d",
					(long long)((system_time() - start) / 1000000), action,
					(int)wanted, (int)reply.GetInt32("active_user", -1));
			}
			return B_OK;
		}
		if (status != B_TIMED_OUT && status != B_WOULD_BLOCK)
			return status;
		bigtime_t now = system_time();
		syslog(LOG_INFO, "Login: app_server is still %s desktop %d (%lld s)",
			action, (int)wanted, (long long)((now - start) / 1000000));
		if (now - windowStart >= kStallWindow) {
			bigtime_t time = app_server_time();
			if (time < 0 || windowTime < 0
				|| time - windowTime < kMinimumWork) {
				syslog(LOG_ERR, "Login: app_server did not answer in %lld s "
					"and did no work in the last %lld s, giving up",
					(long long)((now - start) / 1000000),
					(long long)(kStallWindow / 1000000));
				return B_TIMED_OUT;
			}
			windowStart = now;
			windowTime = time;
		}
	}
}


/*!	The uid of the desktop app_server shows once it answers
	(wait_for_desktop_info()); \a wanted is the desktop asked for.
*/
static status_t
wait_for_shown_user(int32& _uid, uid_t wanted)
{
	BMessage reply;
	status_t status = wait_for_desktop_info(reply, "switching to", wanted);
	if (status == B_OK)
		_uid = reply.GetInt32("active_user", -1);
	return status;
}


/*!	After a switch request that got no answer in time: B_OK when \a uid's
	desktop is shown once app_server answers (wait_for_shown_user()).
	Stopping a session whose desktop then came up left an empty desktop on
	screen.
*/
static status_t
wait_for_shown_desktop(uid_t uid)
{
	int32 shown = -1;
	status_t status = wait_for_shown_user(shown, uid);
	if (status != B_OK)
		return status;
	return shown == (int32)uid ? B_OK : B_ERROR;
}


/*!	After a create request that got no answer in time: B_OK when app_server
	has \a uid's desktop once it answers (wait_for_desktop_info()). Before,
	such a sign-in failed and left the desktop app_server made after all.
*/
static status_t
wait_for_created_desktop(uid_t uid)
{
	BMessage reply;
	status_t status = wait_for_desktop_info(reply, "creating", uid);
	if (status != B_OK)
		return status;
	int32 user;
	for (int32 i = 0; reply.FindInt32("user", i, &user) == B_OK; i++) {
		if (user == (int32)uid)
			return B_OK;
	}
	return B_ERROR;
}


/*!	The CPU time of every team of \a uid started from \a path that has not
	ended, or -1 if there is none. Tells a program that is still starting
	(its time goes up) from one that hangs or is gone.
*/
static bigtime_t
starting_team_time(uid_t uid, const char* path)
{
	size_t length = strlen(path);
	bigtime_t total = -1;
	int32 cookie = 0;
	team_info info;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid != uid || strncmp(info.args, path, length) != 0
			|| (info.args[length] != '\0' && info.args[length] != ' '))
			continue;
		team_usage_info usage;
		if (get_team_usage_info(info.team, B_TEAM_USAGE_SELF, &usage) != B_OK)
			continue;
		total = (total < 0 ? 0 : total) + usage.user_time + usage.kernel_time;
	}
	return total;
}
// SPDX-SnippetEnd


static const char* kSessionJobs[] = {
	"x-vnd.Be-TRAK",
	"x-vnd.Be-TSKB",
	"x-vnd.R5OS-NetworkStatus",
	"x-vnd.R5OS-airplay-tray",
	"x-vnd.R5OS-vbox-clip",
	NULL
};


static bool
is_session_job(const char* name)
{
	if (name == NULL)
		return false;
	for (int32 i = 0; kSessionJobs[i] != NULL; i++) {
		if (strcmp(name, kSessionJobs[i]) == 0)
			return true;
	}
	return strstr(name, "Be-TRAK") != NULL
		|| strstr(name, "Be-TSKB") != NULL
		|| strstr(name, "NetworkStatus") != NULL
		|| strstr(name, "airplay-tray") != NULL
		|| strstr(name, "vbox-clip") != NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The administrator prompt (2 Dec 2026): one question a program asked.
struct elevation_entry {
	int32		ticket;
	team_id		team;
	uid_t		uid;
	BString		reason;
	// B_WOULD_BLOCK while nobody answered; then B_OK, B_CANCELED,
	// B_TIMED_OUT or B_NOT_ALLOWED.
	status_t	result;
	bigtime_t	finished;
	// The person who asks is an administrator: Yes or No. Otherwise an
	// administrator's name and password.
	bool		administrator;
};

static const int32 kMaxElevations = 16;
// No answer in two minutes is No.
static const bigtime_t kElevationTimeout = 120000000LL;
// An answer the program did not collect is dropped after this.
static const bigtime_t kElevationKeep = 30000000LL;
static const int32 kMaxReasonLength = 200;


static void
set_pointer_guard(bool locked)
{
	BMessenger inputServer("application/x-vnd.Be-input_server");
	if (!inputServer.IsValid())
		return;
	BMessage req(IS_R5_SET_POINTER_GUARD);
	req.AddBool("locked", locked);
	BMessage reply;
	r5_admin_send(inputServer, &req, &reply, 2000000);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//! Tells input_server whose input method line shows the text being composed:
//! the person on screen, 0 for Sign in and the lock (docs/MULTIUSER.md).
//! "keymap_uid" says whose keymap applies: the same person, the locked
//! person on the lock, 0 for Sign in and switching (Sign in's own).
static void
set_input_method_uid(uid_t uid, uid_t keymapUid)
{
	BMessenger inputServer("application/x-vnd.Be-input_server");
	if (!inputServer.IsValid())
		return;
	BMessage req(IS_R5_SET_INPUT_METHOD_UID);
	req.AddInt32("uid", (int32)uid);
	req.AddInt32("keymap_uid", (int32)keymapUid);
	BMessage reply;
	r5_admin_send(inputServer, &req, &reply, 2000000);
}
// SPDX-SnippetEnd


LoginApp::LoginApp()
	:
	BApplication(kLoginAppSig),
	fDesktopWindow(NULL),
	fLoginWindow(NULL),
	fLockWindow(NULL),
	fEditShelfMode(false),
	fAdminPort(-1),
	fHomeWalkThread(-1),
	fPendingLogin(NULL),
	fActiveUid(0),
	fLocked(0),
	fElevationWindow(NULL),
	fNextTicket(1),
	fShownTicket(-1),
	fShownSince(0),
	fElevationRunner(NULL)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fTeamMonitorOpen = false;
	fInputUid = 0;
	fInputKeymapUid = 0;
// SPDX-SnippetEnd
}


LoginApp::~LoginApp()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fElevationWindow != NULL)
		set_pointer_guard(false);
	if (fAdminPort >= 0)
		r5_admin_port_stop(fAdminPort);
	delete fElevationRunner;
	for (int32 i = 0; i < fElevations.CountItems(); i++)
		delete (struct elevation_entry*)fElevations.ItemAt(i);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Every request that changes the machine or an account comes here, on the
// admin port's thread, with the sender the kernel named. The normal
// messenger only answers the query (AccountAdmin.cpp): its reply address is
// whatever the sender chose.
void
LoginApp::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	LoginApp* app = (LoginApp*)cookie;
	// BLooper's lock: LoginApp::Lock() locks the screen.
	if (!app->BLooper::Lock())
		return;
	set_admin_sender(true, sender.uid, sender.team);
	switch (request->what) {
		case kMsgAdminAdd:
		case kMsgAdminDelete:
		case kMsgAdminSetDisabled:
		case kMsgAdminQuery:
		case kMsgAdminUnlock:
		case kMsgAdminRelock:
		case kMsgAdminSetClock:
		case kMsgAdminSetTimezone:
		case kMsgAdminSetClockGmt:
		case kMsgAdminGetProfile:
		case kMsgAdminSetProfile:
		case kMsgAdminListAccounts:
		case kMsgAdminSetAccountType:
		case kMsgAdminGetGuestEnabled:
		case kMsgAdminSetGuestEnabled:
		case kMsgAdminWriteMachineFile:
			handle_admin_message(request, *reply);
			break;
		case kMsgAdminSetDriverBlocked:
			handle_driver_admin_message(request, *reply);
			break;
		case kMsgAdminSetDriverSetting:
			handle_driver_settings_admin_message(request, *reply);
			break;
		case kMsgAdminElevate:
			app->_ElevationRequest(request, sender, reply);
			break;
		case kMsgAdminElevateStatus:
			app->_ElevationStatus(request, sender, reply);
			break;
		case kLogoutAction:
		case kLockAction:
		case kSwitchUserAction:
		{
			BString senderLogin;
			bool senderSignedIn = false;
			if (sender.uid >= kMinPersonUid) {
				struct passwd* pwd = getpwuid(sender.uid);
				if (pwd != NULL && pwd->pw_name != NULL
					&& is_user_signed_in(pwd->pw_name)) {
					senderLogin = pwd->pw_name;
					senderSignedIn = true;
				}
			}
			bool allowed = (sender.uid == 0) || senderSignedIn;
			if (allowed && sender.uid >= kMinPersonUid
				&& (request->what == kLockAction
					|| request->what == kSwitchUserAction)) {
				uid_t shownUid = (uid_t)atomic_get(&app->fActiveUid);
				bool isLocked = atomic_get(&app->fLocked) != 0;
				if (sender.uid != shownUid || isLocked)
					allowed = false;
			}
			if (!allowed) {
				reply->AddString("text", B_TRANSLATE("Only the active "
					"session may lock or switch user."));
				reply->AddInt32("error", B_PERMISSION_DENIED);
				break;
			}
			BString activeLogin;
			if (senderLogin.Length() == 0)
				signed_in_name(activeLogin);
			const char* effectiveLogin = senderLogin.Length() > 0
				? senderLogin.String() : activeLogin.String();
			if ((request->what == kLockAction
					|| request->what == kSwitchUserAction)
				&& effectiveLogin[0] != '\0'
				&& is_guest_account(effectiveLogin)) {
				reply->AddString("text",
					B_TRANSLATE("Guest sessions cannot be locked."));
				reply->AddInt32("error", B_NOT_ALLOWED);
				break;
			}
			reply->AddInt32("error", B_OK);
			BMessage* action = login_local_message(request->what);
			if (sender.uid >= kMinPersonUid)
				action->AddInt32("uid", (int32)sender.uid);
			app->PostMessage(action);
			delete action;
			break;
		}
		case kQuerySessionsAction:
		{
			bool allowed = (sender.uid == 0);
			if (!allowed && sender.uid >= kMinPersonUid) {
				struct passwd* pwd = getpwuid(sender.uid);
				allowed = pwd != NULL && pwd->pw_name != NULL
					&& is_user_signed_in(pwd->pw_name);
			}
			if (!allowed) {
				reply->AddInt32("error", B_PERMISSION_DENIED);
				break;
			}
			app->_FillOtherSessions(sender.uid, *reply);
			reply->AddInt32("error", B_OK);
			break;
		}
		case kTeamMonitorLaunchAction:
		{
			// Accounts and privilege audit P1: the team monitor runs in the
			// input_server, uid 0. It used to start Terminal, Tracker and
			// Deskbar itself, as root. Login starts them as the person
			// whose desktop is shown, and only for the uid the team
			// monitor saw.
			// "open" shows Login's own desktop (the secure screen, as for
			// the administrator prompt; owner's choice, 9 Dec 2026), where
			// the team monitor's window is; "close" goes back. "close" is
			// taken also behind the lock: it only ends the team monitor's
			// turn, the looper decides whether to switch.
			uid_t shownUid = (uid_t)atomic_get(&app->fActiveUid);
			uid_t askedUid = (uid_t)request->GetInt32("uid", -1);
			BString program(request->GetString("program", ""));
			bool closing = program == "close";
			if (sender.uid != 0 || (!closing
				&& (atomic_get(&app->fLocked) != 0
					|| shownUid < kMinPersonUid || askedUid != shownUid))) {
				reply->AddInt32("error", B_NOT_ALLOWED);
				break;
			}
			BMessage* action = login_local_message(kTeamMonitorLaunchAction);
			action->AddString("program", program);
			action->AddInt32("uid", (int32)(closing ? askedUid : shownUid));
			app->PostMessage(action);
			delete action;
			reply->AddInt32("error", B_OK);
			break;
		}
		case kHaltAction:
		case kRebootAction:
		{
			BMessage others;
			app->_FillOtherSessions(sender.uid, others);
			int32 otherCount = 0;
			type_code tc;
			others.GetInfo("login", &tc, &otherCount);
			if (otherCount > 0 && !r5_admin_sender_allowed(sender)) {
				reply->AddString("text", B_TRANSLATE("Only an administrator "
					"may shut down while others are signed in."));
				reply->AddInt32("error", B_PERMISSION_DENIED);
				break;
			}
			reply->AddInt32("error", B_OK);
			BMessage* action = login_local_message(request->what);
			action->AddBool("confirmed", true);
			action->AddBool("confirm", request->GetBool("confirm", false));
			action->AddInt32("uid", (int32)sender.uid);
			app->PostMessage(action);
			delete action;
			break;
		}
		default:
			reply->AddString("text", B_TRANSLATE("Unknown request."));
			reply->AddInt32("error", B_BAD_VALUE);
			break;
	}
	set_admin_sender(false, (uid_t)-1, -1);
	app->BLooper::Unlock();
}
// SPDX-SnippetEnd



void
LoginApp::ReadyToRun()
{
	BScreen screen;

	if (fEditShelfMode) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		BAlert* alert = new BAlert(B_TRANSLATE("Info"),
			B_TRANSLATE("Drop replicants on this desktop to customize the "
				"login background. Quit with Cmd-Q when you are finished."),
			B_TRANSLATE("OK"));
// SPDX-SnippetEnd
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go(NULL);
		fDesktopWindow = new DesktopWindow(screen.Frame(), true);
		fDesktopWindow->Show();
		return;
	}

	lock_private_homes();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	ensure_temp_sticky();
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	ensure_shared_folder();
	// A restarted Login must not wipe a guest session that still runs; its
	// home is wiped at that session's log out.
	if (!guest_session_active())
		wipe_guest_home();
// SPDX-SnippetEnd
	refresh_machine_settings_access();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fAdminPort < 0
		&& r5_admin_port_start("r5 login admin", &LoginApp::_AdminRequest,
			this, &fAdminPort) != B_OK) {
		fAdminPort = -1;
		syslog(LOG_ERR, "Login: no admin port, settings cannot be changed");
	}
	// Clean up stale session records from a previous boot (no person desktops
	// are running yet at boot) and mute person audio while on Sign in.
	{
		BStringList stale;
		list_signed_in_sessions(stale);
		for (int32 i = 0; i < stale.CountStrings(); i++)
			remove_signed_in_session(stale.StringAt(i).String());
	}
	_SetActiveAudioUid(0);
	// input_server starts with the pointer guarded against programs and
	// nobody on screen; tell it now, and again whenever it starts.
	be_roster->StartWatching(be_app_messenger, B_REQUEST_LAUNCHED);
	_SendInputState();
	// The administrator prompt: the two minutes, and grants of programs
	// that quit.
	{
		BMessage* tick = login_local_message(kElevationTick);
		fElevationRunner = new BMessageRunner(be_app_messenger, tick,
			1000000LL);
		delete tick;
	}
// SPDX-SnippetEnd

	fDesktopWindow = new DesktopWindow(screen.Frame(), false);
	fDesktopWindow->Show();
	_OpenLoginWindow();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The R5 update service: this start reached Sign in, so an installed
	// build works (docs/design/X1-TEST-UPDATER.md). From a thread of its
	// own; Sign in never waits for it.
	r5_update_report_started();
// SPDX-SnippetEnd
}


void
LoginApp::MessageReceived(BMessage* message)
{
	bool reboot = false;

	switch (message->what) {
		case kAttemptLogin:
		case kLogoutAction:
		case kLockAction:
		case kSwitchUserAction:
		case kUnlockAction:
		case kRebootAction:
		case kHaltAction:
		case kSuspendAction:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
			// SPDX-License-Identifier: MIT
			// The login window is this team. A BMessenger(Login) from any
			// other team used to halt, lock, or sign in. !IsSourceRemote()
			// was not enough: the sender chooses the reply address, also
			// Login's own (issue #4639). Only Login's own windows and its
			// admin port (lock, switch user, log out, shut down) make
			// a message with Login's token.
			if (!r5_admin_is_local(message)) {
				syslog(LOG_WARNING, "Login: refused 0x%08" B_PRIx32
					" from another team", message->what);
				break;
			}
			// SPDX-SnippetEnd
			if (message->what == kAttemptLogin) {
				TryLogin(message);
				break;
			}
			if (message->what == kLogoutAction) {
				Logout((uid_t)message->GetInt32("uid", 0));
				break;
			}
			if (message->what == kLockAction) {
				Lock((uid_t)message->GetInt32("uid", 0));
				break;
			}
			if (message->what == kSwitchUserAction) {
				SwitchUser((uid_t)message->GetInt32("uid", 0));
				break;
			}
			if (message->what == kUnlockAction) {
				Unlock(message);
				break;
			}
			if (message->what == kSuspendAction) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
				BAlert* alert = new BAlert(B_TRANSLATE("Error"),
					B_TRANSLATE("Sleep is not available yet."),
					B_TRANSLATE("OK"));
// SPDX-SnippetEnd
				alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
				alert->Go();
				break;
			}
			reboot = message->what == kRebootAction;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			if (!message->GetBool("confirmed", false)) {
				// From Sign in or Lock screen, nobody at the keyboard is
				// authenticated yet; require an administrator unlock if any
				// session is signed in.
				if (!_ConfirmShutdownIfOthers(reboot, 0))
					break;
			}
			_PerformShutdown(reboot, message->GetBool("confirm", false),
				(uid_t)message->GetInt32("uid", 0));
// SPDX-SnippetEnd
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case R5_ADMIN_PORT_REQUEST:
			r5_admin_port_reply(message, fAdminPort);
			break;
		case kHomeWalkDone:
			if (r5_admin_is_local(message))
				_HomeWalkDone(message);
			break;
		case kElevationShow:
			if (r5_admin_is_local(message))
				_ShowNextElevation();
			break;
		case kElevationAnswer:
			if (r5_admin_is_local(message))
				_ElevationAnswer(message);
			break;
		case kElevationTick:
			if (r5_admin_is_local(message))
				_ElevationTick();
			break;
		case kSafeModeResetPassword:
		{
			if (!r5_admin_is_local(message))
				break;
			const char* login = message->GetString("login", NULL);
			const char* newPassword = message->GetString("new password", NULL);
			BString error;
			status_t status = safe_mode_reset_admin_password(login,
				newPassword, error);
			if (status == B_OK && login != NULL)
				r5_session_log("safe mode password reset for %s", login);
			// After the last use of "login": removing a field can move the
			// message's other data.
			BSecurityKit::BSecureBuffer::WipeMessageField(*message,
				"new password");
			BMessage reply(kSafeModeResetDone);
			reply.AddInt32("error", status);
			if (error.Length() > 0)
				reply.AddString("text", error);
			message->SendReply(&reply);
			break;
		}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case kTeamMonitorLaunchAction:
		{
			// Accounts and privilege audit P1. The admin port checked the
			// sender; look again: the screen may have locked since.
			if (!r5_admin_is_local(message))
				break;
			uid_t uid = (uid_t)message->GetInt32("uid", -1);
			BString what(message->GetString("program", ""));
			if (what == "close") {
				if (!fTeamMonitorOpen)
					break;
				fTeamMonitorOpen = false;
				// Back to the person, unless the lock, another person or
				// the administrator prompt took the screen meanwhile.
				uid_t active = (uid_t)atomic_get(&fActiveUid);
				if (fElevationWindow == NULL && atomic_get(&fLocked) == 0
					&& active >= kMinPersonUid && active == uid) {
					_AppServerActivateDesktop(active);
				}
				break;
			}
			if (atomic_get(&fLocked) != 0
				|| (uid_t)atomic_get(&fActiveUid) != uid
				|| uid < kMinPersonUid) {
				break;
			}
			struct passwd* pwd = getpwuid(uid);
			if (pwd == NULL || pwd->pw_name == NULL)
				break;
			BString login(pwd->pw_name);
			BString program(what);
			if (program == "open") {
				fTeamMonitorOpen = true;
				_AppServerActivateDesktop(0);
			} else if (program == "terminal") {
				_LaunchSessionAppFor(login.String(), "/system/apps/Terminal");
			} else if (program == "desktop") {
				// Each signed-in person has their own Tracker and Deskbar.
				auto running = [uid](const char* signature) {
					BList teams;
					be_roster->GetAppList(signature, &teams);
					for (int32 i = 0; i < teams.CountItems(); i++) {
						team_info info;
						if (get_team_info((team_id)(addr_t)teams.ItemAt(i),
								&info) == B_OK && info.uid == uid) {
							return true;
						}
					}
					return false;
				};
				if (!running("application/x-vnd.Be-TRAK"))
					_LaunchSessionAppFor(login.String(), "/system/Tracker");
				if (!running("application/x-vnd.Be-TSKB"))
					_LaunchSessionAppFor(login.String(), "/system/Deskbar");
			}
			break;
		}
// SPDX-SnippetEnd

		case kMsgAdminAdd:
		case kMsgAdminDelete:
		case kMsgAdminSetDisabled:
		case kMsgAdminQuery:
		case kMsgAdminUnlock:
		case kMsgAdminRelock:
		case kMsgAdminSetClock:
		case kMsgAdminSetTimezone:
		case kMsgAdminSetClockGmt:
		case kMsgAdminGetProfile:
		case kMsgAdminSetProfile:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMsgAdminListAccounts:
		case kMsgAdminSetAccountType:
		case kMsgAdminGetGuestEnabled:
		case kMsgAdminSetGuestEnabled:
// SPDX-SnippetEnd
			// New account messages must be listed here. An unhandled
			// message still gets an empty reply, and Users treats a missing
			// "error" field as failure.
			HandleAdmin(message);
			break;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		case kMsgAdminSetDriverBlocked:
		{
			// Device Manager turns a driver off or on (DriverAdmin.cpp).
			BMessage reply;
			handle_driver_admin_message(message, reply);
			message->SendReply(&reply);
			break;
		}
		case kMsgAdminSetDriverSetting:
		{
			// Media writes a driver setting (DriverSettingsAdmin.cpp).
			BMessage reply;
			handle_driver_settings_admin_message(message, reply);
			message->SendReply(&reply);
			break;
		}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		case B_SOME_APP_LAUNCHED:
		{
			// A restarted input_server forgot the guard and who is on
			// screen. Anybody can send this; it only repeats Login's state.
			const char* signature;
			if (message->FindString("be:signature", &signature) == B_OK
				&& strcasecmp(signature,
					"application/x-vnd.Be-input_server") == 0) {
				_SendInputState();
			}
			BApplication::MessageReceived(message);
			break;
		}

		case kMsgActiveAudioUidRequest:
			// media_addon_server (re)started and asks who is on screen.
			// Anybody can send this; it only repeats Login's state.
			_SendAudioUid();
			break;
// SPDX-SnippetEnd
		default:
			BApplication::MessageReceived(message);
			break;
	}
}


void
LoginApp::ArgvReceived(int32 argc, char** argv)
{
	for (int i = 1; i < argc; i++) {
		BString arg(argv[i]);
		if (arg == "--edit")
			fEditShelfMode = true;
		else {
			fprintf(stderr, "Login [--edit]\n");
			exit(arg == "--help" ? 0 : 1);
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// Accounts step 5: wipe the password fields of a sign-in message when
// TryLogin() returns, on every path.
struct SignInMessageWiper {
	SignInMessageWiper(BMessage* message)
		:
		fMessage(message),
		fKeep(false)
	{
	}

	// The sign-in goes on later with this message (issue #4644): wipe
	// it then, not now.
	void Keep()
	{
		fKeep = true;
	}

	~SignInMessageWiper()
	{
		if (fKeep)
			return;
		static const char* kFields[] = { "password", "new password", NULL };
		for (int32 i = 0; kFields[i] != NULL; i++) {
			BSecurityKit::BSecureBuffer::WipeMessageField(*fMessage,
				kFields[i]);
		}
	}

	BMessage* fMessage;
	bool fKeep;
};
// SPDX-SnippetEnd


void
LoginApp::TryLogin(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	SignInMessageWiper wiper(message);
// SPDX-SnippetEnd
	BMessage reply(kLoginBad);
	status_t status = B_BAD_VALUE;

	const char* login = NULL;
	if (message->FindString("login", &login) == B_OK) {
		const char* password = message->GetString("password");
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// The sign-in that waited for the walk (issue #4644): a first
		// password was already set from "new password".
		const char* firstPassword = message->GetString("new password", NULL);
		if (message == fPendingLogin && firstPassword != NULL
			&& firstPassword[0] != '\0')
			password = firstPassword;
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		// Accounts step 5: on an installed R5 an account without a password
		// sets one (and its name) before its first desktop. Try R5 keeps the
		// account without a password.
		if (needs_first_password(login)) {
			const char* newPassword = message->GetString("new password",
				NULL);
			if (newPassword == NULL || newPassword[0] == '\0') {
				reply.AddInt32("error", B_NOT_ALLOWED);
				reply.AddBool("needs password", true);
				reply.AddString("text", B_TRANSLATE("Choose a password first."));
				message->SendReply(&reply);
				return;
			}
			BString error;
			status_t setStatus = set_first_password(login,
				message->GetString("real name", NULL), newPassword, error);
			if (setStatus != B_OK) {
				reply.AddInt32("error", setStatus);
				reply.AddBool("needs password", true);
				reply.AddString("text", error.String());
				message->SendReply(&reply);
				return;
			}
			r5_session_log("first password set for %s", login);
			password = newPassword;
		}
// SPDX-SnippetEnd
		status = ValidateLogin(login, password);
		if (status == B_OK) {
			status = migrate_admin_off_root();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			// Issue #4644: the first walk of /boot/home runs on its own
			// thread; this sign-in goes on when it is done
			// (_HomeWalkDone()), before anything uses the person's files.
			// Since the home layout of 9 Dec 2026 it moves the files of
			// the administrator of an older disk from /boot/home to
			// /boot/home/users/<name>. Review B (9 Dec 2026): only that
			// administrator waits for it (also after a move that failed);
			// an account whose home is already in /boot/home/users signs
			// in, also while the move runs.
			BString walkName;
			uid_t walkUid = 0;
			gid_t walkGid = 0;
			if (status == B_OK && message != fPendingLogin
				&& home_layout_move_needed(walkName, walkUid, walkGid)) {
				struct passwd* who = getpwnam(login);
				bool waits = who == NULL || who->pw_uid == walkUid
					|| who->pw_dir == NULL
					|| strncmp(who->pw_dir, "/boot/home/users/", 17) != 0;
				if (waits && fHomeWalkThread >= 0) {
					reply.AddInt32("error", B_BUSY);
					reply.AddString("text",
						B_TRANSLATE("Your files are still being prepared."));
					message->SendReply(&reply);
					return;
				}
				if (waits) {
					status = _StartHomeWalk(message, walkName.String(),
						walkUid, walkGid);
					if (status == B_OK) {
						wiper.Keep();
						return;
					}
				}
			}
			struct passwd* pwd = getpwnam(login);
			uid_t targetUid = (pwd != NULL) ? pwd->pw_uid : 0;
			if (status == B_OK && targetUid < kMinPersonUid)
				status = ENOENT;

			// Fast user switching: if this person is already signed in, just
			// switch back to their running desktop with its own workspaces.
			bigtime_t signInStart = system_time();
			if (status == B_OK && is_user_signed_in(login)) {
				r5_session_log("switch back to %s (uid %d)", login,
					(int)targetUid);
				syslog(LOG_DEBUG,
					"switch-timing: sign-in switch-back start uid=%d",
					(int)targetUid);
				set_active_session(login);
				bigtime_t tAct = system_time();
				status = _AppServerActivateDesktop(targetUid);
				syslog(LOG_DEBUG,
					"switch-timing: sign-in switch-back uid=%d activate=%lld ms "
					"total=%lld ms status=%s",
					(int)targetUid,
					(long long)((system_time() - tAct) / 1000),
					(long long)((system_time() - signInStart) / 1000),
					strerror(status));
				if (status == B_OK) {
					atomic_set(&fActiveUid, (int32)targetUid);
					_SetActiveAudioUid(targetUid);
					_NotifySessionVisible(targetUid, true);
					_CloseLock();
					_HideLogin();
				}
			} else {
				if (status == B_OK && is_guest_account(login))
					status = wipe_guest_home();
				bool createdDesktop = false;
				bool wroteSession = false;
				bigtime_t createMs = 0;
				if (status == B_OK) {
					syslog(LOG_DEBUG,
						"switch-timing: first sign-in start uid=%d",
						(int)targetUid);
					bigtime_t tCreate = system_time();
					status = _AppServerCreateDesktop(targetUid, false);
					createMs = (system_time() - tCreate) / 1000;
					createdDesktop = (status == B_OK);
				}
				if (status == B_OK) {
					status = add_signed_in_session(login);
					wroteSession = (status == B_OK);
				}
				// Issue #5530: once per sign-in, before the first program
				// of the session (the keystore server).
				if (status == B_OK)
					_LoadSessionEnvironment(login, targetUid);
				if (status == B_OK) {
					r5_session_log("sign-in %s (uid %d)", login,
						(int)targetUid);
					bigtime_t tKeystore = system_time();
					_StartAndUnlockKeyStore(login, password);
					bigtime_t keystoreMs = (system_time() - tKeystore) / 1000;
					_EnableDesktopJobs();
					_WaitGoneFor("application/x-vnd.Be-TRAK", targetUid);
					_WaitGoneFor("application/x-vnd.Be-TSKB", targetUid);
					// Per-session notification server on this person's desktop.
					bigtime_t tShell = system_time();
					_LaunchSessionAppFor(login,
						"/system/servers/notification_server");
					// The input agent (input method line and keyboard
					// shortcuts), as this person; input_server stays uid 0
					// on its own desktop.
					_LaunchSessionAppFor(login,
						"/system/servers/input_agent");
					status = _LaunchSessionAppFor(login, "/system/Tracker");
					if (status == B_OK) {
						status = _LaunchSessionAppFor(login,
							"/system/Deskbar");
					}
					if (status == B_OK) {
						status = _WaitSessionTeamFor("application/x-vnd.Be-TRAK",
							targetUid, "/system/Tracker");
					}
					if (status == B_OK) {
						status = _WaitSessionTeamFor("application/x-vnd.Be-TSKB",
							targetUid, "/system/Deskbar");
					}
					syslog(LOG_DEBUG,
						"switch-timing: first sign-in uid=%d create=%lld ms "
						"keystore=%lld ms tracker+deskbar=%lld ms",
						(int)targetUid, (long long)createMs,
						(long long)keystoreMs,
						(long long)((system_time() - tShell) / 1000));
					if (status == B_OK) {
						_LaunchSessionAppFor(login, "/system/apps/r5-tray");
						_LaunchSessionAppFor(login, "/system/bin/desklink",
							"--add-volume");
						// One for each person, so not as root and not
						// before anyone signs in. It receives while this
						// desktop is on screen (_NotifySessionVisible()).
						// Not in Safe mode, which has no network.
						if (!is_safe_mode()) {
							_LaunchSessionAppFor(login,
								"/system/servers/airplay_server");
						}
						_LaunchSessionAppFor(login,
							"/system/servers/airplay_deskbar");
						if (access("/system/servers/bluetooth_deskbar", X_OK)
								== 0) {
							_LaunchSessionAppFor(login,
								"/system/servers/bluetooth_deskbar");
						}
						_LaunchSessionAppFor(login,
							"/system/servers/r5_vbox_clip");
						_StartVirtualBoxGuest(login);
						_LaunchSessionHooks(login);
					}
					if (status == B_OK) {
						bigtime_t tAct = system_time();
						status = _AppServerActivateDesktop(targetUid);
						syslog(LOG_DEBUG,
							"switch-timing: first sign-in uid=%d "
							"activate=%lld ms total=%lld ms status=%s",
							(int)targetUid,
							(long long)((system_time() - tAct) / 1000),
							(long long)((system_time() - signInStart) / 1000),
							strerror(status));
						if (status != B_OK) {
							syslog(LOG_ERR, "Login: activate desktop %d: %s",
								(int)targetUid, strerror(status));
						}
						// A late answer is no longer an error here:
						// _AppServerActivateDesktop() waits for app_server's
						// own answer (7 Dec 2026; the 30 s second look that
						// was here still stopped a session on a busy computer).
					}
					r5_session_log("sign-in done: %s", strerror(status));
				}
				if (status == B_OK) {
					atomic_set(&fActiveUid, (int32)targetUid);
					_SetActiveAudioUid(targetUid);
					_NotifySessionVisible(targetUid, true);
					_CloseLock();
					_HideLogin();
				} else {
					syslog(LOG_ERR, "Login: sign-in of uid %d failed (%s), "
						"stopping its teams", (int)targetUid, strerror(status));
					if (wroteSession)
						remove_signed_in_session(login);
					// Issue #5530: nothing of this sign-in is kept.
					_ForgetSessionEnvironment(targetUid);
					// Show Sign in again first, so the screen never stays on
					// a desktop whose programs are being stopped, and so the
					// destroy below is not refused because it is shown.
					// app_server's answer while it works: a timeout here left
					// the person's desktop on screen while its programs were
					// stopped (7 Dec 2026). When app_server hangs
					// (wait_for_shown_user() gives up), the switch back is
					// tried anyway, as before.
					int32 shownUid = -1;
					status_t shownStatus = wait_for_shown_user(shownUid,
						targetUid);
					if (shownStatus != B_OK || shownUid == (int32)targetUid)
						_AppServerActivateDesktop(0);
					// Stop any teams already started for this uid before
					// destroying the desktop so they cannot fall back onto
					// desktop 0 (the Sign in screen).
					if (targetUid >= kMinPersonUid) {
						_QuitUserAppsFor(targetUid);
						release_shares_of_uid(targetUid);
						stop_teams_of_uid(targetUid);
					}
					if (createdDesktop)
						_AppServerDestroyDesktop(targetUid);
				}
			}
		}
	}
// SPDX-SnippetEnd

	if (status == B_OK) {
		reply.what = kLoginOk;
		message->SendReply(&reply);
	} else {
		reply.AddInt32("error", status);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (status == B_PERMISSION_DENIED) {
			const char* entered = message->GetString("password");
			if (entered == NULL || entered[0] == '\0') {
				reply.AddString("text", B_TRANSLATE("Please enter your password."));
			} else
				reply.AddString("text", B_TRANSLATE("That password is not right."));
		} else
		if (status == ENOENT)
			reply.AddString("text", B_TRANSLATE("That password is not right."));
		else if (status == B_NAME_NOT_FOUND || status == B_TIMED_OUT)
			reply.AddString("text", B_TRANSLATE("Could not start the desktop."));
		else {
			BString text(B_TRANSLATE("Could not start the session: %error%"));
			text.ReplaceFirst("%error%", strerror(status));
			reply.AddString("text", text.String());
		}
// SPDX-SnippetEnd

		message->SendReply(&reply);
	}
}


void
LoginApp::HandleAdmin(BMessage* message)
{
	BMessage reply;
	handle_admin_message(message, reply);
	message->SendReply(&reply);
}


void
LoginApp::Lock(uid_t targetUid)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fLockWindow != NULL) {
		if (fLockWindow->Lock()) {
			fLockWindow->Activate(true);
			fLockWindow->Unlock();
		}
		return;
	}
	uid_t shownUid = (uid_t)atomic_get(&fActiveUid);
	if (targetUid >= kMinPersonUid && targetUid != shownUid)
		return;
	// A question on screen ends as No; the lock screen takes its place.
	_CancelElevations((uid_t)-1);

	BString name;
	uid_t lockUid = targetUid >= kMinPersonUid ? targetUid : shownUid;
	if (lockUid >= kMinPersonUid) {
		struct passwd* pwd = getpwuid(lockUid);
		if (pwd != NULL && pwd->pw_name != NULL)
			name = pwd->pw_name;
	}
	if (name.Length() == 0 && signed_in_name(name) != B_OK)
		return;

	// The guest has no password; never lock a guest session (#72).
	if (is_guest_account(name.String()))
		return;

	// Fast user switching: lock lives on Login's own desktop (uid 0).
	// Only record the switch if app_server actually activates desktop 0;
	// otherwise refuse and log rather than failing open.
	bigtime_t tLock = system_time();
	status_t actStatus = _AppServerActivateDesktop(0);
	syslog(LOG_DEBUG, "switch-timing: lock uid=%d activate=%lld ms status=%s",
		(int)shownUid, (long long)((system_time() - tLock) / 1000),
		strerror(actStatus));
	if (actStatus != B_OK) {
		r5_session_log("lock failed: activate desktop 0: %s",
			strerror(actStatus));
		return;
	}
	if (shownUid >= kMinPersonUid)
		_NotifySessionVisible(shownUid, false);
	// The locked person's keymap stays for their password (review C
	// follow-up); Sign in and a switch get Sign in's own.
	uid_t lockedUid = 0;
	{
		struct passwd* locked = getpwnam(name.String());
		if (locked != NULL && locked->pw_uid >= kMinPersonUid)
			lockedUid = locked->pw_uid;
	}
	_SetActiveAudioUid(0, lockedUid);
	atomic_set(&fActiveUid, 0);
	fLockedLogin = name;
	clear_desktop_session();

	// Walked away: a preference grant must not stay open behind the lock.
	clear_admin_grants();
	r5_session_log("lock %s (uid %d)", name.String(), (int)lockUid);
	fLockWindow = new LockWindow(name.String());
	atomic_set(&fLocked, 1);
	fLockWindow->Show();
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
void
LoginApp::SwitchUser(uid_t targetUid)
{
	uid_t shownUid = (uid_t)atomic_get(&fActiveUid);
	if (targetUid >= kMinPersonUid
		&& (targetUid != shownUid || fLockWindow != NULL)) {
		return;
	}
	_CancelElevations((uid_t)-1);
	bigtime_t tSwitch = system_time();
	status_t actStatus = _AppServerActivateDesktop(0);
	syslog(LOG_DEBUG,
		"switch-timing: switch-user uid=%d->0 activate=%lld ms status=%s",
		(int)shownUid, (long long)((system_time() - tSwitch) / 1000),
		strerror(actStatus));
	if (actStatus != B_OK) {
		r5_session_log("switch user failed: activate desktop 0: %s",
			strerror(actStatus));
		return;
	}
	clear_admin_grants();
	if (shownUid >= kMinPersonUid)
		_NotifySessionVisible(shownUid, false);
	_SetActiveAudioUid(0);
	atomic_set(&fActiveUid, 0);
	fLockedLogin = "";
	clear_desktop_session();
	_CloseLock();
	r5_session_log("switch user -> Sign in");
	_ShowLogin();
}
// SPDX-SnippetEnd


void
LoginApp::Unlock(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Issue #5043: the password is wiped where the message keeps it when
	// this returns, on every path; the looper frees it without wiping.
	SignInMessageWiper wiper(message);
// SPDX-SnippetEnd
	bigtime_t tUnlock = system_time();
	BString name(fLockedLogin);
	if (name.Length() == 0)
		signed_in_name(name);
	const char* password = message->GetString("password");
	status_t status = name.Length() > 0 ? B_OK : B_NAME_NOT_FOUND;
	if (status == B_OK)
		status = ValidateLogin(name.String(), password);

	BMessage reply(status == B_OK ? kLoginOk : kLoginBad);
	if (status != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
		if (password == NULL || password[0] == '\0')
			reply.AddString("text", B_TRANSLATE("Please enter your password."));
		else
// SPDX-SnippetEnd
			reply.AddString("text", B_TRANSLATE("That password is not right."));
	}
	message->SendReply(&reply);
	if (status != B_OK)
		return;

	// Same session. Return to this person's desktop with its own workspaces.
	r5_session_log("unlock %s", name.String());
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	struct passwd* pwd = getpwnam(name.String());
	uid_t uid = (pwd != NULL) ? pwd->pw_uid : 0;
	if (uid >= kMinPersonUid) {
		bigtime_t tAct = system_time();
		status_t actStatus = _AppServerActivateDesktop(uid);
		syslog(LOG_DEBUG,
			"switch-timing: unlock uid=%d validate=%lld ms activate=%lld ms "
			"total=%lld ms status=%s",
			(int)uid, (long long)((tAct - tUnlock) / 1000),
			(long long)((system_time() - tAct) / 1000),
			(long long)((system_time() - tUnlock) / 1000),
			strerror(actStatus));
		if (actStatus != B_OK) {
			r5_session_log("unlock failed: activate desktop %d: %s",
				(int)uid, strerror(actStatus));
			BAlert* alert = new BAlert(B_TRANSLATE("Error"),
				B_TRANSLATE("Could not switch back to your desktop. "
					"Try unlocking again."),
				B_TRANSLATE("OK"));
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
			return;
		}
		set_active_session(name.String());
		atomic_set(&fActiveUid, (int32)uid);
		_SetActiveAudioUid(uid);
		_NotifySessionVisible(uid, true);
	}
	fLockedLogin = "";
// SPDX-SnippetEnd
	_CloseLock();
}


void
LoginApp::_CloseLock()
{
	if (fLockWindow == NULL)
		return;
	BWindow* window = fLockWindow;
	fLockWindow = NULL;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	atomic_set(&fLocked, 0);
// SPDX-SnippetEnd
	if (window->Lock())
		window->Quit();
}


void
LoginApp::Logout(uid_t targetUid)
{
	// Do not call the launch daemon. Stop/SetEnabled/GetJobs wait for a
	// reply; launch_daemon user is the team in the crash dialog, and while
	// it sits in the debugger that reply never comes.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	BString loggedOutName;
	if (targetUid >= kMinPersonUid) {
		struct passwd* pwd = getpwuid(targetUid);
		if (pwd != NULL && pwd->pw_name != NULL)
			loggedOutName = pwd->pw_name;
	}
	if (loggedOutName.Length() == 0 && fLockedLogin.Length() > 0)
		loggedOutName = fLockedLogin;
	if (loggedOutName.Length() == 0)
		signed_in_name(loggedOutName);

	bool wasGuest = loggedOutName.Length() > 0
		&& is_guest_account(loggedOutName.String());
	uid_t loggedOutUid = targetUid;
	if (loggedOutUid < kMinPersonUid && loggedOutName.Length() > 0) {
		struct passwd* pwd = getpwnam(loggedOutName.String());
		if (pwd != NULL)
			loggedOutUid = pwd->pw_uid;
	}

	uid_t shownUid = (uid_t)atomic_get(&fActiveUid);
	bool wasActive = (loggedOutUid >= kMinPersonUid && shownUid == loggedOutUid);
	bool wasLocked = (fLockWindow != NULL && fLockedLogin == loggedOutName);

	r5_session_log("logout %s (uid %d)", loggedOutName.String(),
		(int)loggedOutUid);
	if (loggedOutUid >= kMinPersonUid)
		_CancelElevations(loggedOutUid);
	if (loggedOutName.Length() > 0)
		remove_signed_in_session(loggedOutName.String());
	// Issue #5530: a new sign-in reads the environment again.
	if (loggedOutUid >= kMinPersonUid)
		_ForgetSessionEnvironment(loggedOutUid);

	// Ask apps to quit while the person's desktop is still visible (if active)
	// so any "Save changes?" alert can be seen before the 3 s stop.
	if (loggedOutUid >= kMinPersonUid) {
		_QuitUserAppsFor(loggedOutUid);
		_WaitGoneFor("application/x-vnd.Haiku-keystore_server", loggedOutUid);
		_WaitGoneFor("application/x-vnd.Haiku-notification_server",
			loggedOutUid);
		_WaitGoneFor("application/x-vnd.Be-TRAK", loggedOutUid);
		_WaitGoneFor("application/x-vnd.Be-TSKB", loggedOutUid);
		// Issue #4642: what the roster does not list stops too. Only the
		// uid of the person who logs out — never another signed-in person.
		// Before that, their network shares: the server of a share runs as
		// them (#5151).
		release_shares_of_uid(loggedOutUid);
		stop_teams_of_uid(loggedOutUid);
	}

	bool canDestroyDesktop = true;
	if (wasActive) {
		_NotifySessionVisible(loggedOutUid, false);
		_SetActiveAudioUid(0);
		status_t actStatus = _AppServerActivateDesktop(0);
		if (actStatus == B_OK) {
			atomic_set(&fActiveUid, 0);
			clear_desktop_session();
		} else {
			r5_session_log("logout: activate desktop 0 failed: %s",
				strerror(actStatus));
			canDestroyDesktop = false;
		}
	}
	if (loggedOutUid >= kMinPersonUid && canDestroyDesktop)
		_AppServerDestroyDesktop(loggedOutUid);

	if (wasGuest) {
		r5_session_log("wipe guest home");
		wipe_guest_home();
	}
	if (wasActive || wasLocked) {
		if (wasLocked) {
			fLockedLogin = "";
			_CloseLock();
		}
		clear_admin_grants();
		_ShowLogin();
	}
	r5_session_log("logout done");
// SPDX-SnippetEnd
}


status_t
LoginApp::ValidateLogin(const char* login, const char* password)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (is_guest_account(login)) {
		if (!is_guest_enabled())
			return B_NOT_ALLOWED;
		BString error;
		status_t status = ensure_guest_account(error);
		if (status != B_OK)
			return status;
		return B_OK;
	}
// SPDX-SnippetEnd
	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || strcmp(pwd->pw_name, login) != 0)
		return ENOENT;

	if (account_password_matches(pwd, password))
		return B_OK;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Try R5: the medium's account has no password, and Sign in and the
	// lock let it in with none, as before. r5_admin_verify_password()
	// refuses an empty stored password since 9 Dec 2026, so that sudo and
	// the administrator prompt never do; this is Sign in's own exception.
	if (r5_is_live_medium() && account_has_no_password(pwd)
		&& (password == NULL || password[0] == '\0'))
		return B_OK;
// SPDX-SnippetEnd

	return B_PERMISSION_DENIED;
}


void
LoginApp::_EnableDesktopJobs()
{
	BLaunchRoster roster;
	for (int32 i = 0; kSessionJobs[i] != NULL; i++) {
		roster.SetEnabled(kSessionJobs[i], false);
		roster.Stop(kSessionJobs[i], true);
	}

	BStringList jobs;
	status_t jobsStatus = roster.GetJobs("desktop", jobs);
	if (jobsStatus != B_OK) {
		r5_session_log("GetJobs(desktop): %s", strerror(jobsStatus));
		syslog(LOG_WARNING, "Login: GetJobs(desktop) failed; "
			"session jobs stopped by name");
		return;
	}

	for (int32 i = 0; i < jobs.CountStrings(); i++) {
		const char* name = jobs.StringAt(i);
		if (is_session_job(name)) {
			roster.SetEnabled(name, false);
			roster.Stop(name, true);
		} else
			roster.SetEnabled(name, true);
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Issue #5530: r5-desktop reads /system/boot/SetupEnvironment as the person
// once per sign-in and gives Login the variables, each ending in a NUL. Login
// keeps them only as data, per uid, and never sets them itself: they hold the
// person's LIBRARY_PATH. Every later r5-desktop call for that person gets
// them on a pipe (--env-fd) and sets them after its uid drop. A new sign-in
// reads the file again. When the read fails, the record is only PATH=/bin:
// the later calls of that sign-in must not run a script that hangs again.
// r5-desktop runs the script itself only when Login has no record at all
// (Login was restarted).
static const size_t kMaxSessionEnvironment = 48 * 1024;
	// as r5-desktop's kMaxEnvironmentSize; a pipe holds 64 KiB
static const bigtime_t kSessionEnvironmentTimeout = 6000000;
	// r5-desktop stops the script after 5 s
static const bigtime_t kSessionEnvironmentExitTimeout = 1000000;
static const char kFallbackEnvironment[] = "PATH=/bin";
	// with its NUL: sizeof() counts it


// A pipe end at 3 or above: with 0, 1 or 2 closed in Login, pipe() could give
// one of those, and the child would see it as standard input or output.
static int
fd_above_standard(int fd)
{
	if (fd < 0 || fd > STDERR_FILENO)
		return fd;
	int moved = fcntl(fd, F_DUPFD, STDERR_FILENO + 1);
	close(fd);
	return moved;
}


static bool
session_pipe(int fds[2])
{
	if (pipe(fds) != 0)
		return false;
	fds[0] = fd_above_standard(fds[0]);
	fds[1] = fd_above_standard(fds[1]);
	if (fds[0] >= 0 && fds[1] >= 0)
		return true;
	if (fds[0] >= 0)
		close(fds[0]);
	if (fds[1] >= 0)
		close(fds[1]);
	return false;
}


static BString
session_environment_key(uid_t uid)
{
	BString key;
	key << "uid:" << (int32)uid;
	return key;
}


void
LoginApp::_ForgetSessionEnvironment(uid_t uid)
{
	AutoLocker<BLocker> locker(fSessionEnvironmentLock);
	fSessionEnvironments.RemoveName(session_environment_key(uid).String());
}


void
LoginApp::_LoadSessionEnvironment(const char* login, uid_t uid)
{
	_ForgetSessionEnvironment(uid);
	if (login == NULL || login[0] == '\0')
		return;

	bigtime_t start = system_time();
	char* list = NULL;
	size_t size = 0;
	bool usable = false;
	int fds[2];
	thread_id thread = -1;
	if (session_pipe(fds)) {
		fcntl(fds[0], F_SETFD, FD_CLOEXEC);
		char fdArg[16];
		snprintf(fdArg, sizeof(fdArg), "%d", fds[1]);
		const char* args[] = {
			"/system/apps/r5-desktop", "--user", login, "--print-env", fdArg,
			NULL
		};
		thread = load_image(5, args, (const char**)environ);
		close(fds[1]);
		if (thread < B_OK) {
			close(fds[0]);
			r5_session_log("load_image r5-desktop --print-env: %s",
				strerror(thread));
		}
	}

	if (thread >= B_OK) {
		resume_thread(thread);

		bool tooLarge = false;
		bigtime_t deadline = start + kSessionEnvironmentTimeout;
		char buffer[4096];
		while (true) {
			bigtime_t left = deadline - system_time();
			if (left <= 0)
				break;
			struct pollfd pollFd = { fds[0], POLLIN, 0 };
			int ready = poll(&pollFd, 1, (int)(left / 1000) + 1);
			if (ready < 0 && errno == EINTR)
				continue;
			if (ready <= 0)
				break;
			ssize_t bytesRead = read(fds[0], buffer, sizeof(buffer));
			if (bytesRead < 0 && errno == EINTR)
				continue;
			if (bytesRead <= 0)
				break;
			if (size + bytesRead > kMaxSessionEnvironment) {
				tooLarge = true;
				break;
			}
			char* grown = (char*)realloc(list, size + bytesRead);
			if (grown == NULL)
				break;
			list = grown;
			memcpy(list + size, buffer, bytesRead);
			size += bytesRead;
		}
		close(fds[0]);

		// Never longer than the time left plus a second: a r5-desktop that
		// does not end is killed.
		bigtime_t left = start + kSessionEnvironmentTimeout - system_time();
		if (left < 0)
			left = 0;
		status_t result = B_ERROR;
		status_t waited = wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT,
			left + kSessionEnvironmentExitTimeout, &result);
		if (waited != B_OK) {
			kill_thread(thread);
			wait_for_thread_etc(thread, B_RELATIVE_TIMEOUT,
				kSessionEnvironmentExitTimeout, &result);
			result = B_TIMED_OUT;
		}
		usable = result == B_OK && !tooLarge && size > 0
			&& list[size - 1] == '\0';
	}

	{
		AutoLocker<BLocker> locker(fSessionEnvironmentLock);
		if (usable) {
			fSessionEnvironments.AddData(session_environment_key(uid)
				.String(), B_RAW_TYPE, list, size);
		} else {
			fSessionEnvironments.AddData(session_environment_key(uid)
				.String(), B_RAW_TYPE, kFallbackEnvironment,
				sizeof(kFallbackEnvironment));
		}
	}
	free(list);
	r5_session_log("session environment of %s: %s, %d bytes", login,
		usable ? "read" : "not read, PATH=/bin", (int)size);
	syslog(LOG_DEBUG, "switch-timing: first sign-in uid=%d environment=%lld ms "
		"%s", (int)uid, (long long)((system_time() - start) / 1000),
		usable ? "read" : "not read");
}


// A pipe that holds this person's session environment, for one r5-desktop
// call; -1 when there is none. "recorded" says whether Login has a record for
// that person: without one r5-desktop reads the script itself, with one whose
// pipe failed it gets --no-setup-env and keeps PATH=/bin.
int
LoginApp::_SessionEnvironmentPipe(const char* login, bool& recorded)
{
	recorded = false;
	if (login == NULL || login[0] == '\0')
		return -1;
	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL)
		return -1;

	AutoLocker<BLocker> locker(fSessionEnvironmentLock);
	const void* data;
	ssize_t size;
	if (fSessionEnvironments.FindData(session_environment_key(pwd->pw_uid)
			.String(), B_RAW_TYPE, &data, &size) != B_OK) {
		return -1;
	}
	recorded = true;
	if (size <= 0 || (size_t)size > kMaxSessionEnvironment)
		return -1;

	int fds[2];
	if (!session_pipe(fds))
		return -1;
	fcntl(fds[1], F_SETFD, FD_CLOEXEC);
	// The pipe holds 64 KiB, so this never waits for the reader.
	ssize_t written = 0;
	while (written < size) {
		ssize_t bytes = write(fds[1], (const char*)data + written,
			size - written);
		if (bytes < 0 && errno == EINTR)
			continue;
		if (bytes <= 0)
			break;
		written += bytes;
	}
	close(fds[1]);
	if (written != size) {
		close(fds[0]);
		return -1;
	}
	return fds[0];
}
// SPDX-SnippetEnd


status_t
LoginApp::_LaunchSessionAppFor(const char* login, const char* program,
	const char* argument, const char* argument2, const char* argument3,
	const char* argument4)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Issue #5530: two more for --env-fd.
	const char* args[12];
// SPDX-SnippetEnd
	int32 count = 0;
	args[count++] = "/system/apps/r5-desktop";
	if (login != NULL && login[0] != '\0') {
		args[count++] = "--user";
		args[count++] = login;
	}
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Issue #5530: this session's environment, read at sign-in.
	bool environmentRecorded;
	int environmentFd = _SessionEnvironmentPipe(login, environmentRecorded);
	char environmentArg[16];
	if (environmentFd >= 0) {
		snprintf(environmentArg, sizeof(environmentArg), "%d", environmentFd);
		args[count++] = "--env-fd";
		args[count++] = environmentArg;
	} else if (environmentRecorded)
		args[count++] = "--no-setup-env";
	// SPDX-SnippetEnd
	args[count++] = program;
	if (argument != NULL && argument[0] != '\0')
		args[count++] = argument;
	if (argument2 != NULL && argument2[0] != '\0')
		args[count++] = argument2;
	if (argument3 != NULL && argument3[0] != '\0')
		args[count++] = argument3;
	if (argument4 != NULL && argument4[0] != '\0')
		args[count++] = argument4;
	args[count] = NULL;

	r5_session_log("launch %s (user %s)", program,
		login != NULL ? login : "?");
	thread_id thread = load_image(count, args, (const char**)environ);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (environmentFd >= 0)
		close(environmentFd);
	// SPDX-SnippetEnd
	if (thread < B_OK) {
		r5_session_log("load_image r5-desktop %s: %s", program,
			strerror(thread));
		return thread;
	}
	resume_thread(thread);

	status_t result = B_ERROR;
	wait_for_thread(thread, &result);
	if (result != B_OK) {
		r5_session_log("r5-desktop %s: %s", program, strerror(result));
		syslog(LOG_ERR, "Login: r5-desktop %s: %s", program, strerror(result));
		return result < B_OK ? result : B_ERROR;
	}
	r5_session_log("r5-desktop %s ok", program);
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
LoginApp::_LaunchSessionAppGetTeamFor(const char* login, const char* program,
	team_id* _outTeam)
{
	if (_outTeam != NULL)
		*_outTeam = -1;
	if (program == NULL || program[0] == '\0' || _outTeam == NULL)
		return B_BAD_VALUE;

	int fds[2];
	if (pipe(fds) != 0)
		return B_ERROR;
	fcntl(fds[0], F_SETFD, FD_CLOEXEC);

	// Build a private environment array for this single load_image() call so
	// Login's own environ is never mutated and no other child inherits the var.
	char envEntry[36];
	snprintf(envEntry, sizeof(envEntry), "R5_REPORT_TEAM_FD=%d", fds[1]);

	size_t envCount = 0;
	if (environ != NULL) {
		while (environ[envCount] != NULL)
			envCount++;
	}
	const char** childEnv = static_cast<const char**>(
		malloc((envCount + 2) * sizeof(const char*)));
	if (childEnv == NULL) {
		close(fds[0]);
		close(fds[1]);
		return B_NO_MEMORY;
	}
	size_t outIdx = 0;
	for (size_t i = 0; i < envCount; i++) {
		if (strncmp(environ[i], "R5_REPORT_TEAM_FD=", 18) == 0)
			continue;
		childEnv[outIdx++] = environ[i];
	}
	childEnv[outIdx++] = envEntry;
	childEnv[outIdx] = NULL;

	const char* args[7];
	int32 count = 0;
	args[count++] = "/system/apps/r5-desktop";
	if (login != NULL && login[0] != '\0') {
		args[count++] = "--user";
		args[count++] = login;
	}
	// Issue #5530: this session's environment, read at sign-in.
	bool environmentRecorded;
	int environmentFd = _SessionEnvironmentPipe(login, environmentRecorded);
	char environmentArg[16];
	if (environmentFd >= 0) {
		snprintf(environmentArg, sizeof(environmentArg), "%d", environmentFd);
		args[count++] = "--env-fd";
		args[count++] = environmentArg;
	} else if (environmentRecorded)
		args[count++] = "--no-setup-env";
	args[count++] = program;
	args[count] = NULL;
	r5_session_log("launch %s (user %s)", program,
		login != NULL ? login : "?");
	thread_id thread = load_image(count, args, childEnv);
	free(childEnv);
	close(fds[1]);
	if (environmentFd >= 0)
		close(environmentFd);
	if (thread < B_OK) {
		close(fds[0]);
		r5_session_log("load_image r5-desktop %s: %s", program,
			strerror(thread));
		return thread;
	}
	resume_thread(thread);

	status_t result = B_ERROR;
	wait_for_thread(thread, &result);

	team_id launchedTeam = -1;
	ssize_t n = read(fds[0], &launchedTeam, sizeof(launchedTeam));
	close(fds[0]);

	if (result != B_OK) {
		r5_session_log("r5-desktop %s: %s", program, strerror(result));
		return result < B_OK ? result : B_ERROR;
	}
	if (n != static_cast<ssize_t>(sizeof(launchedTeam)) || launchedTeam < 0)
		return B_ERROR;

	*_outTeam = launchedTeam;
	return B_OK;
}


void
LoginApp::_StopKeyStoreOfUid(uid_t uid)
{
	if (uid < kMinPersonUid)
		return;
	_WaitGoneFor("application/x-vnd.Haiku-keystore_server", uid);
}


void
LoginApp::_StartAndUnlockKeyStore(const char* login, const char* password)
{
	if (login == NULL)
		return;
	// Accounts step 5: no password. Try R5 (the live medium) gets a key store
	// in memory only, so mail and online storage can keep their sign-ins for
	// this session; they are forgotten at log out or shut down. Elsewhere
	// (the guest, an autologin) the key store stays locked.
	bool memoryOnly = false;
	if (password == NULL || password[0] == '\0') {
		if (!r5_is_live_medium() || is_guest_account(login))
			return;
		memoryOnly = true;
	}

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || pwd->pw_uid == 0 || pwd->pw_dir == NULL
		|| pwd->pw_dir[0] == '\0')
		return;

	static const char* kKeyStoreSig
		= "application/x-vnd.Haiku-keystore_server";
	// Only stop any stale keystore_server of THIS user — never another
	// signed-in person's keystore_server.
	_StopKeyStoreOfUid(pwd->pw_uid);

	team_id launchedTeam = -1;
	if (_LaunchSessionAppGetTeamFor(login, "/system/servers/keystore_server",
			&launchedTeam) != B_OK || launchedTeam < 0) {
		r5_session_log("keystore_server: launch failed");
		return;
	}

	// Wait until the exact team Login started registers with the roster.
	const bigtime_t deadline = system_time() + 5000000LL;
	app_info appInfo;
	bool ready = false;
	while (system_time() < deadline) {
		if (be_roster->GetRunningAppInfo(launchedTeam, &appInfo) == B_OK
			&& strcmp(appInfo.signature, kKeyStoreSig) == 0) {
			ready = true;
			break;
		}
		snooze(50000);
	}
	if (!ready) {
		r5_session_log("keystore_server: team %d did not register",
			(int)launchedTeam);
		return;
	}

	// Verify uid, image path, and exact team started by Login.
	team_info tInfo;
	BPath imgPath(&appInfo.ref);
	if (get_team_info(launchedTeam, &tInfo) != B_OK
		|| tInfo.uid != pwd->pw_uid || tInfo.uid == 0
		|| imgPath.InitCheck() != B_OK
		|| (strcmp(imgPath.Path(), "/boot/system/servers/keystore_server") != 0
			&& strcmp(imgPath.Path(), "/system/servers/keystore_server") != 0)) {
		r5_session_log("keystore_server: team verification failed");
		return;
	}

	if (memoryOnly) {
		BMessage memoryMsg(BPrivate::kMsgR5KeyStoreUnlock);
		memoryMsg.AddBool(BPrivate::kR5KSFieldMemoryOnly, true);
		BMessage memoryReply;
		status_t memoryStatus = r5_admin_send(BMessenger(NULL, launchedTeam),
			&memoryMsg, &memoryReply);
		if (memoryStatus == B_OK) {
			memoryStatus = memoryReply.GetInt32(BPrivate::kR5KSFieldStatus,
				B_ERROR);
		}
		r5_session_log("keystore_server: in memory (Try R5) %s",
			strerror(memoryStatus));
		return;
	}

	BPrivate::R5PasswordProtectorParams protParams;
	bool hasProtector = (BPrivate::R5KeyStoreCrypto::
		ReadAccountPasswordProtectorParams(pwd->pw_dir, pwd->pw_uid,
			protParams) == B_OK);
	if (!hasProtector) {
		protParams.kdf = BSecurityKit::BPasswordHash::DefaultParameters();
		if (BSecurityKit::BRandom::Fill(protParams.salt,
				sizeof(protParams.salt)) != B_OK)
			return;
	}

	BSecurityKit::BSecureBuffer kek;
	status_t status = BSecurityKit::BPasswordHash::DeriveKey(password,
		strlen(password), protParams.salt, sizeof(protParams.salt),
		protParams.kdf, kek, BSecurityKit::BSealedData::kKeySize);
	if (status != B_OK) {
		r5_session_log("keystore_server: key derivation failed");
		return;
	}

	BMessage unlockMsg(BPrivate::kMsgR5KeyStoreUnlock);
	unlockMsg.AddData(BPrivate::kR5KSFieldKek, B_RAW_TYPE, kek.Data(),
		kek.Size());
	if (!hasProtector) {
		unlockMsg.AddData(BPrivate::kR5KSFieldSalt, B_RAW_TYPE,
			protParams.salt, sizeof(protParams.salt));
		unlockMsg.AddUInt32(BPrivate::kR5KSFieldMemKiB,
			protParams.kdf.memoryKiB);
		unlockMsg.AddUInt32(BPrivate::kR5KSFieldPasses, protParams.kdf.passes);
		unlockMsg.AddUInt32(BPrivate::kR5KSFieldLanes, protParams.kdf.lanes);
	}
	kek.Clear();

	BMessage reply;
	status = r5_admin_send(BMessenger(NULL, launchedTeam), &unlockMsg, &reply);
	BSecurityKit::BSecureBuffer::WipeMessageField(unlockMsg,
		BPrivate::kR5KSFieldKek);
	unlockMsg.MakeEmpty();
	if (status != B_OK) {
		r5_session_log("keystore_server: unlock handoff failed: %s",
			strerror(status));
		return;
	}
	int32 ksStatus = reply.GetInt32(BPrivate::kR5KSFieldStatus, B_ERROR);

	// Safety net: Login already verified the sign-in password, so if the
	// existing protector refused it (e.g. password changed via passwd in
	// Terminal), move the current store aside as .old* and initialize a fresh
	// store with this password, triggering "Do you still know your old
	// password?" in keystore_server. keystore_server answers
	// B_PERMISSION_DENIED only when the protector itself does not open; a
	// damaged database or a refused sender (B_NOT_ALLOWED) is not a mismatch
	// and must not move the store aside.
	if (hasProtector && ksStatus == B_PERMISSION_DENIED) {
		uint8 freshSalt[16];
		BSecurityKit::BPasswordHash::Parameters freshParams
			= BSecurityKit::BPasswordHash::DefaultParameters();
		BSecurityKit::BSecureBuffer freshKek;
		if (BSecurityKit::BRandom::Fill(freshSalt, sizeof(freshSalt)) == B_OK
			&& BSecurityKit::BPasswordHash::DeriveKey(password,
				strlen(password), freshSalt, sizeof(freshSalt), freshParams,
				freshKek, BSecurityKit::BSealedData::kKeySize) == B_OK) {
			BMessage recoverMsg(BPrivate::kMsgR5KeyStoreUnlock);
			recoverMsg.AddBool(BPrivate::kR5KSFieldRecoverMismatch, true);
			recoverMsg.AddData(BPrivate::kR5KSFieldKek, B_RAW_TYPE,
				freshKek.Data(), freshKek.Size());
			recoverMsg.AddData(BPrivate::kR5KSFieldSalt, B_RAW_TYPE,
				freshSalt, sizeof(freshSalt));
			recoverMsg.AddUInt32(BPrivate::kR5KSFieldMemKiB,
				freshParams.memoryKiB);
			recoverMsg.AddUInt32(BPrivate::kR5KSFieldPasses,
				freshParams.passes);
			recoverMsg.AddUInt32(BPrivate::kR5KSFieldLanes,
				freshParams.lanes);
			freshKek.Clear();

			BMessage recoverReply;
			status = r5_admin_send(BMessenger(NULL, launchedTeam),
				&recoverMsg, &recoverReply);
			BSecurityKit::BSecureBuffer::WipeMessageField(recoverMsg,
				BPrivate::kR5KSFieldKek);
			recoverMsg.MakeEmpty();
			if (status == B_OK) {
				ksStatus = recoverReply.GetInt32(BPrivate::kR5KSFieldStatus,
					B_ERROR);
			} else
				ksStatus = status;
			r5_session_log("keystore_server: mismatch recovery %s",
				strerror(ksStatus));
			return;
		}
		freshKek.Clear();
	}

	r5_session_log("keystore_server: unlock %s", strerror(ksStatus));
}
// SPDX-SnippetEnd


void
LoginApp::_StartVirtualBoxGuest(const char* login)
{
	// The desktop target in launch_daemon is not enabled. Sign in starts
	// these itself, and only when the guest device is there. QEMU and real
	// hardware have no /dev/misc/vboxguest, so this returns without mounting.
	if (access("/dev/misc/vboxguest", F_OK) != 0)
		return;

	if (!team_named("VBoxService")) {
		_LaunchSessionAppFor(login, "/system/non-packaged/bin/VBoxService",
			"-f", "--disable-memballoon", "--timesync-no-set-start");
	}

	BPath home;
	if (_SessionHomeFor(login, home) == B_OK) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// Audit P5: the login name too, so the script makes the Desktop
		// link as the person (r5-desktop) and never as root.
		// The script itself does not go through r5-desktop (issue #5538):
		// it mounts the shares, which takes root, and r5-desktop gives up
		// uid 0. A person's environment must not reach a root script
		// either, so it sets its own PATH.
		const char* args[] = {
			"/bin/sh",
			"/system/non-packaged/bin/r5-vbox-shares",
			home.Path(),
			login,
			NULL
		};
		r5_session_log("launch r5-vbox-shares %s", home.Path());
		thread_id thread = load_image(4, args, (const char**)environ);
		// SPDX-SnippetEnd
		if (thread < B_OK) {
			r5_session_log("r5-vbox-shares: %s", strerror(thread));
		} else {
			resume_thread(thread);
			status_t result = B_ERROR;
			wait_for_thread(thread, &result);
			r5_session_log("r5-vbox-shares: %s", strerror(result));
		}
	}

	if (!be_roster->IsRunning("application/x-vnd.Oracle-VBoxGuest"))
		_LaunchSessionAppFor(login, "/system/non-packaged/bin/VBoxTray");
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
static bool
gpu_selftest_requested()
{
	// The computer's driver settings (home layout, 9 Dec 2026, R5 Operating
	// System Contributors): Haiku's parser reads the system file
	// (reuse audit C1). radeon_hd's file always, as before; then every GPU
	// driver with a render node, by the rule of r5_gpu_node.h (Intel since
	// I2b, where the switch also turns on the driver's stage P).
	char driver[64];
	strlcpy(driver, R5_GPU_FIRST_DRIVER, sizeof(driver));
	for (int index = -1; index < 0
			|| r5_gpu_driver_at(index, driver, sizeof(driver)) == 0;
			index++) {
		if (index >= 0 && strcmp(driver, R5_GPU_FIRST_DRIVER) == 0)
			continue;
		void* handle = load_driver_settings(driver);
		if (handle == NULL)
			continue;
		bool on = get_driver_boolean_parameter(handle, "gpu_selftest", false,
			true);
		unload_driver_settings(handle);
		if (on)
			return true;
	}
	return false;
}
// SPDX-SnippetEnd



// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether the person has launch files of their own, in one of the two
	folders the launch_daemon of their session reads (LaunchDaemon::
	ReadyToRun()).
*/
static bool
has_launch_files(const char* login)
{
	struct passwd* account = getpwnam(login);
	if (account == NULL || account->pw_uid < kMinPersonUid
		|| account->pw_dir == NULL) {
		return false;
	}
	static const char* const kFolders[] = {
		"config/settings/launch",
		"config/non-packaged/data/launch"
	};
	for (size_t i = 0; i < B_COUNT_OF(kFolders); i++) {
		BPath path(account->pw_dir, kFolders[i]);
		BDirectory folder(path.Path());
		if (folder.InitCheck() == B_OK && folder.CountEntries() > 0)
			return true;
	}
	return false;
}
// SPDX-SnippetEnd


void
LoginApp::_LaunchSessionHooks(const char* login)
{
	status_t status = _LaunchSessionAppFor(login, "/system/bin/dstcheck");
	if (status != B_OK)
		r5_session_log("dstcheck: %s", strerror(status));

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Once per boot: Login stays the same process across log out and sign
	// in. The self-test's stages are meant to run before any other GPU
	// client; a second run at the next sign-in froze the 5625U (M10 stick).
	static bool sGpuSelftestStarted = false;
	if (gpu_selftest_requested() && !sGpuSelftestStarted) {
		sGpuSelftestStarted = true;
		status = _LaunchSessionAppFor(login, "/system/bin/r5-gpu-selftest");
		if (status != B_OK)
			r5_session_log("r5-gpu-selftest: %s", strerror(status));
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Startup programs (issue #5196, owner, 10 Dec 2026): they run as the
	// person who signs in, with that person's own settings, like startup
	// programs on Windows and macOS. They were the jobs LaunchBox and
	// x-vnd.Be-POST of the launch target "desktop", which Sign in never
	// starts. r5-desktop tests the setting after it became the person
	// (--if-setting), so root never reads it. Every person who signs in,
	// also a second one with fast user switching, gets their own; they stop
	// with the person's other teams at log out (stop_teams_of_uid()).
	// Not in Safe mode, like the jobs' no_safemode.
	if (!is_safe_mode()) {
		status = _LaunchSessionAppFor(login, "--if-setting",
			"LaunchBox/main_settings", "autostart", "/system/apps/LaunchBox");
		if (status != B_OK)
			r5_session_log("LaunchBox: %s", strerror(status));
		status = _LaunchSessionAppFor(login, "--if-setting",
			"Mail/new_mail_daemon", "DaemonAutoStarts",
			"/system/servers/mail_daemon");
		if (status != B_OK)
			r5_session_log("mail_daemon: %s", strerror(status));

		// The person's own launch files (owner, 23 Dec 2026, issue #5214):
		// a launch_daemon session that becomes the person before it reads
		// them. Only for a person who has any.
		if (has_launch_files(login)) {
			status = BLaunchRoster().StartSession(login);
			r5_session_log("launch session for %s: %s", login,
				strerror(status));
		}
	}
// SPDX-SnippetEnd

	BPath home;
	if (_SessionHomeFor(login, home) != B_OK)
		return;

	BPath script(home);
	if (script.Append("config/settings/boot/UserBootscript") == B_OK
		&& access(script.Path(), R_OK) == 0) {
		status = _LaunchSessionAppFor(login, "/bin/sh", script.Path());
		if (status != B_OK)
			r5_session_log("UserBootscript: %s", strerror(status));
	}

	BPath marker(home);
	if (marker.Append("config/settings/first_login") == B_OK
		&& access(marker.Path(), F_OK) == 0) {
		status = _LaunchSessionAppFor(login, "/bin/sh",
			"/system/boot/PostInstallScript", "first login", marker.Path(),
			"/boot/system/boot/first-login");
		if (status != B_OK)
			r5_session_log("first-login: %s", strerror(status));
	}
}


status_t
LoginApp::_SessionHomeFor(const char* login, BPath& path) const
{
	if (login == NULL || login[0] == '\0')
		return B_NAME_NOT_FOUND;

	struct passwd* pwd = getpwnam(login);
	if (pwd == NULL || pwd->pw_dir == NULL || pwd->pw_dir[0] == '\0')
		return ENOENT;
	return path.SetTo(pwd->pw_dir);
}


status_t
LoginApp::_WaitRunning(const char* signature)
{
	const bigtime_t deadline = system_time() + 8000000LL;
	while (system_time() < deadline) {
		if (be_roster->IsRunning(signature))
			return B_OK;
		snooze(100000);
	}
	r5_session_log("timeout waiting for %s", signature);
	return B_TIMED_OUT;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
LoginApp::_WaitSessionTeamFor(const char* signature, uid_t uid,
	const char* path)
{
	bigtime_t deadline = system_time() + 8000000LL;
	// 7 Dec 2026: 8 s without progress, not 8 s in all. On a busy computer
	// Tracker may need longer to reach the roster; while its team still
	// uses the processor it is starting, not hanging.
	bigtime_t lastTime = path != NULL ? starting_team_time(uid, path) : -1;
	if (path != NULL) {
		r5_session_log("%s (uid %d) starting: %s %s", signature, (int)uid,
			path, lastTime >= 0 ? "found" : "not found");
	}
	while (true) {
		if (system_time() >= deadline) {
			bigtime_t time = path != NULL
				? starting_team_time(uid, path) : -1;
			if (time < 0 || time <= lastTime)
				break;
			r5_session_log("%s (uid %d) still starting", signature, (int)uid);
			lastTime = time;
			deadline = system_time() + 8000000LL;
		}
// SPDX-SnippetEnd
		BList teams;
		be_roster->GetAppList(signature, &teams);
		for (int32 i = 0; i < teams.CountItems(); i++) {
			team_id team = (team_id)(addr_t)teams.ItemAt(i);
			team_info info;
			if (get_team_info(team, &info) == B_OK && info.uid == uid) {
				r5_session_log("%s team %d uid=%d gid=%d", signature,
					(int)team, (int)info.uid, (int)info.gid);
				return B_OK;
			}
		}
		snooze(100000);
	}
	r5_session_log("timeout waiting for %s (uid %d)", signature, (int)uid);
	return B_TIMED_OUT;
}


void
LoginApp::_HideLogin()
{
	if (fLoginWindow != NULL) {
		BWindow* window = fLoginWindow;
		fLoginWindow = NULL;
		if (window->Lock())
			window->Quit();
	}
	if (fDesktopWindow != NULL) {
		BWindow* window = fDesktopWindow;
		fDesktopWindow = NULL;
		if (window->Lock())
			window->Quit();
	}
}


void
LoginApp::_ShowLogin()
{
	if (fDesktopWindow == NULL) {
		BScreen screen;
		fDesktopWindow = new DesktopWindow(screen.Frame(), false);
		fDesktopWindow->Show();
	} else if (fDesktopWindow->Lock()) {
		if (fDesktopWindow->IsHidden())
			fDesktopWindow->Show();
		fDesktopWindow->Unlock();
	}
	_OpenLoginWindow();
}


void
LoginApp::_OpenLoginWindow()
{
	if (fLoginWindow != NULL) {
		BWindow* old = fLoginWindow;
		fLoginWindow = NULL;
		if (old->Lock())
			old->Quit();
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fLoginWindow = new LoginWindow(BRect(0, 0, 440, 380));
// SPDX-SnippetEnd
	fLoginWindow->Show();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether \a team runs the launch_daemon. By its image: the registrar does
	not list launch_daemons, and a team sets its own arguments.
*/
static bool
is_launch_daemon(team_id team)
{
	image_info image;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &image) == B_OK) {
		if (image.type == B_APP_IMAGE) {
			return strcmp(image.name,
				"/boot/system/servers/launch_daemon") == 0;
		}
	}
	return false;
}


//!	Ends the launch_daemon session of a person, and waits up to a second.
static void
stop_launch_daemon_of(uid_t uid)
{
	const bigtime_t deadline = system_time() + 1000000LL;
	bool asked = false;
	while (true) {
		bool left = false;
		int32 cookie = 0;
		team_info info;
		while (get_next_team_info(&cookie, &info) == B_OK) {
			if (info.uid != uid || !is_launch_daemon(info.team))
				continue;
			left = true;
			if (!asked)
				send_signal(info.team, SIGTERM);
		}
		asked = true;
		if (!left || system_time() >= deadline)
			return;
		snooze(20000);
	}
}


// SPDX-SnippetEnd
void
LoginApp::_QuitUserAppsFor(uid_t uid)
{
	if (uid < kMinPersonUid)
		return;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The person's launch_daemon first (issue #5214), or it would start a
	// service again that quits here.
	stop_launch_daemon_of(uid);
// SPDX-SnippetEnd

	BList teams;
	be_roster->GetAppList(&teams);
	team_id self = Team();
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		team_info tInfo;
		if (get_team_info(team, &tInfo) != B_OK || tInfo.uid != uid)
			continue;
		app_info info;
		if (be_roster->GetRunningAppInfo(team, &info) != B_OK)
			continue;
		if (keep_team(info, self))
			continue;
		BMessenger(NULL, team).SendMessage(B_QUIT_REQUESTED);
	}

	const bigtime_t deadline = system_time() + 3000000LL;
	for (;;) {
		BList leftover;
		BList live;
		be_roster->GetAppList(&live);
		for (int32 i = 0; i < live.CountItems(); i++) {
			team_id team = (team_id)(addr_t)live.ItemAt(i);
			team_info tInfo;
			if (get_team_info(team, &tInfo) != B_OK || tInfo.uid != uid)
				continue;
			app_info info;
			if (be_roster->GetRunningAppInfo(team, &info) != B_OK)
				continue;
			if (keep_team(info, self))
				continue;
			leftover.AddItem((void*)(addr_t)team);
		}
		if (leftover.IsEmpty())
			return;
		if (system_time() < deadline) {
			snooze(100000);
			continue;
		}
		for (int32 i = 0; i < leftover.CountItems(); i++) {
			team_id team = (team_id)(addr_t)leftover.ItemAt(i);
			app_info info;
			const char* name = "app";
			if (be_roster->GetRunningAppInfo(team, &info) == B_OK
				&& info.signature[0] != '\0')
				name = info.signature;
			r5_session_log("killing leftover %s team %d (uid %d)", name,
				(int)team, (int)uid);
			kill_team(team);
		}
		const bigtime_t killDeadline = system_time() + 1000000LL;
		while (system_time() < killDeadline) {
			BList still;
			be_roster->GetAppList(&still);
			bool remain = false;
			for (int32 i = 0; i < still.CountItems(); i++) {
				team_id team = (team_id)(addr_t)still.ItemAt(i);
				team_info tInfo;
				if (get_team_info(team, &tInfo) != B_OK || tInfo.uid != uid)
					continue;
				app_info info;
				if (be_roster->GetRunningAppInfo(team, &info) != B_OK)
					continue;
				if (keep_team(info, self))
					continue;
				remain = true;
				break;
			}
			if (!remain)
				return;
			snooze(100000);
		}
		return;
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
BMessage*
login_local_message(uint32 what)
{
	BMessage* message = new BMessage(what);
	if (r5_admin_mark_local(message) != B_OK)
		syslog(LOG_ERR, "Login: no token for its own messages");
	return message;
}


// Issue #4642 kept a list of system servers by the program name in
// team_info.args. Accounts and privilege audit P8 (9 Dec 2026): args is
// argv, which every program chooses for itself ("kernel_team",
// "/system/servers/app_server"), so a person's program survived Log out and
// the guest's wipe. The system servers run as uid 0 and the function below
// only stops a person's uid, so nothing is kept by name any more.


// Whether the person has a network share folder, and in "_mounted" whether one
// of theirs is mounted. Reads the folder of uid 0 they are in, never a share:
// its server may not answer.
static bool
has_share_folder(uid_t uid, bool& _mounted)
{
	_mounted = false;
	bool found = false;
	DIR* directory = opendir(kNetworkShareFolder);
	if (directory == NULL)
		return false;

	struct stat st;
	const BString prefix = BString() << (uint32)uid << "-";
	if (fstat(dirfd(directory), &st) == 0) {
		while (struct dirent* entry = readdir(directory)) {
			if (strncmp(entry->d_name, prefix.String(), prefix.Length()) != 0)
				continue;
			found = true;
			if (entry->d_dev != st.st_dev)
				_mounted = true;
		}
	}
	closedir(directory);
	return found;
}


// Has the mount server unmount the network shares of someone who logs out
// (#5151). When it does not get that done in time, the servers of the shares
// are stopped with the person's other teams, and nobody can read them either.
static void
release_shares_of_uid(uid_t uid)
{
	bool mounted;
	if (uid < kMinPersonUid || !has_share_folder(uid, mounted))
		return;

	BMessage request(kReleaseNetworkShares);
	request.AddInt32("uid", (int32)uid);
	BMessage reply;
	status_t status = r5_admin_send(BMessenger(kMountServerSignature),
		&request, &reply);
	if (status == B_OK)
		status = reply.GetInt32("error", B_ERROR);

	const bigtime_t deadline = system_time() + 10000000LL;
	while (status == B_OK && has_share_folder(uid, mounted) && mounted) {
		if (system_time() >= deadline)
			status = B_TIMED_OUT;
		else
			snooze(50000);
	}
	if (status != B_OK) {
		r5_session_log("logout: network shares of uid %d: %s", (int)uid,
			strerror(status));
	}
}


// Stops every team of "uid" by the uid the kernel gives the team, not by
// the roster: SIGTERM, then after a second kill_team(). Only that uid: a
// person uid, never uid 0, never another signed-in person.
static void
stop_teams_of_uid(uid_t uid)
{
	if (uid < kMinPersonUid)
		return;
	team_id self = be_app != NULL ? be_app->Team() : -1;
	int32 cookie = 0;
	team_info info;
	int32 signalled = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid != uid || info.team == self || info.team <= 1)
			continue;
		send_signal(info.team, SIGTERM);
		signalled++;
	}
	if (signalled == 0)
		return;
	r5_session_log("logout: SIGTERM to %d teams of uid %d", (int)signalled,
		(int)uid);

	const bigtime_t deadline = system_time() + 1000000LL;
	for (;;) {
		bool left = false;
		cookie = 0;
		while (get_next_team_info(&cookie, &info) == B_OK) {
			if (info.uid == uid && info.team != self && info.team > 1) {
				left = true;
				break;
			}
		}
		if (!left)
			return;
		if (system_time() >= deadline)
			break;
		snooze(100000);
	}
	cookie = 0;
	while (get_next_team_info(&cookie, &info) == B_OK) {
		if (info.uid != uid || info.team == self || info.team <= 1)
			continue;
		r5_session_log("logout: killing team %d of uid %d", (int)info.team,
			(int)uid);
		kill_team(info.team);
	}
}


struct HomeWalkJob {
	BString		name;
	uid_t		uid;
	gid_t		gid;
	BMessenger	view;
	BMessenger	app;
};


static void
home_walk_progress_report(int64 count, void* cookie)
{
	HomeWalkJob* job = (HomeWalkJob*)cookie;
	BString text;
	text = B_TRANSLATE("Preparing your files\xe2\x80\xa6 %count%");
	BString number;
	number << count;
	text.ReplaceFirst("%count%", number);
	BMessage* progress = login_local_message(kLoginProgress);
	progress->AddString("text", text.String());
	job->view.SendMessage(progress);
	delete progress;
}


static status_t
home_walk_thread(void* data)
{
	HomeWalkJob* job = (HomeWalkJob*)data;
	status_t status = move_first_home(job->name.String(), job->uid,
		job->gid, &home_walk_progress_report, job);
	r5_session_log("home walk for uid %d: %s", (int)job->uid,
		strerror(status));
	BMessage* done = login_local_message(kHomeWalkDone);
	done->AddInt32("status", status);
	job->app.SendMessage(done);
	delete done;
	delete job;
	return B_OK;
}


status_t
LoginApp::_StartHomeWalk(BMessage* message, const char* name, uid_t uid,
	gid_t gid)
{
	if (fHomeWalkThread >= 0 || fPendingLogin != NULL)
		return B_BUSY;
	HomeWalkJob* job = new(std::nothrow) HomeWalkJob;
	if (job == NULL)
		return B_NO_MEMORY;
	job->name = name;
	job->uid = uid;
	job->gid = gid;
	job->view = message->ReturnAddress();
	job->app = BMessenger(this);

	thread_id thread = spawn_thread(&home_walk_thread, "home walk",
		B_LOW_PRIORITY, job);
	if (thread < 0) {
		delete job;
		return thread;
	}
	if (message == CurrentMessage())
		message = DetachCurrentMessage();
	fPendingLogin = message;
	fHomeWalkThread = thread;
	// #4702: the walk does not need the passwords; the sign-in needs them
	// again when it goes on. Until then they wait in locked memory, and the
	// message's copies are wiped. A password that cannot be moved stays in
	// the message, as before.
	{
		const char* fields[] = { "password", "new password" };
		BSecurityKit::BSecureBuffer* buffers[]
			= { &fPendingPassword, &fPendingNewPassword };
		for (int32 i = 0; i < 2; i++) {
			buffers[i]->Clear();
			const char* value = message->GetString(fields[i], NULL);
			if (value == NULL)
				continue;
			if (buffers[i]->SetTo(value, strlen(value) + 1) == B_OK)
				BSecurityKit::BSecureBuffer::WipeMessageField(*message,
					fields[i]);
		}
	}
	r5_session_log("home walk for uid %d started", (int)uid);
	home_walk_progress_report(0, job);
	resume_thread(thread);
	return B_OK;
}


void
LoginApp::_HomeWalkDone(BMessage* message)
{
	if (fPendingLogin == NULL)
		return;
	if (fHomeWalkThread >= 0) {
		status_t exitValue;
		wait_for_thread(fHomeWalkThread, &exitValue);
		fHomeWalkThread = -1;
	}
	BMessage* pending = fPendingLogin;
	status_t status = message->GetInt32("status", B_ERROR);
	// #4702: the passwords go back into the message only now; TryLogin()
	// wipes them there (SignInMessageWiper).
	const char* fields[] = { "password", "new password" };
	BSecurityKit::BSecureBuffer* buffers[]
		= { &fPendingPassword, &fPendingNewPassword };
	for (int32 i = 0; i < 2; i++) {
		if (status == B_OK && !buffers[i]->IsEmpty()) {
			pending->AddString(fields[i],
				reinterpret_cast<const char*>(buffers[i]->Data()));
		}
		buffers[i]->Clear();
	}
	if (status == B_OK) {
		// fPendingLogin stays set while TryLogin() runs: it skips the walk
		// check and takes a first password from "new password".
		TryLogin(pending);
	} else {
		SignInMessageWiper wiper(pending);
		BMessage reply(kLoginBad);
		reply.AddInt32("error", status);
		BString text(B_TRANSLATE("Could not prepare your files: %error%"));
		text.ReplaceFirst("%error%", strerror(status));
		reply.AddString("text", text.String());
		pending->SendReply(&reply);
	}
	fPendingLogin = NULL;
	delete pending;
}
// SPDX-SnippetEnd


status_t
LoginApp::_WaitGoneFor(const char* signature, uid_t uid)
{
	auto findTeam = [signature, uid]() -> team_id {
		BList teams;
		be_roster->GetAppList(signature, &teams);
		for (int32 i = 0; i < teams.CountItems(); i++) {
			team_id team = (team_id)(addr_t)teams.ItemAt(i);
			team_info info;
			if (get_team_info(team, &info) == B_OK && info.uid == uid)
				return team;
		}
		return -1;
	};

	team_id team = findTeam();
	if (team < 0)
		return B_OK;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the key store wipes its keys and its master key before it is
	// asked to quit. A keystore_server that does not quit in time is
	// stopped with kill_team() below, and then its destructor never runs.
	// Best effort: a keystore_server whose looper is stuck cannot answer
	// this either, and the wait is short.
	if (strcmp(signature, "application/x-vnd.Haiku-keystore_server") == 0) {
		BMessage lockRequest(BPrivate::kMsgR5KeyStoreLock);
		BMessage lockReply;
		status_t lockStatus = r5_admin_send(BMessenger(NULL, team),
			&lockRequest, &lockReply, 2000000LL);
		if (lockStatus != B_OK) {
			r5_session_log("keystore_server team %d (uid %d) not locked "
				"before quit: %s", (int)team, (int)uid, strerror(lockStatus));
		}
	}
// SPDX-SnippetEnd

	BMessenger(NULL, team).SendMessage(B_QUIT_REQUESTED);

	const bigtime_t deadline = system_time() + 3000000LL;
	while ((team = findTeam()) >= 0 && system_time() < deadline)
		snooze(100000);
	if (team >= 0) {
		r5_session_log("killing %s team %d (uid %d)", signature, (int)team,
			(int)uid);
		kill_team(team);
		const bigtime_t killDeadline = system_time() + 1000000LL;
		while (findTeam() >= 0 && system_time() < killDeadline)
			snooze(100000);
	}
	if (findTeam() >= 0) {
		r5_session_log("still running %s (uid %d)", signature, (int)uid);
		return B_BUSY;
	}
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
status_t
LoginApp::_AppServerCreateDesktop(uid_t uid, bool activate)
{
	BMessenger appServer("application/x-vnd.Haiku-app_server");
	if (!appServer.IsValid())
		return B_ERROR;
	BMessage req(AS_R5_CREATE_DESKTOP);
	req.AddInt32("user", (int32)uid);
	req.AddBool("activate", activate);
	BMessage reply;
	status_t st = r5_admin_send(appServer, &req, &reply, 10000000LL);
	if (st == B_TIMED_OUT || st == B_WOULD_BLOCK) {
		// app_server is still creating it: its answer, not the clock, says
		// whether the desktop is there (wait_for_created_desktop()).
		syslog(LOG_INFO, "Login: creating desktop %d takes longer than "
			"10 s, waiting for app_server", (int)uid);
		st = wait_for_created_desktop(uid);
		if (st == B_OK && activate)
			st = _AppServerActivateDesktop(uid);
		return st;
	}
	if (st != B_OK)
		return st;
	return (status_t)reply.what;
}


status_t
LoginApp::_AppServerActivateDesktop(uid_t uid)
{
	// Audit P1: Login shows a person's desktop, so the secure screen of the
	// team monitor is over.
	if (uid != 0)
		fTeamMonitorOpen = false;
	BMessenger appServer("application/x-vnd.Haiku-app_server");
	if (!appServer.IsValid())
		return B_ERROR;
	BMessage req(AS_R5_ACTIVATE_DESKTOP);
	req.AddInt32("user", (int32)uid);
	BMessage reply;
	status_t st = r5_admin_send(appServer, &req, &reply, 10000000LL);
	if (st == B_TIMED_OUT || st == B_WOULD_BLOCK) {
		// app_server is still switching: its answer, not the clock, says
		// whether the desktop is shown (wait_for_shown_desktop()).
		syslog(LOG_INFO, "Login: switch to desktop %d takes longer than "
			"10 s, waiting for app_server", (int)uid);
		return wait_for_shown_desktop(uid);
	}
	if (st != B_OK)
		return st;
	return (status_t)reply.what;
}


status_t
LoginApp::_AppServerDestroyDesktop(uid_t uid)
{
	BMessenger appServer("application/x-vnd.Haiku-app_server");
	if (!appServer.IsValid())
		return B_ERROR;
	BMessage req(AS_R5_DESTROY_DESKTOP);
	req.AddInt32("user", (int32)uid);
	BMessage reply;
	status_t st = r5_admin_send(appServer, &req, &reply, 10000000LL);
	if (st != B_OK)
		return st;
	return (status_t)reply.what;
}


void
LoginApp::_SetActiveAudioUid(uid_t uid, uid_t keymapUid)
{
	// Called at every change of who is on screen; the input agent follows
	// the same person as the sound. The keymap is the same person's too;
	// on the lock (uid 0) the caller passes the locked person, so they type
	// their password with their own layout, and everywhere else uid 0 is
	// Sign in's own keymap (review C follow-up).
	fInputUid = uid;
	fInputKeymapUid = uid != 0 ? uid : keymapUid;
	set_input_method_uid(fInputUid, fInputKeymapUid);
	_SendAudioUid();
}


void
LoginApp::_SendAudioUid()
{
	// Not running yet: it asks when it is ready (MediaAddonServer::
	// ReadyToRun()), so the person on screen is never refused their own
	// sound because the server started after Sign in.
	BMessenger mediaAddon("application/x-vnd.Be.addon-host");
	if (!mediaAddon.IsValid())
		return;
	BMessage req(kMsgSetActiveAudioUid);
	req.AddInt32("uid", (int32)fInputUid);
	BMessage reply;
	r5_admin_send(mediaAddon, &req, &reply, 2000000LL);
}


//! Tells input_server everything it must know from Login: whether the
//! administrator prompt guards the pointer, and who is on screen.
void
LoginApp::_SendInputState()
{
	set_pointer_guard(fElevationWindow != NULL);
	set_input_method_uid(fInputUid, fInputKeymapUid);
}


void
LoginApp::_NotifySessionVisible(uid_t uid, bool visible)
{
	if (uid < kMinPersonUid)
		return;
	static const char* const kSignatures[] = {
		"application/x-vnd.Haiku-notification_server",
		"application/x-vnd.R5OS-airplay"
	};
	for (size_t s = 0; s < B_COUNT_OF(kSignatures); s++) {
		BList teams;
		be_roster->GetAppList(kSignatures[s], &teams);
		for (int32 i = 0; i < teams.CountItems(); i++) {
			team_id team = (team_id)(addr_t)teams.ItemAt(i);
			team_info info;
			if (get_team_info(team, &info) != B_OK || info.uid != uid)
				continue;
			BMessage req('r5sv');
			req.AddBool("visible", visible);
			BMessage reply;
			r5_admin_send(BMessenger(NULL, team), &req, &reply, 2000000LL);
			break;
		}
	}
}


int32
LoginApp::_CountUserApps(uid_t uid) const
{
	if (uid < kMinPersonUid)
		return 0;
	int32 count = 0;
	BList teams;
	be_roster->GetAppList(&teams);
	team_id self = Team();
	for (int32 i = 0; i < teams.CountItems(); i++) {
		team_id team = (team_id)(addr_t)teams.ItemAt(i);
		team_info tInfo;
		if (get_team_info(team, &tInfo) != B_OK || tInfo.uid != uid)
			continue;
		app_info info;
		if (be_roster->GetRunningAppInfo(team, &info) != B_OK)
			continue;
		if (keep_team(info, self))
			continue;
		if (strcmp(info.signature, "application/x-vnd.Haiku-keystore_server")
				== 0) {
			continue;
		}
		count++;
	}
	return count;
}


void
LoginApp::_FillOtherSessions(uid_t excludeUid, BMessage& reply) const
{
	BStringList names;
	list_signed_in_sessions(names);
	for (int32 i = 0; i < names.CountStrings(); i++) {
		const char* login = names.StringAt(i).String();
		struct passwd* pwd = getpwnam(login);
		if (pwd == NULL || pwd->pw_uid < kMinPersonUid)
			continue;
		if (excludeUid >= kMinPersonUid && pwd->pw_uid == excludeUid)
			continue;
		BString display(login);
		if (is_guest_account(login))
			display = B_TRANSLATE("Guest");
		else if (pwd->pw_gecos != NULL && pwd->pw_gecos[0] != '\0')
			display = pwd->pw_gecos;
		reply.AddString("login", login);
		reply.AddString("display", display);
		reply.AddInt32("uid", (int32)pwd->pw_uid);
		reply.AddInt32("apps", _CountUserApps(pwd->pw_uid));
	}
}


bool
LoginApp::_ConfirmShutdownIfOthers(bool reboot, uid_t requesterUid)
{
	BMessage others;
	_FillOtherSessions(requesterUid, others);
	int32 count = 0;
	type_code tc;
	if (others.GetInfo("login", &tc, &count) != B_OK || count == 0)
		return true;

	// Use the shared libr5ui modal warning. From Sign in or Lock screen,
	// requireUnlock is true so an administrator must unlock first.
	r5_show_shutdown_warning(reboot, others, be_app_messenger,
		reboot ? kRebootAction : kHaltAction, true);
	return false;
}


void
LoginApp::_PerformShutdown(bool reboot, bool confirm, uid_t requesterUid)
{
	uid_t shownUid = (uid_t)atomic_get(&fActiveUid);
	bool keepShownDesktop = (requesterUid >= kMinPersonUid
		&& requesterUid == shownUid);

	// Stop only hidden sessions beforehand (they were warned and cannot see
	// "Save changes?" alerts). Keep the shown person's desktop on screen so
	// the registrar's normal quit lets them save or cancel!
	bool hadGuest = false;
	bool guestStopped = false;
	BStringList sessions;
	list_signed_in_sessions(sessions);
	for (int32 i = 0; i < sessions.CountStrings(); i++) {
		const char* loginName = sessions.StringAt(i).String();
		bool isGuest = is_guest_account(loginName);
		if (isGuest)
			hadGuest = true;
		struct passwd* pwd = getpwnam(loginName);
		if (pwd == NULL || pwd->pw_uid < kMinPersonUid)
			continue;
		if (keepShownDesktop && pwd->pw_uid == requesterUid && !isGuest)
			continue;
		_QuitUserAppsFor(pwd->pw_uid);
		release_shares_of_uid(pwd->pw_uid);
		stop_teams_of_uid(pwd->pw_uid);
		if (pwd->pw_uid == shownUid) {
			_NotifySessionVisible(shownUid, false);
			_SetActiveAudioUid(0);
			status_t actStatus = _AppServerActivateDesktop(0);
			if (actStatus == B_OK) {
				atomic_set(&fActiveUid, 0);
				clear_desktop_session();
				_AppServerDestroyDesktop(pwd->pw_uid);
			} else {
				r5_session_log("shutdown: activate desktop 0 failed: %s",
					strerror(actStatus));
			}
			keepShownDesktop = false;
		} else {
			_AppServerDestroyDesktop(pwd->pw_uid);
		}
		remove_signed_in_session(loginName);
		if (isGuest)
			guestStopped = true;
	}

	if (!keepShownDesktop && (uid_t)atomic_get(&fActiveUid) >= kMinPersonUid) {
		uid_t cur = (uid_t)atomic_get(&fActiveUid);
		_NotifySessionVisible(cur, false);
		_SetActiveAudioUid(0);
		status_t actStatus = _AppServerActivateDesktop(0);
		if (actStatus == B_OK) {
			atomic_set(&fActiveUid, 0);
			clear_desktop_session();
		} else {
			r5_session_log("shutdown: activate desktop 0 failed: %s",
				strerror(actStatus));
		}
	}

	// Wipe guest home AFTER guest's teams have stopped so they cannot write
	// settings back during quit.
	if (hadGuest && guestStopped) {
		r5_session_log("shutdown: wipe guest home");
		wipe_guest_home();
	}

	BRoster roster;
	BRoster::Private rosterPrivate(roster);
	status_t error = rosterPrivate.ShutDown(reboot, confirm, false);
	if (error < B_OK) {
		BString msg(B_TRANSLATE("Could not shut down: %error%"));
		msg.ReplaceFirst("%error%", strerror(error));
		BAlert* alert = new BAlert(B_TRANSLATE("Error"),
			msg.String(), B_TRANSLATE("OK"));
		alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
		alert->Go();
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// #pragma mark - the administrator prompt (2 Dec 2026)


static void
finish_elevation(elevation_entry* entry, status_t result)
{
	entry->result = result;
	entry->finished = system_time();
}


static bool
team_app_path(team_id team, BString& path)
{
	image_info info;
	int32 cookie = 0;
	while (get_next_image_info(team, &cookie, &info) == B_OK) {
		if (info.type == B_APP_IMAGE) {
			path = info.name;
			return true;
		}
	}
	return false;
}


// True when every one of 64 pixels spread over a 32-bit picture of the
// main screen is black (stick 58: a black prompt background).
static bool
picture_looks_black(const BBitmap* picture)
{
	color_space space = picture->ColorSpace();
	const uint8* bits = (const uint8*)picture->Bits();
	int32 width = picture->Bounds().IntegerWidth() + 1;
	int32 height = picture->Bounds().IntegerHeight() + 1;
	if (bits == NULL || width <= 0 || height <= 0
		|| (space != B_RGB32 && space != B_RGBA32)) {
		return false;
	}
	for (int32 y = 0; y < 8; y++) {
		for (int32 x = 0; x < 8; x++) {
			const uint8* pixel = bits
				+ (int64)(height * (2 * y + 1) / 16) * picture->BytesPerRow()
				+ (width * (2 * x + 1) / 16) * 4;
			if ((pixel[0] | pixel[1] | pixel[2]) != 0)
				return false;
		}
	}
	return true;
}


// The picture behind the administrator prompt is small: at most this size,
// stretched with filtering when it is drawn (#5033). A full-size picture of
// a 4K screen is 33 MB and failed with "Out of memory".
static const int32 kPictureMaxWidth = 1280;
static const int32 kPictureMaxHeight = 1024;
// With the GPU effects on the picture is also soft: at least one eighth of
// the screen, as before.
static const int32 kPictureSoftFactor = 8;
// The screen is read this many rows at a time into one reused bitmap.
static const int32 kStripRows = 64;
// How dark the picture is made (0 keeps it, 255 is black).
static const uint32 kPictureDim = 120;


// Reads the shown main screen in strips with BScreen::ReadBitmap()
// (AS_READ_BITMAP copies the asked rectangle to the bitmap's top left) and
// shrinks and dims each strip at once, so no bitmap of the whole screen is
// made. Every factor by factor block becomes the average of its pixels; the
// blocks at the right and bottom edge may be smaller.
static status_t
read_screen_picture(BBitmap** _picture)
{
	*_picture = NULL;
	BScreen screen;
	BRect frame = screen.Frame();
	int32 width = frame.IntegerWidth() + 1;
	int32 height = frame.IntegerHeight() + 1;
	if (!screen.IsValid() || width <= 0 || height <= 0)
		return B_ERROR;

	int32 factor = max_c((width + kPictureMaxWidth - 1) / kPictureMaxWidth,
		(height + kPictureMaxHeight - 1) / kPictureMaxHeight);
	if (BAppearanceKit::window_effects_active())
		factor = max_c(factor, kPictureSoftFactor);
	factor = max_c(factor, 1);
	int32 smallWidth = (width + factor - 1) / factor;
	int32 smallHeight = (height + factor - 1) / factor;

	BBitmap strip(BRect(0, 0, width - 1, kStripRows - 1), B_RGB32);
	status_t status = strip.InitCheck();
	if (status != B_OK)
		return status;
	BBitmap* picture = new(std::nothrow) BBitmap(
		BRect(0, 0, smallWidth - 1, smallHeight - 1), B_RGB32);
	uint32* sums = new(std::nothrow) uint32[smallWidth * 3];
	if (picture == NULL || picture->InitCheck() != B_OK || sums == NULL) {
		delete picture;
		delete[] sums;
		return B_NO_MEMORY;
	}
	memset(sums, 0, smallWidth * 3 * sizeof(uint32));

	// Four bytes a pixel, the three colour bytes treated alike, so the
	// byte order does not matter.
	const uint32 keep = 255 - kPictureDim;
	const uint8* in = (const uint8*)strip.Bits();
	int32 inRow = strip.BytesPerRow();
	uint8* out = (uint8*)picture->Bits();
	int32 outRow = picture->BytesPerRow();
	for (int32 top = 0; top < height && status == B_OK; top += kStripRows) {
		int32 rows = min_c(kStripRows, height - top);
		BRect part(frame.left, frame.top + top, frame.right,
			frame.top + top + rows - 1);
		status = screen.ReadBitmap(&strip, false, &part);
		if (status != B_OK)
			break;
		for (int32 r = 0; r < rows; r++) {
			int32 y = top + r;
			const uint8* pixel = in + r * inRow;
			for (int32 x = 0; x < width; x++, pixel += 4) {
				uint32* sum = sums + (x / factor) * 3;
				sum[0] += pixel[0];
				sum[1] += pixel[1];
				sum[2] += pixel[2];
			}
			if ((y + 1) % factor != 0 && y + 1 != height)
				continue;
			// The last row of a row of blocks: write it out.
			int32 sy = y / factor;
			int32 blockRows = y - sy * factor + 1;
			uint8* target = out + sy * outRow;
			for (int32 sx = 0; sx < smallWidth; sx++) {
				int32 blockColumns = min_c(factor, width - sx * factor);
				uint32 count = (uint32)(blockColumns * blockRows);
				uint32* sum = sums + sx * 3;
				for (int32 c = 0; c < 3; c++)
					target[sx * 4 + c] = (uint8)(sum[c] / count * keep / 255);
				target[sx * 4 + 3] = 255;
			}
			memset(sums, 0, smallWidth * 3 * sizeof(uint32));
		}
	}
	delete[] sums;
	if (status != B_OK) {
		delete picture;
		return status;
	}
	*_picture = picture;
	return B_OK;
}


// A verified publisher: the program is a file of an installed system
// package (packagefs under /boot/system), not a file copied somewhere.
// The publisher is the vendor written in that package.
// Issue #5086: R5's own packages keep the vendor of the Haiku tree they are
// built from ("Haiku Project"), because libsolv refuses an update to a
// package of another vendor. A package made by R5's own build (packager
// "The Haiku build system", or one of R5's package scripts) shows R5 as
// its publisher. A package from HaikuPorts or another repository shows its
// own vendor.
static const char* const kR5Publisher = "R5 Operating System";


static bool
is_r5_package(const BPackageKit::BPackageInfo& info)
{
	return info.Packager() == "The Haiku build system"
		|| info.Vendor() == "R5OS" || info.Vendor() == kR5Publisher;
}


// Accounts and privilege audit P20 (9 Dec 2026): an interpreter runs what
// it is given. Its package says nothing about the script, so the prompt
// must not call it a verified publisher (with Yes as the default button).
static bool
is_interpreter(const char* path)
{
	const char* leaf = strrchr(path, '/');
	leaf = leaf != NULL ? leaf + 1 : path;
	static const char* const kInterpreters[] = {
		"sh", "bash", "zsh", "dash", "ksh", "csh", "tcsh", "fish", "env",
		"python", "perl", "ruby", "lua", "luajit", "node", "php", "tclsh",
		"wish", "awk", "gawk", "mawk", "busybox", "jam", "make"
	};
	for (size_t i = 0; i < sizeof(kInterpreters) / sizeof(kInterpreters[0]);
			i++) {
		size_t length = strlen(kInterpreters[i]);
		if (strncmp(leaf, kInterpreters[i], length) != 0)
			continue;
		// "python3", "python3.12", "perl5.36": the name and a version.
		const char* rest = leaf + length;
		while (*rest != '\0' && (isdigit((unsigned char)*rest) || *rest == '.'))
			rest++;
		if (*rest == '\0')
			return true;
	}
	return false;
}


static bool
program_origin(const char* path, BString& package, BString& publisher)
{
	if (strncmp(path, "/boot/system/", 13) != 0
		|| strncmp(path, "/boot/system/non-packaged/", 26) == 0) {
		return false;
	}
	if (is_interpreter(path))
		return false;
	fs_info fs;
	if (fs_stat_dev(dev_for_path(path), &fs) != 0
		|| strcmp(fs.fsh_name, "packagefs") != 0) {
		return false;
	}
	// SYS:PACKAGE is the name and version, SYS:PACKAGE_FILE the file in
	// the packages folder (packagefs AutoPackageAttributes).
	BNode node(path);
	BString packageFile;
	if (node.ReadAttrString("SYS:PACKAGE_FILE", &packageFile) != B_OK
		|| packageFile.Length() == 0 || packageFile.FindFirst('/') >= 0) {
		return false;
	}
	package = packageFile;
	BString packagePath("/boot/system/packages/");
	packagePath << packageFile;
	BPackageKit::BPackageInfo info;
	if (info.ReadFromPackageFile(packagePath.String()) == B_OK) {
		package.SetToFormat("%s %s", info.Name().String(),
			info.Version().ToString().String());
		publisher = is_r5_package(info) ? BString(kR5Publisher)
			: info.Vendor();
	}
	if (publisher.Length() == 0)
		publisher = package;
	return true;
}


// On the admin port thread, under the looper's lock.
void
LoginApp::_ElevationRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	if (sender.uid == 0 || admin_team_has_grant(sender.team)) {
		reply->AddInt32("error", B_OK);
		return;
	}
	struct passwd* pwd = getpwuid(sender.uid);
	if (pwd == NULL || pwd->pw_name == NULL || sender.uid < kMinPersonUid
		|| r5_admin_is_system_guest(sender.uid)
		|| is_guest_account(pwd->pw_name)) {
		reply->AddInt32("error", B_NOT_ALLOWED);
		return;
	}
	// Only a program of the person whose desktop is shown asks; never one
	// running behind another person's desktop or the lock screen.
	uid_t shownUid = (uid_t)atomic_get(&fActiveUid);
	if (sender.uid != shownUid || atomic_get(&fLocked) != 0) {
		reply->AddInt32("error", B_NOT_ALLOWED);
		return;
	}

	int32 open = 0;
	for (int32 i = 0; i < fElevations.CountItems(); i++) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		if (entry->result != B_WOULD_BLOCK)
			continue;
		if (entry->team == sender.team) {
			// One question per program.
			reply->AddInt32("error", B_WOULD_BLOCK);
			reply->AddInt32("ticket", entry->ticket);
			return;
		}
		open++;
	}
	if (open >= kMaxElevations) {
		reply->AddInt32("error", B_BUSY);
		return;
	}

	elevation_entry* entry = new(std::nothrow) elevation_entry;
	if (entry == NULL || !fElevations.AddItem(entry)) {
		delete entry;
		reply->AddInt32("error", B_NO_MEMORY);
		return;
	}
	entry->ticket = fNextTicket;
	fNextTicket = fNextTicket >= 0x7fffff00 ? 1 : fNextTicket + 1;
	entry->team = sender.team;
	entry->uid = sender.uid;
	entry->reason = request->GetString("reason", "");
	entry->reason.Truncate(kMaxReasonLength);
	entry->result = B_WOULD_BLOCK;
	entry->finished = 0;
	entry->administrator = is_admin_user(pwd)
		&& !is_disabled_user(pwd->pw_name);

	reply->AddInt32("error", B_WOULD_BLOCK);
	reply->AddInt32("ticket", entry->ticket);

	BMessage* show = login_local_message(kElevationShow);
	PostMessage(show);
	delete show;
}


// On the admin port thread, under the looper's lock. Only the team that
// asked gets the answer.
void
LoginApp::_ElevationStatus(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	int32 ticket = request->GetInt32("ticket", -1);
	for (int32 i = 0; i < fElevations.CountItems(); i++) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		if (entry->ticket != ticket || entry->team != sender.team)
			continue;
		reply->AddInt32("error", entry->result);
		if (entry->result != B_WOULD_BLOCK) {
			fElevations.RemoveItem(i);
			delete entry;
		}
		return;
	}
	reply->AddInt32("error", admin_team_has_grant(sender.team)
		? B_OK : B_BAD_VALUE);
}


void
LoginApp::_ShowNextElevation()
{
	if (fElevationWindow != NULL)
		return;

	elevation_entry* next = NULL;
	for (int32 i = 0; i < fElevations.CountItems() && next == NULL; i++) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		if (entry->result != B_WOULD_BLOCK)
			continue;
		team_info teamInfo;
		if (get_team_info(entry->team, &teamInfo) != B_OK
			|| teamInfo.uid != entry->uid) {
			finish_elevation(entry, B_CANCELED);
			continue;
		}
		if (entry->uid != (uid_t)atomic_get(&fActiveUid)
			|| atomic_get(&fLocked) != 0) {
			finish_elevation(entry, B_NOT_ALLOWED);
			continue;
		}
		next = entry;
	}
	if (next == NULL)
		return;

	BString path;
	team_app_path(next->team, path);
	BString package;
	BString publisher;
	bool verified = path.Length() > 0
		&& program_origin(path.String(), package, publisher);

	BMessage info;
	info.AddInt32("ticket", next->ticket);
	info.AddString("program", path.Length() > 0
		? BPath(path.String()).Leaf() : "");
	info.AddString("path", path);
	info.AddString("reason", next->reason);
	info.AddString("package", package);
	info.AddString("publisher", publisher);
	info.AddBool("verified", verified);
	info.AddBool("administrator", next->administrator);
	if (!next->administrator) {
		setpwent();
		while (struct passwd* pwd = getpwent()) {
			if (pwd->pw_name == NULL || !is_listed_account(pwd)
				|| !is_admin_user(pwd) || is_disabled_user(pwd->pw_name)
				|| is_guest_account(pwd->pw_name)) {
				continue;
			}
			info.AddString("admin login", pwd->pw_name);
			info.AddString("admin name",
				pwd->pw_gecos != NULL && pwd->pw_gecos[0] != '\0'
					? pwd->pw_gecos : pwd->pw_name);
		}
		endpwent();
	}

	// The picture of the desktop, before Sign in's own screen is shown:
	// small, dimmed, and soft with the GPU effects (read_screen_picture()).
	BBitmap* picture = NULL;
	status_t pictureStatus = read_screen_picture(&picture);
	if (pictureStatus != B_OK) {
		syslog(LOG_NOTICE, "Login: administrator prompt: no picture of the "
			"screen (%s)", strerror(pictureStatus));
	} else if (picture_looks_black(picture)) {
		syslog(LOG_NOTICE, "Login: administrator prompt: the picture of the "
			"screen is black");
	}

	status_t status = _AppServerActivateDesktop(0);
	if (status != B_OK) {
		syslog(LOG_ERR, "Login: administrator prompt: desktop 0: %s",
			strerror(status));
		delete picture;
		finish_elevation(next, B_ERROR);
		return;
	}

	syslog(LOG_NOTICE, "Login: %s (team %d, uid %d) asks to change the "
		"computer", path.String(), (int)next->team, (int)next->uid);
	r5_session_log("administrator prompt: %s", path.String());
	fShownTicket = next->ticket;
	fShownSince = system_time();
	set_pointer_guard(true);
	fElevationWindow = new ElevationWindow(info, picture);
	fElevationWindow->Show();
}


void
LoginApp::_ElevationAnswer(BMessage* message)
{
	// Issue #5043: the password is wiped on every path, also when the
	// answer is late or refused, not only after the check below.
	SignInMessageWiper wiper(message);
	int32 ticket = message->GetInt32("ticket", -1);
	if (fElevationWindow == NULL || ticket != fShownTicket)
		return;

	elevation_entry* entry = NULL;
	for (int32 i = 0; i < fElevations.CountItems(); i++) {
		elevation_entry* item = (elevation_entry*)fElevations.ItemAt(i);
		if (item->ticket == ticket)
			entry = item;
	}
	if (entry == NULL || !message->GetBool("allowed", false)) {
		_CloseElevation(B_CANCELED, true);
		return;
	}

	if (!entry->administrator) {
		// A standard account: an administrator's name and password. The
		// password is never logged.
		// A copy: WipeMessageField() removes a field, which may move the
		// data that GetString() points into (independent review of #5000).
		BString name(message->GetString("name", ""));
		BString error;
		status_t status = admin_check_password(name.String(),
			message->GetString("password", ""), error);
		// Wiped where the message keeps it; RemoveName() alone does not.
		BSecurityKit::BSecureBuffer::WipeMessageField(*message, "password");
		if (status != B_OK) {
			syslog(LOG_NOTICE, "Login: administrator prompt: %s not accepted",
				name.String());
			BMessage* bad = login_local_message(kLoginBad);
			bad->AddString("text", error);
			BMessenger(fElevationWindow).SendMessage(bad);
			delete bad;
			return;
		}
	}

	team_info teamInfo;
	if (get_team_info(entry->team, &teamInfo) != B_OK
		|| teamInfo.uid != entry->uid) {
		_CloseElevation(B_CANCELED, true);
		return;
	}
	admin_grant_team(entry->team);
	_CloseElevation(B_OK, true);
}


void
LoginApp::_ElevationTick()
{
	if (fElevationWindow != NULL) {
		elevation_entry* shown = NULL;
		for (int32 i = 0; i < fElevations.CountItems(); i++) {
			elevation_entry* item = (elevation_entry*)fElevations.ItemAt(i);
			if (item->ticket == fShownTicket)
				shown = item;
		}
		team_info teamInfo;
		if (shown == NULL || get_team_info(shown->team, &teamInfo) != B_OK)
			_CloseElevation(B_CANCELED, true);
		else if (system_time() - fShownSince > kElevationTimeout)
			_CloseElevation(B_TIMED_OUT, true);
	}

	bigtime_t now = system_time();
	for (int32 i = fElevations.CountItems() - 1; i >= 0; i--) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		team_info teamInfo;
		if (entry->result == B_WOULD_BLOCK && entry->ticket != fShownTicket
			&& get_team_info(entry->team, &teamInfo) != B_OK) {
			finish_elevation(entry, B_CANCELED);
		}
		if (entry->result != B_WOULD_BLOCK
			&& now - entry->finished > kElevationKeep) {
			fElevations.RemoveItem(i);
			delete entry;
		}
	}

	// A Yes ends with the program.
	admin_forget_ended_grants();
}


void
LoginApp::_CloseElevation(status_t result, bool switchBack)
{
	for (int32 i = 0; i < fElevations.CountItems(); i++) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		if (entry->ticket == fShownTicket && entry->result == B_WOULD_BLOCK)
			finish_elevation(entry, result);
	}
	ElevationWindow* window = fElevationWindow;
	fElevationWindow = NULL;
	fShownTicket = -1;
	set_pointer_guard(false);
	if (window != NULL && window->Lock())
		window->Quit();

	syslog(LOG_NOTICE, "Login: administrator prompt: %s",
		result == B_OK ? "yes" : result == B_TIMED_OUT ? "no answer" : "no");
	r5_session_log("administrator prompt: %s",
		result == B_OK ? "yes" : result == B_TIMED_OUT ? "no answer" : "no");

	if (switchBack && atomic_get(&fLocked) == 0 && !fTeamMonitorOpen) {
		uid_t uid = (uid_t)atomic_get(&fActiveUid);
		if (uid >= kMinPersonUid)
			_AppServerActivateDesktop(uid);
	}

	BMessage* show = login_local_message(kElevationShow);
	PostMessage(show);
	delete show;
}


// Lock, switch user and log out end the questions (of "uid", or all for
// -1) as No. The caller switches the desktop itself.
void
LoginApp::_CancelElevations(uid_t uid)
{
	if (fElevationWindow != NULL) {
		bool mine = uid == (uid_t)-1;
		for (int32 i = 0; i < fElevations.CountItems() && !mine; i++) {
			elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
			mine = entry->ticket == fShownTicket && entry->uid == uid;
		}
		if (mine)
			_CloseElevation(B_CANCELED, false);
	}
	for (int32 i = 0; i < fElevations.CountItems(); i++) {
		elevation_entry* entry = (elevation_entry*)fElevations.ItemAt(i);
		if (entry->result == B_WOULD_BLOCK
			&& (uid == (uid_t)-1 || entry->uid == uid)) {
			finish_elevation(entry, B_CANCELED);
		}
	}
}
// SPDX-SnippetEnd
