/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * update_service: the R5 update service (docs/design/X1-TEST-UPDATER.md).
 * A launch_daemon service that runs as uid 0. While a channel file is there
 * it fetches the channel's signed list at every interval, downloads the
 * packages that differ, installs them in one package_daemon transaction and
 * restarts. Before the restart it arms the boot counter (docs/BOOT-TRY.md),
 * so that the loader falls back to the state that runs now when the new
 * build does not reach Sign in; a start that does is confirmed at once. In
 * the test channel it also sends the logs of every start to the channel's
 * server, tried again until they arrive. Requests come only
 * through its admin port (<R5Update.h>).
 */


#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <time.h>
#include <unistd.h>

#include <Autolock.h>
#include <DataIO.h>
#include <File.h>
#include <Locker.h>
#include <Message.h>
#include <Roster.h>
#include <Server.h>
#include <StringList.h>

#include <R5Admin.h>
#include <R5Update.h>

#include <RosterPrivate.h>
#include <r5_os_version.h>

#include "Channel.h"
#include "Install.h"
#include "Loader.h"
#include "LogUpload.h"
#include "Recovery.h"


static const char* const kSettingsDirectory = "/boot/system/settings/r5-update";
static const char* const kStateFile = "/boot/system/settings/r5-update/state";
static const bigtime_t kNoChannelInterval = 60000000;
static const int32 kConfirmTries = 3;
static const bigtime_t kConfirmRetryDelay = 2000000;
static const size_t kMaxStateSize = 64 * 1024;
static const bigtime_t kShutdownPollInterval = 2000000;


namespace {


/*!	What the service keeps between starts. */
struct UpdateState {
	UpdateState()
		:
		build(0),
		pending(false),
		runningBuild(0),
		fallbackBuild(0),
		nextBuild(0)
	{
	}

	status_t Load()
	{
		BFile file(kStateFile, B_READ_ONLY);
		if (file.InitCheck() != B_OK)
			return file.InitCheck();
		struct stat st;
		if (file.GetStat(&st) != B_OK || st.st_uid != 0
			|| (st.st_mode & (S_IWGRP | S_IWOTH)) != 0
			|| st.st_size > (off_t)kMaxStateSize) {
			return B_NOT_ALLOWED;
		}
		BMessage archive;
		status_t status = archive.Unflatten(&file);
		if (status != B_OK)
			return status;
		buildId = archive.GetString("build id", "");
		build = archive.GetInt32("build", 0);
		pending = archive.GetBool("pending", false);
		oldState = archive.GetString("old state", "");
		// Since 11 Dec 2026; a file from before has only the installed build,
		// which ran when no start was pending.
		runningBuildId = archive.GetString("running build id",
			pending ? "" : buildId.String());
		runningBuild = archive.GetInt32("running build", pending ? 0 : build);
		fallbackBuildId = archive.GetString("fallback build id", "");
		fallbackBuild = archive.GetInt32("fallback build", 0);
		// Since 13 Dec 2026; before, a confirmed new start ran the build
		// installed last.
		nextBuildId = archive.GetString("next build id", buildId.String());
		nextBuild = archive.GetInt32("next build", build);
		return B_OK;
	}

	status_t Save() const
	{
		BMessage archive('r5uS');
		archive.AddString("build id", buildId);
		archive.AddInt32("build", build);
		archive.AddBool("pending", pending);
		archive.AddString("old state", oldState);
		archive.AddString("running build id", runningBuildId);
		archive.AddInt32("running build", runningBuild);
		archive.AddString("fallback build id", fallbackBuildId);
		archive.AddInt32("fallback build", fallbackBuild);
		archive.AddString("next build id", nextBuildId);
		archive.AddInt32("next build", nextBuild);
		BMallocIO data;
		status_t status = archive.Flatten(&data);
		if (status != B_OK)
			return status;
		mkdir(kSettingsDirectory, 0755);
		return r5_admin_replace_file(kStateFile, data.Buffer(),
			data.BufferLength(), 0600, 0, 0);
	}

	BString		buildId;
	int32		build;
		// the build installed last; never installed again
	bool		pending;
		// installed, the restart has not reached Sign in yet
	BString		oldState;
	BString		runningBuildId;
	int32		runningBuild;
		// the build whose packages run (after a fall-back not the one
		// installed last); empty when not known
	BString		fallbackBuildId;
	int32		fallbackBuild;
		// the build that ran when the last one was installed: the one the
		// loader falls back to
	BString		nextBuildId;
	int32		nextBuild;
		// what runs when the pending start is confirmed in the newest
		// state: the build installed last, or none after "Go back to
		// before <date>" (13 Dec 2026)
};


BString
boot_try_text(status_t status, const r5_boot_try_info& info)
{
	BString text;
	if (status == B_OK) {
		if (info.mode == R5_UPDATE_BOOT_FELL_BACK) {
			text.SetToFormat("fell back to %s, %" B_PRId32 " failed start(s)",
				info.fallback_state, info.failed_starts);
		} else {
			text.SetToFormat("trying the newest state, %" B_PRId32
				" start(s) left, fall back to %s", info.tries_left,
				info.fallback_state);
		}
	} else if (status == B_ENTRY_NOT_FOUND)
		text = "none";
	else
		text.SetToFormat("unknown (%s)", strerror(status));
	return text;
}


}	// namespace


class UpdateService : public BServer {
public:
								UpdateService(status_t* error);
	virtual						~UpdateService();

			status_t			Init();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
	static	void				_AdminRequest(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply, void* cookie);
			void				_HandleAdmin(BMessage* request,
									const r5_admin_sender& sender,
									BMessage* reply);

	static	status_t			_WorkerEntry(void* data);
			void				_Worker();
			void				_Check(const ChannelSettings& settings);
			void				_Started(const ChannelSettings* settings);
			void				_SendLogs(const ChannelSettings& settings);
			void				_ConfirmStart(const ChannelSettings* settings);
			void				_GoBack(const BString& stateName);
			void				_RefreshRecovery();
			void				_ArmAndRestart(const BString& fallbackState);
			void				_DropInstallRequest();
			void				_SetReady(const ChannelList* list,
									const UpdatePlan* plan);

			void				_SetState(const char* state,
									const char* error = NULL);
			status_t			_SaveUpdateState(const UpdateState& state);

private:
			BLocker				fLock;
			port_id				fAdminPort;
			sem_id				fWakeSem;
			thread_id			fWorker;
			volatile bool		fQuitting;
			bool				fStartedReported;
			bool				fStartedHandled;
			bool				fLogsPending;
				// test channel: the logs of this start are not sent yet
			bool				fNewestStarted;
			BString				fStartKind;
			BString				fRunningState;
			BString				fBootTryText;
			BString				fFailedBuildId;
				// its commit failed: not tried again until the channel
				// offers another build
			BString				fFailedError;
				// why, shown by the status while that build is held back

			UpdateState			fUpdateState;

			// Requests for the worker (13 Dec 2026), under fLock.
			bool				fInstallRequested;
			BString				fGoBackState;
			bool				fRecoveryRequested;

			// The status, under fLock.
			BString				fStatusState;
			BString				fStatusError;
			BString				fStatusChannel;
			bool				fStatusTest;
			bigtime_t			fStatusLastCheck;
			BString				fStatusLogKey;
			bool				fStatusConfirmed;
			BString				fReadyBuildId;
			int32				fReadyBuild;
			BMessage			fReadyPackages;
				// "package" and "package size", as the status sends them
			bool				fReadyWaits;
				// a build of a channel that is not the test channel, ready
				// for "Install and restart"
			BString				fRecoveryText;
			bigtime_t			fRecoveryTime;
};


UpdateService::UpdateService(status_t* error)
	:
	BServer(R5_UPDATE_SERVICE_SIGNATURE, false, error),
	fLock("update service"),
	fAdminPort(-1),
	fWakeSem(-1),
	fWorker(-1),
	fQuitting(false),
	fStartedReported(false),
	fStartedHandled(false),
	fLogsPending(false),
	fNewestStarted(false),
	fInstallRequested(false),
	fRecoveryRequested(false),
	fStatusState(R5_UPDATE_STATE_OFF),
	fStatusTest(false),
	fStatusLastCheck(0),
	fStatusConfirmed(false),
	fReadyBuild(0),
	fReadyWaits(false),
	fRecoveryTime(0)
{
}


UpdateService::~UpdateService()
{
	fQuitting = true;
	if (fAdminPort >= 0) {
		r5_admin_port_stop(fAdminPort);
		fAdminPort = -1;
	}
	if (fWakeSem >= 0) {
		delete_sem(fWakeSem);
		fWakeSem = -1;
	}
	if (fWorker >= 0) {
		status_t dummy;
		wait_for_thread(fWorker, &dummy);
	}
}


status_t
UpdateService::Init()
{
	status_t status = fUpdateState.Load();
	if (status != B_OK && status != B_ENTRY_NOT_FOUND) {
		syslog(LOG_ERR, "update_service: the state file cannot be used (%s); "
			"starting without it", strerror(status));
		fUpdateState = UpdateState();
	}

	fWakeSem = create_sem(0, "update service wake");
	if (fWakeSem < 0)
		return fWakeSem;

	status = r5_admin_port_start("update_service admin", _AdminRequest, this,
		&fAdminPort);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: no admin port: %s", strerror(status));
		return status;
	}

	fWorker = spawn_thread(_WorkerEntry, "update service worker",
		B_LOW_PRIORITY, this);
	if (fWorker < 0)
		return fWorker;
	resume_thread(fWorker);

	syslog(LOG_INFO, "update_service: ready (build id %s, installed last %s%s)",
		fUpdateState.runningBuildId.IsEmpty()
			? "none" : fUpdateState.runningBuildId.String(),
		fUpdateState.buildId.IsEmpty() ? "none" : fUpdateState.buildId.String(),
		fUpdateState.pending ? ", waiting for Sign in" : "");
	return B_OK;
}


void
UpdateService::MessageReceived(BMessage* message)
{
	if (r5_admin_port_reply(message, fAdminPort))
		return;
	BServer::MessageReceived(message);
}


bool
UpdateService::QuitRequested()
{
	fQuitting = true;
	if (fWakeSem >= 0)
		release_sem(fWakeSem);
	return true;
}


/*static*/ void
UpdateService::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	static_cast<UpdateService*>(cookie)->_HandleAdmin(request, sender, reply);
}


void
UpdateService::_HandleAdmin(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	switch (request->what) {
		case R5_UPDATE_CHECK_NOW:
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			release_sem(fWakeSem);
			reply->AddInt32("status", B_OK);
			return;

		case R5_UPDATE_GET_STATUS:
		{
			BAutolock _(fLock);
			reply->AddInt32("status", B_OK);
			reply->AddString("state", fStatusState);
			if (!fStatusChannel.IsEmpty())
				reply->AddString("channel", fStatusChannel);
			reply->AddBool("test", fStatusTest);
			reply->AddInt32("build", fUpdateState.build);
			reply->AddString("build id", fUpdateState.buildId);
			// Since 11 Dec 2026: the build whose packages run.
			reply->AddInt32("running build", fUpdateState.runningBuild);
			reply->AddString("running build id", fUpdateState.runningBuildId);
			if (!fStatusError.IsEmpty())
				reply->AddString("error", fStatusError);
			reply->AddInt64("last check", fStatusLastCheck);
			if (!fStatusLogKey.IsEmpty())
				reply->AddString("log key", fStatusLogKey);
			if (!fStartKind.IsEmpty())
				reply->AddString("start", fStartKind);
			if (!fRunningState.IsEmpty())
				reply->AddString("package state", fRunningState);
			reply->AddBool("confirmed", fStatusConfirmed);

			// Since 13 Dec 2026 (the Software update page).
			bool on = access(R5_UPDATE_CHANNEL_FILE, F_OK) == 0;
			bool off = access(R5_UPDATE_CHANNEL_OFF_FILE, F_OK) == 0;
			reply->AddString("channel file", on ? "on" : off ? "off" : "none");
			if (!on && off) {
				ChannelSettings offSettings;
				BString offError;
				if (load_channel_settings(R5_UPDATE_CHANNEL_OFF_FILE,
						offSettings, offError) == B_OK) {
					reply->AddBool("off test", offSettings.test);
					reply->AddString("off channel", offSettings.url);
				}
			}
			if (!fReadyBuildId.IsEmpty()) {
				reply->AddInt32("ready build", fReadyBuild);
				reply->AddString("ready build id", fReadyBuildId);
				const char* name;
				for (int32 i = 0; fReadyPackages.FindString("package", i,
						&name) == B_OK; i++) {
					reply->AddString("package", name);
					reply->AddInt64("package size",
						fReadyPackages.GetInt64("package size", i, 0));
				}
			}
			if (!fRecoveryText.IsEmpty())
				reply->AddString("recovery", fRecoveryText);
			reply->AddInt64("recovery time", fRecoveryTime);
			return;
		}

		case R5_UPDATE_GET_HISTORY:
		{
			BString error;
			status_t status = get_history(*reply, error);
			reply->AddInt32("status", status);
			if (status != B_OK)
				reply->AddString("error", error);
			return;
		}

		case R5_UPDATE_INSTALL:
		{
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			BAutolock _(fLock);
			if (!fReadyWaits || fReadyBuildId.IsEmpty()) {
				reply->AddInt32("status", B_ENTRY_NOT_FOUND);
				return;
			}
			fInstallRequested = true;
			release_sem(fWakeSem);
			reply->AddInt32("status", B_OK);
			return;
		}

		case R5_UPDATE_GO_BACK:
		{
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			BString state = request->GetString("state", "");
			BString path("/boot/system/packages/administrative/");
			path << state;
			struct stat st;
			if (state.FindFirst("state_") != 0 || state.FindFirst('/') >= 0
				|| stat(path.String(), &st) != 0 || !S_ISDIR(st.st_mode)) {
				reply->AddInt32("status", B_BAD_VALUE);
				return;
			}
			BAutolock _(fLock);
			fGoBackState = state;
			release_sem(fWakeSem);
			reply->AddInt32("status", B_OK);
			return;
		}

		case R5_UPDATE_SET_CHANNEL:
		{
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			bool on = request->GetBool("on", false);
			const char* from = on
				? R5_UPDATE_CHANNEL_OFF_FILE : R5_UPDATE_CHANNEL_FILE;
			const char* to = on
				? R5_UPDATE_CHANNEL_FILE : R5_UPDATE_CHANNEL_OFF_FILE;
			status_t status = B_OK;
			if (access(to, F_OK) == 0 && access(from, F_OK) != 0)
				status = B_OK;
					// already so
			else if (access(to, F_OK) == 0)
				status = B_FILE_EXISTS;
					// both there: which one is meant is not known
			else if (rename(from, to) != 0)
				status = errno == ENOENT ? B_ENTRY_NOT_FOUND : errno;
			if (status == B_OK) {
				syslog(LOG_INFO, "update_service: the channel is switched "
					"%s", on ? "on" : "off");
			}
			release_sem(fWakeSem);
			reply->AddInt32("status", status);
			return;
		}

		case R5_UPDATE_REFRESH_RECOVERY:
		{
			if (!r5_admin_sender_elevated(sender)) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			BAutolock _(fLock);
			fRecoveryRequested = true;
			release_sem(fWakeSem);
			reply->AddInt32("status", B_OK);
			return;
		}

		case R5_UPDATE_STARTED:
			// Login, when Sign in is on screen. Only uid 0: an account that
			// could send it would confirm a start that did not happen.
			if (sender.uid != 0) {
				reply->AddInt32("status", B_NOT_ALLOWED);
				return;
			}
			{
				BAutolock _(fLock);
				fStartedReported = true;
			}
			release_sem(fWakeSem);
			reply->AddInt32("status", B_OK);
			return;

		default:
			reply->AddInt32("status", B_BAD_VALUE);
			return;
	}
}


/*static*/ status_t
UpdateService::_WorkerEntry(void* data)
{
	static_cast<UpdateService*>(data)->_Worker();
	return B_OK;
}


void
UpdateService::_Worker()
{
	bigtime_t interval = kNoChannelInterval;
	while (!fQuitting) {
		acquire_sem_etc(fWakeSem, 1, B_RELATIVE_TIMEOUT, interval);
		if (fQuitting)
			break;

		ChannelSettings settings;
		BString error;
		status_t status;
		bool liveMedium = r5_is_live_medium();
		if (liveMedium) {
			// Try R5 on the install medium: nothing is installed there.
			// The installed system gets the same channel file.
			status = B_NOT_ALLOWED;
			error = "Updates are off while R5 runs from its install medium.";
		} else
			status = load_channel_settings(settings, error);
		bool haveChannel = status == B_OK;
		{
			BAutolock _(fLock);
			fStatusChannel = haveChannel ? settings.url : BString();
			fStatusTest = haveChannel && settings.test;
		}
		if (!haveChannel) {
			interval = kNoChannelInterval;
			if (status == B_ENTRY_NOT_FOUND)
				_SetState(R5_UPDATE_STATE_OFF);
			else if (liveMedium)
				_SetState(R5_UPDATE_STATE_OFF, error.String());
			else {
				syslog(LOG_ERR, "update_service: %s", error.String());
				_SetState(R5_UPDATE_STATE_OFF, error.String());
			}
		} else
			interval = settings.interval;

		bool started;
		{
			BAutolock _(fLock);
			started = fStartedReported && !fStartedHandled;
		}
		if (started)
			_Started(haveChannel ? &settings : NULL);

		if (fLogsPending && !fQuitting) {
			// Tried again at every interval: the network may come up long
			// after Sign in.
			if (haveChannel && settings.test)
				_SendLogs(settings);
			else {
				// The test channel is gone: nowhere to send them.
				fLogsPending = false;
			}
		}

		BString goBack;
		bool recovery;
		{
			BAutolock _(fLock);
			goBack = fGoBackState;
			fGoBackState.Truncate(0);
			recovery = fRecoveryRequested;
			fRecoveryRequested = false;
		}
		if (!goBack.IsEmpty() && !fQuitting) {
			// Restarts when it worked; nothing else this round.
			_GoBack(goBack);
			continue;
		}
		if (recovery && !fQuitting)
			_RefreshRecovery();

		if (haveChannel && !fQuitting)
			_Check(settings);
		else
			_SetReady(NULL, NULL);
	}
}


void
UpdateService::_SetState(const char* state, const char* error)
{
	BAutolock _(fLock);
	fStatusState = state;
	if (error != NULL)
		fStatusError = error;
	else if (strcmp(state, R5_UPDATE_STATE_FAILED) != 0)
		fStatusError.Truncate(0);
}


/*!	Only the worker changes fUpdateState; under fLock, so that a status
	request reads it whole.
*/
status_t
UpdateService::_SaveUpdateState(const UpdateState& state)
{
	{
		BAutolock _(fLock);
		fUpdateState = state;
	}
	return state.Save();
}


/*!	This start reached Sign in. Notes which package state runs and what the
	boot counter says, and confirms the start at once (owner, 8 Dec 2026:
	also in the test channel, so a start with the channel's server off is
	not taken for a failed one). The test channel's logs are sent after
	that, and tried again at every interval until they arrive.
*/
void
UpdateService::_Started(const ChannelSettings* settings)
{
	{
		BAutolock _(fLock);
		fStartedHandled = true;
	}

	BString runningState;
	BString error;
	status_t status = active_state_name(runningState, error);
	if (status != B_OK) {
		// Unknown: confirm as an old state, which never clears a trial.
		syslog(LOG_ERR, "update_service: %s", error.String());
	}
	bool newestStarted = status == B_OK && runningState.IsEmpty();

	r5_boot_try_info bootTry;
	status_t bootTryStatus = r5_update_get_boot_try(&bootTry);
	BString bootTryText = boot_try_text(bootTryStatus, bootTry);

	const char* kind;
	if (!newestStarted) {
		kind = bootTryStatus == B_OK
				&& bootTry.mode == R5_UPDATE_BOOT_FELL_BACK
			? "fallback" : "old state";
	} else
		kind = fUpdateState.pending ? "new" : "same";

	syslog(LOG_INFO, "update_service: start reached Sign in: %s, package "
		"state %s, boot counter %s", kind,
		newestStarted ? "newest" : runningState.String(),
		bootTryText.String());

	{
		BAutolock _(fLock);
		fNewestStarted = newestStarted;
		fStartKind = kind;
		fRunningState = newestStarted ? BString() : runningState;
		fBootTryText = bootTryText;
	}

	_ConfirmStart(settings);

	// The loader counts every start it handles; the confirmation sets the
	// failed starts to 0 (docs/BOOT-TRY.md). The text above is from before
	// it, so the logs carry both.
	if (bootTryStatus == B_OK) {
		r5_boot_try_info after;
		status_t afterStatus = r5_update_get_boot_try(&after);
		BString afterText = boot_try_text(afterStatus, after);
		if (afterText != bootTryText) {
			syslog(LOG_INFO, "update_service: boot counter after the "
				"confirmation: %s", afterText.String());
			BAutolock _(fLock);
			fBootTryText << "; after the confirmation: " << afterText;
		}
	}

	if (settings != NULL && settings->test) {
		fLogsPending = true;
		_SendLogs(*settings);
	}

	// docs/design/INSTALLER.md, section 16: recovery holds the last build
	// that started well. Outside the test channel that is every confirmed
	// new build. In the test channel only on request (R5_UPDATE_REFRESH_
	// RECOVERY): a test build may reach Sign in with its network broken,
	// and recovery is the way back then (docs/design/X1-TEST-UPDATER.md,
	// section 1).
	if (settings != NULL && !settings->test && strcmp(kind, "new") == 0)
		_RefreshRecovery();
}


/*!	Test channel: one archive per start. When it is not sent, the worker
	tries again at the next interval. The start is confirmed already.
*/
void
UpdateService::_SendLogs(const ChannelSettings& settings)
{
	LogKey key;
	status_t status = load_log_key(key, true);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: no log key: %s", strerror(status));
		return;
	}
	{
		BAutolock _(fLock);
		fStatusLogKey = hex_string(key.publicKey, sizeof(key.publicKey));
	}

	BString info;
	time_t now = time(NULL);
	char date[64];
	strftime(date, sizeof(date), "%Y-%m-%d %H:%M:%S", localtime(&now));
	// "build id" is the build that runs (after a fall-back the one before
	// the build installed last); x1-channel.py names the start by it.
	info.SetToFormat("build id: %s\nbuild: %" B_PRId32 "\n"
		"installed last: %s\nstart: %s\n"
		"package state: %s\nboot counter: %s\ntime: %s\nlog key: %s\n",
		fUpdateState.runningBuildId.IsEmpty()
			? "none" : fUpdateState.runningBuildId.String(),
		fUpdateState.runningBuild,
		fUpdateState.buildId.IsEmpty() ? "none" : fUpdateState.buildId.String(),
		fStartKind.String(),
		fRunningState.IsEmpty() ? "newest" : fRunningState.String(),
		fBootTryText.String(), date, fStatusLogKey.String());

	ChannelClient client(settings);
	BString error;
	status = upload_logs(client, key, info, error);
	wipe_log_key(key);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: logs not sent, trying again: %s",
			error.String());
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	syslog(LOG_INFO, "update_service: logs sent (%s start)",
		fStartKind.String());
	fLogsPending = false;
}


/*!	The start counts: the boot counter is told (docs/BOOT-TRY.md), and after
	a new build the downloads and the oldest states go. Nothing is removed
	while an old state runs: the loader may need every state from it on.
*/
void
UpdateService::_ConfirmStart(const ChannelSettings* settings)
{
	status_t status = B_ERROR;
	for (int32 i = 0; i < kConfirmTries; i++) {
		status = r5_update_confirm_boot_try(fNewestStarted);
		if (status == B_OK || status == B_NOT_SUPPORTED
			|| status == B_NOT_ALLOWED) {
			break;
		}
		snooze(kConfirmRetryDelay);
	}
	if (status == B_OK)
		syslog(LOG_INFO, "update_service: %s start confirmed",
			fStartKind.String());
	else if (status == B_NOT_SUPPORTED) {
		syslog(LOG_INFO, "update_service: %s start; no boot counter on this "
			"computer", fStartKind.String());
	} else {
		syslog(LOG_ERR, "update_service: the boot counter was not told (%s); "
			"the next start may fall back", strerror(status));
	}
	{
		BAutolock _(fLock);
		fStatusConfirmed = true;
	}

	if (!fUpdateState.pending)
		return;

	// After a fall-back the packages of the build that ran before the
	// install run, not those of the build installed last (which stays
	// remembered, so it is not installed again).
	UpdateState state = fUpdateState;
	state.pending = false;
	if (fNewestStarted) {
		state.runningBuildId = state.nextBuildId;
		state.runningBuild = state.nextBuild;
	} else {
		state.runningBuildId = state.fallbackBuildId;
		state.runningBuild = state.fallbackBuild;
	}
	status = _SaveUpdateState(state);
	syslog(LOG_INFO, "update_service: build %s: %s start (%s)",
		fUpdateState.buildId.String(), fStartKind.String(), strerror(status));
	clean_update_cache();
	if (settings != NULL && fNewestStarted) {
		int32 removed = 0;
		prune_old_states(settings->keepStates, &removed);
		if (removed > 0) {
			syslog(LOG_INFO, "update_service: removed %" B_PRId32
				" old state(s), %" B_PRId32 " kept", removed,
				settings->keepStates);
		}
	}
}


void
UpdateService::_Check(const ChannelSettings& settings)
{
	bool confirmed;
	{
		BAutolock _(fLock);
		confirmed = fStatusConfirmed;
	}
	if (fUpdateState.pending || !confirmed) {
		// Installed and restarted, but this start is not confirmed yet.
		// Nothing new goes on top of it.
		return;
	}

	_SetState(R5_UPDATE_STATE_CHECKING);
	{
		BAutolock _(fLock);
		fStatusLastCheck = real_time_clock();
	}

	ChannelClient client(settings);
	ChannelList list;
	BString error;
	status_t status = fetch_channel_list(client, settings, list, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s", error.String());
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	// The same build id is never installed twice: after a fall back to the
	// old state, the broken build stays out until the channel has a new one.
	if (list.buildId == fUpdateState.buildId) {
		_SetReady(NULL, NULL);
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_IDLE);
		return;
	}
	// A build whose transaction failed is not fetched again at every
	// interval; the next build id is tried (or this one after a restart
	// of the service).
	if (list.buildId == fFailedBuildId) {
		_SetState(R5_UPDATE_STATE_FAILED, fFailedError.String());
		return;
	}
	// The product channel never goes back: a signed list whose build is not
	// newer than the build that runs, or than the last one installed, is
	// refused, so an old list cannot put an older build back. Going back is
	// the boot menu's older states. The test channel keeps its test builds,
	// which share a build number.
	int32 installedBuild = max_c(fUpdateState.build, (int32)R5_OS_BUILD);
	if (!settings.test && list.build <= installedBuild) {
		syslog(LOG_INFO, "update_service: channel build %" B_PRId32
			" (%s) is not newer than build %" B_PRId32 "; nothing to do",
			list.build, list.buildId.String(), installedBuild);
		_SetReady(NULL, NULL);
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_IDLE);
		return;
	}

	syslog(LOG_INFO, "update_service: channel has build %" B_PRId32 " (%s)",
		list.build, list.buildId.String());

	UpdatePlan plan;
	status = plan_update(list, plan, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s", error.String());
		// The build that waited is no longer on the channel.
		_SetReady(NULL, NULL);
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	if (plan.packages.IsEmpty()) {
		// Every package is already the one in the list: remember the id.
		syslog(LOG_INFO, "update_service: build %s: nothing to do "
			"(%" B_PRId32 " same, %" B_PRId32 " not installed here)",
			list.buildId.String(), plan.unchanged, plan.notInstalled);
		UpdateState state = fUpdateState;
		state.buildId = list.buildId;
		state.build = list.build;
		state.pending = false;
		state.oldState.Truncate(0);
		state.runningBuildId = list.buildId;
		state.runningBuild = list.build;
		state.fallbackBuildId.Truncate(0);
		state.fallbackBuild = 0;
		state.nextBuildId = list.buildId;
		state.nextBuild = list.build;
		_SaveUpdateState(state);
		save_installed_list(list);
		_SetReady(NULL, NULL);
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_IDLE);
		return;
	}

	_SetReady(&list, &plan);
	_SetState(R5_UPDATE_STATE_DOWNLOADING);
	status = download_packages(client, list.packagesPath, plan, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s", error.String());
		_DropInstallRequest();
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	// Outside the test channel the build waits for "Install and restart"
	// (docs/design/INSTALL-UPDATE.md: downloading in the background, the
	// install only after a click). The test channel installs at once.
	if (!settings.test) {
		bool install;
		{
			BAutolock _(fLock);
			install = fInstallRequested;
			fInstallRequested = false;
			fReadyWaits = !install;
		}
		if (!install) {
			syslog(LOG_INFO, "update_service: build %s is ready to install "
				"(%" B_PRId32 " package(s))", list.buildId.String(),
				plan.packages.CountItems());
			_SetState(R5_UPDATE_STATE_READY);
			return;
		}
	}

	// The loader falls back to what runs now: an old state if the loader
	// or the person started one, else the state this commit puts aside.
	BString runningState;
	status = active_state_name(runningState, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s", error.String());
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	_SetState(R5_UPDATE_STATE_INSTALLING);
	BString oldState;
	status = commit_update(plan, oldState, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: not installed: %s; build %s is not "
			"tried again until the channel has another", error.String(),
			list.buildId.String());
		fFailedBuildId = list.buildId;
		fFailedError = error;
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	syslog(LOG_INFO, "update_service: installed build %s: %" B_PRId32
		" package(s), old state %s", list.buildId.String(),
		plan.packages.CountItems(), oldState.String());

	UpdateState state = fUpdateState;
	state.buildId = list.buildId;
	state.build = list.build;
	state.pending = true;
	state.oldState = oldState;
	state.nextBuildId = list.buildId;
	state.nextBuild = list.build;
	// The loader falls back to what runs now.
	state.fallbackBuildId = state.runningBuildId;
	state.fallbackBuild = state.runningBuild;
	status = _SaveUpdateState(state);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: cannot save the state: %s",
			strerror(status));
	}
	status = save_installed_list(list);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: cannot save the list of build %s "
			"(the recovery copy needs it): %s", list.buildId.String(),
			strerror(status));
	}

	// Step 3: the build's EFI loader, when the list names it. Compared at
	// every install, not only when the list says it changed: the computer
	// may have skipped builds.
	if (list.hasLoader) {
		bool changed = false;
		status = update_efi_loader(list.loaderSha256, &changed, error);
		if (status == B_OK) {
			syslog(LOG_INFO, "update_service: EFI loader %s",
				changed ? "replaced, the old one kept" : "already current");
		} else {
			// Not fatal: the loader that is there starts the new state too.
			syslog(LOG_ERR, "update_service: EFI loader not updated: %s",
				error.String());
		}
	}

	_ArmAndRestart(runningState.IsEmpty() ? oldState : runningState);
}


/*!	Arms the boot counter: one start of the newest state, then
	"fallbackState". Then restarts.
*/
void
UpdateService::_ArmAndRestart(const BString& fallbackState)
{
	status_t status = r5_update_arm_boot_try(fallbackState.String());
	if (status == B_OK) {
		syslog(LOG_INFO, "update_service: boot counter armed, fall back to "
			"%s", fallbackState.String());
	} else if (status == B_NOT_SUPPORTED) {
		syslog(LOG_INFO, "update_service: no boot counter on this computer; "
			"restarting without a fall-back");
	} else {
		syslog(LOG_ERR, "update_service: boot counter not armed (%s); "
			"restarting without a fall-back", strerror(status));
	}

	_SetState(R5_UPDATE_STATE_RESTARTING);
	syslog(LOG_INFO, "update_service: restarting");
	sync();
	status = restart_computer();
	if (status != B_OK) {
		BString error;
		error.SetToFormat("Installed, but the restart failed: %s",
			strerror(status));
		syslog(LOG_ERR, "update_service: %s", error.String());
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
	}
}


/*!	What the status shows of the build the last check found: its changed
	packages and their sizes. NULL clears it.
*/
void
UpdateService::_SetReady(const ChannelList* list, const UpdatePlan* plan)
{
	BAutolock _(fLock);
	fReadyPackages.MakeEmpty();
	if (list == NULL || plan == NULL) {
		fReadyBuildId.Truncate(0);
		fReadyBuild = 0;
		fReadyWaits = false;
		return;
	}
	if (fReadyBuildId != list->buildId)
		fReadyWaits = false;
	fReadyBuildId = list->buildId;
	fReadyBuild = list->build;
	for (int32 i = 0; i < plan->packages.CountItems(); i++) {
		const ChannelPackage* package = plan->packages.ItemAt(i);
		fReadyPackages.AddString("package", package->name);
		fReadyPackages.AddInt64("package size", package->size);
	}
}


/*!	A click on "Install and restart" counts for the check it started. When
	that fails, a later check must not restart the computer by itself.
*/
void
UpdateService::_DropInstallRequest()
{
	BAutolock _(fLock);
	fInstallRequested = false;
}


/*!	"Go back to before <date>" (R5_UPDATE_GO_BACK): the packages of an
	earlier state become the newest again, in one package_daemon
	transaction, and the computer restarts into them with the boot counter
	armed, the same way as an install. The build installed last stays
	remembered, so the channel does not install it again; a newer build of
	the channel does.
*/
void
UpdateService::_GoBack(const BString& stateName)
{
	bool confirmed;
	{
		BAutolock _(fLock);
		confirmed = fStatusConfirmed;
	}
	if (fUpdateState.pending || !confirmed) {
		_SetState(R5_UPDATE_STATE_FAILED, "This start is not confirmed yet. "
			"Try again after Sign in.");
		return;
	}

	BString runningState;
	BString error;
	status_t status = active_state_name(runningState, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: %s", error.String());
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}

	_SetState(R5_UPDATE_STATE_INSTALLING);
	BString oldState;
	int32 count = 0;
	status = commit_go_back(stateName.String(), oldState, &count, error);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: not gone back to %s: %s",
			stateName.String(), error.String());
		_SetState(R5_UPDATE_STATE_FAILED, error.String());
		return;
	}
	if (count == 0) {
		syslog(LOG_INFO, "update_service: %s: the same packages run already",
			stateName.String());
		_SetState(R5_UPDATE_STATE_IDLE);
		return;
	}

	syslog(LOG_INFO, "update_service: went back to %s: %" B_PRId32
		" package(s), old state %s", stateName.String(), count,
		oldState.String());

	UpdateState state = fUpdateState;
	state.pending = true;
	state.oldState = oldState;
	state.fallbackBuildId = state.runningBuildId;
	state.fallbackBuild = state.runningBuild;
	state.nextBuildId.Truncate(0);
	state.nextBuild = 0;
	status = _SaveUpdateState(state);
	if (status != B_OK) {
		syslog(LOG_ERR, "update_service: cannot save the state: %s",
			strerror(status));
	}

	_ArmAndRestart(runningState.IsEmpty() ? oldState : runningState);
}


/*!	Copies the build that runs to the recovery partition (step 4). Only the
	build the service installed from a signed list, in its newest state,
	after its start was confirmed.
*/
void
UpdateService::_RefreshRecovery()
{
	BString text;
	BString error;
	status_t status = B_OK;
	ChannelList installed;
	bool confirmed;
	{
		BAutolock _(fLock);
		confirmed = fStatusConfirmed;
	}

	if (!confirmed || fUpdateState.pending || !fNewestStarted) {
		error = "Recovery gets a build only after a confirmed start of the "
			"newest state.";
		status = B_NOT_ALLOWED;
	} else if ((status = load_installed_list(installed)) != B_OK) {
		error = "The build that runs was not installed by the update "
			"service; recovery keeps its build.";
	} else if (installed.buildId != fUpdateState.runningBuildId) {
		error = "The build that runs is not the one of the signed list; "
			"recovery keeps its build.";
		status = B_MISMATCHED_VALUES;
	} else {
		syslog(LOG_INFO, "update_service: copying build %s to the recovery "
			"partition", installed.buildId.String());
		status = refresh_recovery(installed, text, error);
	}

	if (status == B_OK)
		syslog(LOG_INFO, "update_service: recovery: %s", text.String());
	else {
		syslog(LOG_ERR, "update_service: recovery not changed: %s",
			error.String());
		text = error;
	}
	BAutolock _(fLock);
	fRecoveryText = text;
	fRecoveryTime = real_time_clock();
}


int
main()
{
	status_t error = B_OK;
	UpdateService service(&error);
	if (error == B_SHUTTING_DOWN) {
		// The service quit for the restart it started itself, and was
		// launched again while the registrar takes no new applications
		// (139 times in one restart, QEMU 11 Dec 2026). Exiting at once
		// would only be launched again. A real shutdown ends this team: its
		// last phase sends SIGTERM to every team that is not vital and kills
		// what is left (ShutdownProcess::_QuitNonApps()). When the shutdown
		// is cancelled (Cancel, or an application that does not quit), this
		// team exits, and launch_daemon starts the service again, because
		// no shutdown is in progress then (LaunchDaemon, B_TEAM_DELETED).
		syslog(LOG_INFO, "update_service: not started, the system is "
			"shutting down; waiting");
		BRoster roster;
		BRoster::Private rosterPrivate(roster);
		while (true) {
			snooze(kShutdownPollInterval);
			bool inProgress = true;
			if (rosterPrivate.IsShutDownInProgress(&inProgress) == B_OK
				&& !inProgress) {
				break;
			}
		}
		syslog(LOG_INFO, "update_service: the shutdown was cancelled; "
			"exiting so that launch_daemon starts the service again");
		return 1;
	}
	if (error != B_OK) {
		syslog(LOG_ERR, "update_service: cannot start: %s", strerror(error));
		return 1;
	}
	error = service.Init();
	if (error != B_OK)
		return 1;
	service.Run();
	return 0;
}
