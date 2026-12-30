/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */


#include "NetworkShares.h"

#include <ctype.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <dirent.h>
// SPDX-SnippetEnd
#include <errno.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <pwd.h>
// SPDX-SnippetEnd
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>

#include <Application.h>
#include <AutoLocker.h>
#include <Catalog.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <DataIO.h>
#include <driver_settings.h>
// SPDX-SnippetEnd
#include <Directory.h>
#include <DriverSettingsMessageAdapter.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <fs_info.h>
#include <fs_volume.h>
#include <Notification.h>
#include <Path.h>

#include "MountServer.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "NetworkSharePassword.h"
#include "NetworkShareRules.h"
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "NetworkShares"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// In uid 0's settings folder, read and written without following a link.
static const char* kSettingsPath = "config/settings/network_shares";
static const size_t kSettingsLimit = 256 * 1024;
// A share from before shares had an owner.
static const uid_t kNoOwner = (uid_t)-1;
// SPDX-SnippetEnd

// The network is not there when the system starts, and wireless takes its
// time. This is how long a share is tried again for once there is reason to
// think it could be had: the system has started, or the network has changed.
static const bigtime_t kRetryPeriod = 15 * 60 * 1000000LL;
static const bigtime_t kFirstRetryDelay = 3 * 1000000LL;
static const bigtime_t kMaxRetryDelay = 60 * 1000000LL;

static const uint32 kJobRetry = 'retr';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
static const uint32 kJobRelease = 'rlea';

// Login asks for the shares of someone who logs out to be unmounted, once their
// programs have saved what they had open. This is for when it did not.
static const bigtime_t kReleaseDelay = 30 * 1000000LL;
// SPDX-SnippetEnd


const static settings_template kShareTemplate[] = {
	{B_INT32_TYPE, "id", NULL},
	{B_STRING_TYPE, "name", NULL},
	{B_STRING_TYPE, "server", NULL},
	{B_STRING_TYPE, "share", NULL},
	{B_STRING_TYPE, "path", NULL},
	{B_STRING_TYPE, "user", NULL},
	{B_STRING_TYPE, "domain", NULL},
	{B_BOOL_TYPE, "mount_at_startup", NULL},
	{B_BOOL_TYPE, "read_only", NULL},
	{B_BOOL_TYPE, "encrypt", NULL},
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	{B_INT32_TYPE, "owner", NULL},
	{B_BOOL_TYPE, "has_password", NULL},
	// SPDX-SnippetEnd
	{0, NULL, NULL}
};

const static settings_template kSharesTemplate[] = {
	{B_MESSAGE_TYPE, "share", kShareTemplate},
	{0, NULL, NULL}
};


struct NetworkShares::Share {
	int32		id;
	BString		name;
	BString		server;
	BString		share;
	BString		path;
	BString		user;
	BString		domain;
	bool		mountAtStartup;
	bool		readOnly;
	bool		encrypt;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uid_t		owner;
		// the person who added it, kNoOwner for one from before
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	bool		hasPassword;
		// Whether there is one in the owner's key store. One that was saved
		// before 30 Dec 2026 is in uid 0's, which cannot be opened anymore.
	// SPDX-SnippetEnd

	// what is not in the settings
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	int32		releases;
		// counts how often its person's shares had to go, for one that is
		// being mounted just then
	// SPDX-SnippetEnd
	bool		mounted;
		// as far as the worker knows, which is what it goes by
	bool		wanted;
		// it is to be mounted, and tried again if it cannot be
	status_t	error;
	bigtime_t	nextTry;
	bigtime_t	retryDelay;

	Share()
		:
		id(-1),
		mountAtStartup(true),
		readOnly(false),
		encrypt(false),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		owner(kNoOwner),
		// SPDX-SnippetEnd
		hasPassword(false),
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		releases(0),
		// SPDX-SnippetEnd
		mounted(false),
		wanted(false),
		error(B_OK),
		nextTry(0),
		retryDelay(kFirstRetryDelay)
	{
	}
};


struct NetworkShares::Job {
	uint32		what;
	int32		id;
	BMessage*	request;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	uid_t		sender;
	bool		elevated;
	BMessenger	replyTo;
	// SPDX-SnippetEnd
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The thread that does the jobs of one person.
struct NetworkShares::Worker {
	NetworkShares*			shares;
	uid_t					owner;
	thread_id				thread;
	sem_id					wakeUp;
	BObjectList<Job, true>	jobs;
	bigtime_t				releaseAt;
		// when their shares go, 0 for not

	Worker(NetworkShares* shares, uid_t owner)
		:
		shares(shares),
		owner(owner),
		thread(-1),
		wakeUp(create_sem(0, "network shares jobs")),
		jobs(4),
		releaseAt(0)
	{
	}

	~Worker()
	{
		// (the jobs that are left have not been answered)
		for (int32 i = 0; i < jobs.CountItems(); i++)
			delete jobs.ItemAt(i)->request;
	}
};
// SPDX-SnippetEnd


/*!	Writes \a value so that it is one word to those who take a parameter
	string apart at the blanks.
*/
static BString
encode(const BString& value)
{
	BString result;
	for (int32 i = 0; i < value.Length(); i++) {
		const unsigned char c = value[i];
		if (isalnum(c) || strchr("-._~:/@", c) != NULL)
			result << (char)c;
		else {
			char buffer[8];
			snprintf(buffer, sizeof(buffer), "%%%02X", c);
			result << buffer;
		}
	}
	return result;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The device of the volume that is mounted in the folder \a name of
	kNetworkShareFolder, or -1. That is in the folder itself: the server of a
	share, which may not answer, is not asked.
*/
static dev_t
mounted_device(const char* name)
{
	struct stat st;
	DIR* directory = opendir(kNetworkShareFolder);
	if (directory == NULL)
		return -1;

	dev_t device = -1;
	if (fstat(dirfd(directory), &st) == 0) {
		while (struct dirent* entry = readdir(directory)) {
			if (strcmp(entry->d_name, name) == 0) {
				if (entry->d_dev != st.st_dev)
					device = entry->d_dev;
				break;
			}
		}
	}
	closedir(directory);
	return device;
}
// SPDX-SnippetEnd


//	#pragma mark -


NetworkShares::NetworkShares()
	:
	fLock("network shares"),
	fShares(4),
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fWorkers(4),
	// SPDX-SnippetEnd
	fNextID(1),
	fRetryUntil(0),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSettingsMissing(false)
// SPDX-SnippetEnd
{
}


NetworkShares::~NetworkShares()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	for (int32 i = 0; i < fWorkers.CountItems(); i++)
		delete_sem(fWorkers.ItemAt(i)->wakeUp);
	for (int32 i = 0; i < fWorkers.CountItems(); i++)
		wait_for_thread(fWorkers.ItemAt(i)->thread, NULL);
	// SPDX-SnippetEnd
}


status_t
NetworkShares::Init()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fSettingsMissing = _ReadSettings() == B_ENTRY_NOT_FOUND;

	// One without an owner would be open to everyone: it waits until an
	// administrator saves it (root services audit R11).
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		const Share* share = fShares.ItemAt(i);
		if (share->mountAtStartup && share->owner == kNoOwner) {
			syslog(LOG_NOTICE, "mount_server: share \"%s\" has no owner "
				"and is not mounted; an administrator who saves it in "
				"Network shares makes it theirs", share->name.String());
		}
	}
// SPDX-SnippetEnd

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
NetworkShares::SetSignedIn(const uid_t* people, int32 count)
{
	std::vector<uid_t> now(people, people + count);
	std::vector<uid_t> came;
	std::vector<uid_t> left;

	AutoLocker<BLocker> locker(fLock);
	BPrivate::compare_signed_in_people(fSignedIn, now, came, left);
	fSignedIn = now;

	for (size_t i = 0; i < came.size(); i++) {
		bool any = false;
		for (int32 j = 0; j < fShares.CountItems(); j++) {
			Share* share = fShares.ItemAt(j);
			if (share->owner != came[i] || !share->mountAtStartup)
				continue;
			share->wanted = true;
			share->nextTry = 0;
			share->retryDelay = kFirstRetryDelay;
			any = true;
		}

		for (int32 j = 0; j < fWorkers.CountItems(); j++) {
			if (fWorkers.ItemAt(j)->owner == came[i])
				fWorkers.ItemAt(j)->releaseAt = 0;
		}

		if (any) {
			fRetryUntil = system_time() + kRetryPeriod;
			_AddJob(came[i], kJobRetry, -1, NULL);
		}
	}

	// Their programs may still be saving to a share, so it does not go at
	// once. Nothing is mounted for them anymore, though.
	for (size_t i = 0; i < left.size(); i++) {
		for (int32 j = 0; j < fShares.CountItems(); j++) {
			if (fShares.ItemAt(j)->owner == left[i])
				fShares.ItemAt(j)->wanted = false;
		}
		for (int32 j = 0; j < fWorkers.CountItems(); j++) {
			Worker* worker = fWorkers.ItemAt(j);
			if (worker->owner == left[i]) {
				worker->releaseAt = system_time() + kReleaseDelay;
				release_sem(worker->wakeUp);
			}
		}
	}
}
// SPDX-SnippetEnd


/*!	There is a network where there was none, or the other way round: the
	shares that could not be mounted may be within reach now.
*/
void
NetworkShares::NetworkChanged()
{
	AutoLocker<BLocker> locker(fLock);

	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		if (share->wanted && share->error != B_OK
			&& _IsWorthTryingAgain(share->error)) {
			// Not at once, an interface that is up has no address yet.
			// And sooner only, never later: these can come one after the
			// other for as long as someone is looking for a network.
			const bigtime_t nextTry = system_time() + kFirstRetryDelay;
			if (share->nextTry == 0 || share->nextTry > nextTry)
				share->nextTry = nextTry;
			share->retryDelay = kFirstRetryDelay;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			fRetryUntil = system_time() + kRetryPeriod;
			_AddJob(share->owner, kJobRetry, -1, NULL);
			// SPDX-SnippetEnd
		}
	}
}


/*!	Someone has unmounted \a device. If that is one of the shares, they will
	not want it back the next moment.
*/
void
NetworkShares::VolumeUnmounted(dev_t device)
{
	AutoLocker<BLocker> locker(fLock);

	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// (two people may have a share of the same name)
		dev_t shareDevice;
		BString mountPoint;
		const bool isShare = _FindVolume(*share, shareDevice, mountPoint)
			&& shareDevice == device;
		// SPDX-SnippetEnd
		if (isShare) {
			share->wanted = false;
			share->mounted = false;
			share->nextTry = 0;
		}
	}
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	A request from the mount server's admin port, where the kernel named
	\a sender (root services audit R11). The list is answered in \a reply;
	the rest is done by the worker, which tells the request's "reply to" how
	it went, and \a reply only says whether it was taken.
*/
void
NetworkShares::HandleRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply)
{
	// An administrator (group admin, no Yes needed: this only shows and
	// hands over shares from before shares had an owner).
	const bool elevated = r5_admin_sender_allowed(sender);

	_ReadSettingsIfMoved();

	if (request->what == kGetNetworkShares) {
		reply->what = kNetworkShareReply;
		reply->AddInt32("request", request->what);
		_GetShares(*reply, sender.uid, elevated);
		reply->AddInt32("error", B_OK);
		return;
	}

	if (request->what == kReleaseNetworkShares) {
		// Login, for someone who logs out
		int32 uid;
		status_t status = B_OK;
		if (sender.uid != 0)
			status = B_NOT_ALLOWED;
		else if (request->FindInt32("uid", &uid) != B_OK || uid <= 0)
			status = B_BAD_VALUE;
		else
			_ReleasePerson((uid_t)uid);
		reply->AddInt32("error", status);
		return;
	}

	int32 id = -1;
	if (request->what != kSetNetworkShare
		&& request->FindInt32("id", &id) != B_OK) {
		reply->AddInt32("error", B_BAD_VALUE);
		return;
	}

	// Only a messenger of the sender's own team: mount_server (uid 0) does
	// not send to a port someone else names.
	BMessenger replyTo;
	if (request->FindMessenger("reply to", &replyTo) == B_OK
		&& replyTo.Team() != sender.team) {
		reply->AddInt32("error", B_NOT_ALLOWED);
		return;
	}

	// the key store may ask something, or a server is waited for: that is
	// for the thread of the person whose share it is
	uid_t owner = sender.uid;
	{
		AutoLocker<BLocker> locker(fLock);
		const Share* share = _ShareFor(request->GetInt32("id", -1));
		if (share != NULL && _MayUse(*share, sender.uid, elevated))
			owner = share->owner;
	}
	BMessage* copy = new(std::nothrow) BMessage(*request);
	if (copy == NULL) {
		reply->AddInt32("error", B_NO_MEMORY);
		return;
	}
	reply->AddInt32("error", _AddJob(owner, request->what, id, copy,
		sender.uid, elevated, replyTo));
}
// SPDX-SnippetEnd


//	#pragma mark - the list


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
NetworkShares::_GetShares(BMessage& reply, uid_t sender, bool elevated)
// SPDX-SnippetEnd
{
	AutoLocker<BLocker> locker(fLock);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only the person's own (root services audit R11).
	BObjectList<Share, true> shares(fShares.CountItems());
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		if (_MayUse(*fShares.ItemAt(i), sender, elevated))
			shares.AddItem(new Share(*fShares.ItemAt(i)));
	}
	// SPDX-SnippetEnd

	// asking the volumes what they are can take a while
	locker.Unlock();

	for (int32 i = 0; i < shares.CountItems(); i++) {
		const Share* share = shares.ItemAt(i);

		BMessage message;
		_ToMessage(*share, message);
		message.AddBool("has password", share->hasPassword);
		message.AddInt32("error", share->error);

		dev_t device;
		BString mountPoint;
		const bool mounted = _FindVolume(*share, device, mountPoint);
		message.AddBool("mounted", mounted);
		if (mounted) {
			message.AddInt32("device", device);
			message.AddString("mount point", mountPoint);
		}

		reply.AddMessage("share", &message);
	}
}


/*!	Adds the share \a message describes, or changes the one it has the ID
	of. Only the worker of its person does this, and takes shares away.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
NetworkShares::_SetShare(const BMessage& message, int32& _id, uid_t sender,
	bool elevated)
// SPDX-SnippetEnd
{
	AutoLocker<BLocker> locker(fLock);

	Share previous;
	bool isNew = true;

	int32 id;
	if (message.FindInt32("id", &id) == B_OK && id >= 0) {
		const Share* share = _ShareFor(id);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// another's share is not there for them (root services audit R11)
		if (share == NULL || !_MayUse(*share, sender, elevated))
			return B_ENTRY_NOT_FOUND;
		// SPDX-SnippetEnd

		previous = *share;
		isNew = false;
	}

	locker.Unlock();

	if (!isNew) {
		dev_t device;
		BString mountPoint;
		previous.mounted = _FindVolume(previous, device, mountPoint);
	}

	Share changed = previous;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
	// SPDX-License-Identifier: MIT
	// A field that is not in the message keeps its value. Find*() would
	// clear it first.
	changed.name = message.GetString("name", changed.name);
	changed.server = message.GetString("server", changed.server);
	changed.share = message.GetString("share", changed.share);
	changed.path = message.GetString("path", changed.path);
	changed.user = message.GetString("user", changed.user);
	changed.domain = message.GetString("domain", changed.domain);
	changed.mountAtStartup = message.GetBool("mount at startup",
		changed.mountAtStartup);
	changed.readOnly = message.GetBool("read only", changed.readOnly);
	changed.encrypt = message.GetBool("encrypt", changed.encrypt);
	// SPDX-SnippetEnd
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A new share is the person's who adds it; one from before shares had
	// an owner becomes the administrator's who saves it. The password they
	// typed is in their key store already.
	if (isNew || changed.owner == kNoOwner)
		changed.owner = sender;
	changed.hasPassword = message.GetBool("has password",
		changed.hasPassword);
	// SPDX-SnippetEnd

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	BPrivate::network_share_address address = _AddressOf(changed);
	BPrivate::normalize_network_share(address);
	changed.server = address.server.c_str();
	changed.share = address.share.c_str();
	changed.path = address.path.c_str();
	changed.name = address.name.c_str();
	changed.user = address.user.c_str();
	changed.domain = address.domain.c_str();
	// SPDX-SnippetEnd

	if (changed.server.IsEmpty() || changed.share.IsEmpty())
		return B_BAD_VALUE;

	changed.name.Truncate(B_FILE_NAME_LENGTH - 8);

	// A share that is mounted is not what it is mounted as anymore. It can
	// only be had the new way if it lets go of the old one.
	bool mount = false;
	message.FindBool("mount", &mount);

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const bool newPassword = message.GetBool("new password", false);
	// SPDX-SnippetEnd

	if (!isNew && previous.mounted) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (newPassword || changed.owner != previous.owner
			|| changed.name != previous.name
		// SPDX-SnippetEnd
			|| changed.server != previous.server
			|| changed.share != previous.share
			|| changed.path != previous.path
			|| changed.user != previous.user
			|| changed.domain != previous.domain
			|| changed.readOnly != previous.readOnly
			|| changed.encrypt != previous.encrypt) {
			status_t error = _Unmount(id);
			if (error != B_OK)
				return error;

			mount = true;
		} else
			mount = false;
	}

	locker.Lock();

	Share* share;
	if (isNew) {
		share = new(std::nothrow) Share;
		if (share == NULL || !fShares.AddItem(share)) {
			delete share;
			return B_NO_MEMORY;
		}
		share->id = fNextID++;
	} else {
		share = _ShareFor(id);
		if (share == NULL)
			return B_ENTRY_NOT_FOUND;
	}

	share->name = changed.name;
	share->server = changed.server;
	share->share = changed.share;
	share->path = changed.path;
	share->user = changed.user;
	share->domain = changed.domain;
	share->mountAtStartup = changed.mountAtStartup;
	share->readOnly = changed.readOnly;
	share->encrypt = changed.encrypt;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	share->owner = changed.owner;
	// SPDX-SnippetEnd
	share->hasPassword = changed.hasPassword;
	share->error = B_OK;

	_id = share->id;
	status_t error = _WriteSettings();

	locker.Unlock();

	// how that goes is for the share to tell, it was set at any rate
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Only the owner's request mounts it with the owner's password (root
	// services audit R11).
	if (error == B_OK && mount && changed.owner == sender) {
		if (!isNew && previous.owner == kNoOwner)
			_AddJob(changed.owner, kMountNetworkShare, _id, NULL);
		else
			_Mount(_id, true);
	}
	// SPDX-SnippetEnd

	return error;
}


status_t
NetworkShares::_RemoveShare(int32 id)
{
	AutoLocker<BLocker> locker(fLock);

	Share* share = _ShareFor(id);
	if (share == NULL)
		return B_ENTRY_NOT_FOUND;

	fShares.RemoveItem(share);
		// deletes it

	return _WriteSettings();
}


NetworkShares::Share*
NetworkShares::_ShareFor(int32 id) const
{
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		if (fShares.ItemAt(i)->id == id)
			return fShares.ItemAt(i);
	}
	return NULL;
}


void
NetworkShares::_ToMessage(const Share& share, BMessage& message) const
{
	message.AddInt32("id", share.id);
	message.AddString("name", share.name);
	message.AddString("server", share.server);
	message.AddString("share", share.share);
	message.AddString("path", share.path);
	message.AddString("user", share.user);
	message.AddString("domain", share.domain);
	message.AddBool("mount at startup", share.mountAtStartup);
	message.AddBool("read only", share.readOnly);
	message.AddBool("encrypt", share.encrypt);
}


status_t
NetworkShares::_ReadSettings()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// uid 0's settings folder, without following a link and only so much
	// (root services audit R19).
	BMallocIO file;
	status_t status = r5_admin_read_home_file(NULL, kSettingsPath, file,
		kSettingsLimit);
	if (status != B_OK)
		return status;
	if (file.Write("", 1) != 1)
		return B_NO_MEMORY;

	void* handle = parse_driver_settings_string(
		static_cast<const char*>(file.Buffer()));
	const driver_settings* driverSettings = handle != NULL
		? get_driver_settings(handle) : NULL;
	if (driverSettings == NULL) {
		unload_driver_settings(handle);
		return B_BAD_DATA;
	}

	BMessage settings;
	DriverSettingsMessageAdapter adapter;
	status = adapter.ConvertFromDriverSettings(*driverSettings,
		kSharesTemplate, settings);
	unload_driver_settings(handle);
	if (status != B_OK)
		return status;
	// SPDX-SnippetEnd

	BMessage message;
	for (int32 i = 0; settings.FindMessage("share", i, &message) == B_OK;
			i++) {
		Share* share = new(std::nothrow) Share;
		if (share == NULL)
			return B_NO_MEMORY;

		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
		// SPDX-License-Identifier: MIT
		// A field that is not in the file keeps the Share() default (no id
		// yet, mounted at startup). Find*() would set 0 or false first.
		share->id = message.GetInt32("id", share->id);
		message.FindString("name", &share->name);
		message.FindString("server", &share->server);
		message.FindString("share", &share->share);
		message.FindString("path", &share->path);
		message.FindString("user", &share->user);
		message.FindString("domain", &share->domain);
		share->mountAtStartup = message.GetBool("mount_at_startup",
			share->mountAtStartup);
		share->readOnly = message.GetBool("read_only", share->readOnly);
		share->encrypt = message.GetBool("encrypt", share->encrypt);
		// SPDX-SnippetEnd
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		int32 owner;
		if (message.FindInt32("owner", &owner) == B_OK && owner >= 0)
			share->owner = (uid_t)owner;
		share->hasPassword = message.GetBool("has_password", false);
		// SPDX-SnippetEnd

		// the file can be written by hand, and then there is none
		if (share->id < 0 || _ShareFor(share->id) != NULL)
			share->id = fNextID;
		if (share->id >= fNextID)
			fNextID = share->id + 1;

		if (share->server.IsEmpty() || share->share.IsEmpty()
			|| !fShares.AddItem(share)) {
			delete share;
			continue;
		}

		if (share->name.IsEmpty())
			share->name = share->share;
	}

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Review B (9 Dec 2026): on a disk from before the home layout, Login
	moves the old network_shares into root's settings at the first Sign in,
	after this server found none there. It is read before the first request
	that could write the file, so the moved shares are not overwritten.
*/
void
NetworkShares::_ReadSettingsIfMoved()
{
	AutoLocker<BLocker> locker(fLock);
	if (!fSettingsMissing)
		return;
	if (_ReadSettings() != B_ENTRY_NOT_FOUND)
		fSettingsMissing = false;
}
// SPDX-SnippetEnd


status_t
NetworkShares::_WriteSettings()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// What this server has is what the file holds from now on.
	fSettingsMissing = false;
// SPDX-SnippetEnd
	BMessage settings;
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		const Share* share = fShares.ItemAt(i);

		BMessage message;
		message.AddInt32("id", share->id);
		message.AddString("name", share->name);
		message.AddString("server", share->server);
		message.AddString("share", share->share);
		if (!share->path.IsEmpty())
			message.AddString("path", share->path);
		if (!share->user.IsEmpty())
			message.AddString("user", share->user);
		if (!share->domain.IsEmpty())
			message.AddString("domain", share->domain);
		message.AddBool("mount_at_startup", share->mountAtStartup);
		message.AddBool("read_only", share->readOnly);
		message.AddBool("encrypt", share->encrypt);
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		if (share->owner != kNoOwner)
			message.AddInt32("owner", (int32)share->owner);
		if (share->hasPassword)
			message.AddBool("has_password", true);
		// SPDX-SnippetEnd

		settings.AddMessage("share", &message);
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// A new file renamed over the old one, without following a link (root
	// services audit R19). Only uid 0 reads it: it says who has which share.
	BString text;
	DriverSettingsMessageAdapter adapter;
	status_t status = adapter.ConvertToDriverSettings(kSharesTemplate, text,
		settings);
	if (status != B_OK)
		return status;
	return r5_admin_replace_home_file(NULL, kSettingsPath, text.String(),
		text.Length(), 0600);
	// SPDX-SnippetEnd
}


//	#pragma mark - the work


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Takes "request". Who asked, as the kernel named them, goes with the job
// (root services audit R11). It is done by the thread of "owner".
status_t
NetworkShares::_AddJob(uid_t owner, uint32 what, int32 id, BMessage* request,
	uid_t sender, bool elevated, const BMessenger& replyTo)
{
	Job* job = new(std::nothrow) Job;
	if (job != NULL) {
		job->what = what;
		job->id = id;
		job->request = request;
		job->sender = sender;
		job->elevated = elevated;
		job->replyTo = replyTo;

		AutoLocker<BLocker> locker(fLock);
		Worker* worker = _WorkerFor(owner);
		if (worker != NULL && worker->jobs.AddItem(job)) {
			release_sem(worker->wakeUp);
			return B_OK;
		}
		delete job;
	}

	delete request;
	return B_NO_MEMORY;
}


// The thread of "owner", started when there is none yet. Called with fLock.
NetworkShares::Worker*
NetworkShares::_WorkerFor(uid_t owner)
{
	for (int32 i = 0; i < fWorkers.CountItems(); i++) {
		if (fWorkers.ItemAt(i)->owner == owner)
			return fWorkers.ItemAt(i);
	}

	Worker* worker = new(std::nothrow) Worker(this, owner);
	if (worker == NULL)
		return NULL;
	if (worker->wakeUp >= 0) {
		worker->thread = spawn_thread(&_WorkerEntry, "network shares",
			B_LOW_PRIORITY, worker);
	}
	if (worker->thread < 0 || !fWorkers.AddItem(worker)) {
		if (worker->thread >= 0)
			kill_thread(worker->thread);
		delete_sem(worker->wakeUp);
		delete worker;
		return NULL;
	}
	resume_thread(worker->thread);
	return worker;
}


// The person logs out: nothing of theirs is mounted anymore, and what is
// goes.
void
NetworkShares::_ReleasePerson(uid_t owner)
{
	AutoLocker<BLocker> locker(fLock);
	for (int32 i = 0; i < fShares.CountItems(); i++) {
		Share* share = fShares.ItemAt(i);
		if (share->owner == owner) {
			share->wanted = false;
			share->nextTry = 0;
			share->releases++;
		}
	}
	_AddJob(owner, kJobRelease, -1, NULL);
}


void
NetworkShares::_Release(uid_t owner)
{
	std::vector<int32> ids;
	{
		AutoLocker<BLocker> locker(fLock);
		for (int32 i = 0; i < fShares.CountItems(); i++) {
			if (fShares.ItemAt(i)->owner == owner)
				ids.push_back(fShares.ItemAt(i)->id);
		}
	}

	for (size_t i = 0; i < ids.size(); i++) {
		status_t error = _Unmount(ids[i]);
		if (error != B_OK) {
			// what still has it open had its time to save
			error = _Unmount(ids[i], true);
		}
		if (error != B_OK) {
			syslog(LOG_ERR, "mount_server: share %" B_PRId32 " of uid %"
				B_PRIu32 ", who logged out, was not unmounted: %s", ids[i],
				(uint32)owner, strerror(error));
		}
	}
}


// How a job of someone's went, to their "reply to".
void
NetworkShares::_Reply(const Job& job, status_t error)
{
	if (job.request == NULL || !job.replyTo.IsValid())
		return;

	BMessage reply(kNetworkShareReply);
	reply.AddInt32("request", job.request->what);
	reply.AddInt32("error", error);
	if (job.id >= 0) {
		reply.AddInt32("id", job.id);

		// not the name of another's
		AutoLocker<BLocker> locker(fLock);
		const Share* share = _ShareFor(job.id);
		if (share != NULL && _MayUse(*share, job.sender, job.elevated))
			reply.AddString("name", share->name);
	}
	// not waited for, they may be gone
	job.replyTo.SendMessage(&reply, (BHandler*)NULL, 1000000);
}
// SPDX-SnippetEnd


/*static*/ status_t
NetworkShares::_WorkerEntry(void* data)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	Worker* worker = (Worker*)data;
	worker->shares->_Work(worker);
	// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
NetworkShares::_Work(Worker* worker)
{
	while (true) {
		// until there is something to do, or to try again
		bigtime_t wakeUp = B_INFINITE_TIMEOUT;
		{
			AutoLocker<BLocker> locker(fLock);

			if (worker->releaseAt != 0)
				wakeUp = worker->releaseAt;
			if (system_time() < fRetryUntil) {
				for (int32 i = 0; i < fShares.CountItems(); i++) {
					const Share* share = fShares.ItemAt(i);
					if (share->owner == worker->owner && share->wanted
						&& share->nextTry != 0 && share->nextTry < wakeUp) {
						wakeUp = share->nextTry;
					}
				}
			}
		}

		status_t status = acquire_sem_etc(worker->wakeUp, 1,
			B_ABSOLUTE_TIMEOUT, wakeUp);
		if (status == B_BAD_SEM_ID)
			return;

		{
			AutoLocker<BLocker> locker(fLock);
			if (worker->releaseAt != 0
				&& worker->releaseAt <= system_time()) {
				worker->releaseAt = 0;
				_ReleasePerson(worker->owner);
			}
		}

		while (true) {
			AutoLocker<BLocker> locker(fLock);
			Job* job = worker->jobs.RemoveItemAt(0);
			locker.Unlock();

			if (job == NULL)
				break;

			status_t error = B_OK;
			// another's share is not there for them (root services audit
			// R11)
			if (job->request != NULL && job->what != kSetNetworkShare) {
				locker.Lock();
				const Share* share = _ShareFor(job->id);
				if (share == NULL
					|| !_MayUse(*share, job->sender, job->elevated)) {
					error = B_ENTRY_NOT_FOUND;
				} else if (job->what == kMountNetworkShare
					&& share->owner != job->sender) {
					// The password stored for it is the owner's: only the
					// owner mounts it, not even uid 0 for them.
					error = B_NOT_ALLOWED;
				}
				locker.Unlock();
			}
			if (error != B_OK) {
				_Reply(*job, error);
				delete job->request;
				delete job;
				continue;
			}
			switch (job->what) {
				case kSetNetworkShare:
					error = _SetShare(*job->request, job->id, job->sender,
						job->elevated);
					break;
				case kJobRelease:
					_Release(worker->owner);
					break;
				case kMountNetworkShare:
					error = _Mount(job->id, true);
					break;
				case kUnmountNetworkShare:
					error = _Unmount(job->id);
					break;
				case kRemoveNetworkShare:
					error = _Unmount(job->id);
					if (error == B_OK)
						error = _RemoveShare(job->id);
					if (error == B_OK)
						job->id = -1;
					break;
				case kJobRetry:
					break;
			}

			_Reply(*job, error);
			delete job->request;
			delete job;
		}

		_Retry(worker->owner);
	}
}
// SPDX-SnippetEnd


/*!	Mounts the shares that are wanted and that it is time for. */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
NetworkShares::_Retry(uid_t owner)
// SPDX-SnippetEnd
{
	while (true) {
		int32 id = -1;
		{
			AutoLocker<BLocker> locker(fLock);

			if (system_time() >= fRetryUntil)
				return;

			for (int32 i = 0; i < fShares.CountItems(); i++) {
				const Share* share = fShares.ItemAt(i);
				if (share->owner == owner && share->wanted && !share->mounted
					&& share->nextTry <= system_time()) {
					id = share->id;
					break;
				}
			}
		}

		if (id < 0)
			return;

		_Mount(id, false);
	}
}


/*!	Mounts the share \a id. \a byUser tells that someone asked for just
	that; they are told how it went, and will not be when it did not work
	while nobody was looking.
*/
status_t
NetworkShares::_Mount(int32 id, bool byUser)
{
	AutoLocker<BLocker> locker(fLock);

	Share* share = _ShareFor(id);
	if (share == NULL)
		return B_ENTRY_NOT_FOUND;

	// the server is waited for without the lock
	const Share copy = *share;
	locker.Unlock();

	status_t error = B_OK;
	dev_t device;
	BString mountPoint;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It would be open to everyone (root services audit R11).
	if (copy.owner == kNoOwner)
		error = B_NOT_ALLOWED;
	else
	// SPDX-SnippetEnd
	if (!_FindVolume(copy, device, mountPoint)
		|| _RemoveDeadVolume(copy, device, mountPoint)) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		// The password goes to smbfs past this server. It is not a mount
		// parameter, so it is not in the file system argument list.
		NetworkSharePassword password;
		const bool hasPassword = copy.hasPassword && !copy.user.IsEmpty();
		if (hasPassword) {
			error = password.Fetch(copy.owner, copy.id,
				BPrivate::network_share_key(_AddressOf(copy)).c_str(),
				copy.user.String());
		}
		// SPDX-SnippetEnd

		if (error == B_OK)
			error = _CreateMountPoint(copy, mountPoint);
		if (error == B_OK) {
			// Each share has a server of its own, a FUSE file system
			// cannot do with less.
			BString parameters;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// (and of one person: it runs as them, #5151)
			parameters.SetToFormat("smbfs:%" B_PRIu32 "-%" B_PRId32
				" server=%s share=%s name=%s", (uint32)copy.owner, copy.id,
				encode(copy.server).String(), encode(copy.share).String(),
				encode(copy.name).String());
			if (hasPassword)
				parameters << " password-from=" << encode(password.Path());
			// SPDX-SnippetEnd
			if (!copy.path.IsEmpty())
				parameters << " path=" << encode(copy.path);
			if (!copy.user.IsEmpty())
				parameters << " user=" << encode(copy.user);
			if (!copy.domain.IsEmpty())
				parameters << " domain=" << encode(copy.domain);
			if (copy.readOnly)
				parameters << " ro";
			if (copy.encrypt)
				parameters << " encrypt";
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Only the owner gets in, and the password is theirs (root
			// services audit R11).
			struct passwd* entry = getpwuid(copy.owner);
			parameters << " owner=" << (uint32)copy.owner << ":"
				<< (uint32)(entry != NULL ? entry->pw_gid : copy.owner);
			// SPDX-SnippetEnd

			dev_t volume = fs_mount_volume(mountPoint.String(), NULL,
				"userlandfs", copy.readOnly ? B_MOUNT_READ_ONLY : 0,
				parameters.String());

			if (volume < 0) {
				error = volume;
				rmdir(mountPoint.String());
			}
		}

		syslog(error == B_OK ? LOG_INFO : LOG_ERR,
			"mount_server: share \"%s\" (//%s/%s): %s\n", copy.name.String(),
			copy.server.String(), copy.share.String(),
			error == B_OK ? "mounted" : strerror(error));
	}

	locker.Lock();

	share = _ShareFor(id);
	if (share == NULL)
		return error;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (share->releases != copy.releases) {
		// they logged out meanwhile
		locker.Unlock();
		if (error == B_OK)
			_Unmount(id, true);
		return B_CANCELED;
	}
	// SPDX-SnippetEnd

	share->error = error;
	share->mounted = error == B_OK;

	if (error == B_OK) {
		share->wanted = true;
		share->nextTry = 0;
		share->retryDelay = kFirstRetryDelay;
		return B_OK;
	}

	if (byUser) {
		// they know, and will try again themselves
		share->wanted = false;
		return error;
	}

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!share->wanted) {
		// they are logging out, or do not want it anymore
		return error;
	}
	// SPDX-SnippetEnd

	if (_IsWorthTryingAgain(error)) {
		share->nextTry = system_time() + share->retryDelay;
		share->retryDelay = min_c(share->retryDelay * 2, kMaxRetryDelay);
	} else {
		share->wanted = false;
		_Notify(copy, error);
	}

	return error;
}


status_t
NetworkShares::_Unmount(int32 id, bool force)
{
	AutoLocker<BLocker> locker(fLock);

	Share* share = _ShareFor(id);
	if (share == NULL)
		return B_ENTRY_NOT_FOUND;

	share->wanted = false;
	share->mounted = false;
	share->nextTry = 0;

	const Share copy = *share;
	locker.Unlock();

	dev_t device;
	BString mountPoint;
	if (!_FindVolume(copy, device, mountPoint))
		return B_OK;

	status_t error = B_OK;
	if (fs_unmount_volume(mountPoint.String(), force ? B_FORCE_UNMOUNT : 0)
			!= B_OK) {
		error = errno;
	}

	if (error == B_OK) {
		// the directory was made for it
		rmdir(mountPoint.String());
	}

	return error;
}


//	#pragma mark - helpers


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Looks for the volume that \a share is mounted as. The mount server may
	have been started anew since it mounted it, so this goes by what is
	mounted in the share's folder.
*/
/*static*/ bool
NetworkShares::_FindVolume(const Share& share, dev_t& _device,
	BString& _mountPoint)
{
	if (share.owner == kNoOwner)
		return false;

	_mountPoint = _MountPointFor(share);
	_device = mounted_device(_mountPoint.String()
		+ strlen(kNetworkShareFolder) + 1);
	return _device >= 0;
}


/*!	Takes the volume away when its server is gone, as when Log out stopped it
	before it was unmounted. Returns whether it did.
*/
/*static*/ bool
NetworkShares::_RemoveDeadVolume(const Share& share, dev_t device,
	const BString& mountPoint)
{
	// smbfs always says that it is a share, the kernel's stand-in does not
	fs_info info;
	if (fs_stat_dev(device, &info) != B_OK
		|| (info.flags & B_FS_IS_SHARED) != 0) {
		return false;
	}

	syslog(LOG_NOTICE, "mount_server: the server of share %" B_PRId32
		" is gone, mounting it anew", share.id);
	return fs_unmount_volume(mountPoint.String(), B_FORCE_UNMOUNT) == B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Makes the directory to mount \a share at: "<owner>-<id>" in
	kNetworkShareFolder, a folder of uid 0 that others can look into but not
	change, so nobody can put a link in its place. The mount point is the
	owner's, mode 0700, and smbfs lets only the owner in (root services audit
	R11). The volume shows up in Tracker by its name either way.
*/
/*static*/ status_t
NetworkShares::_CreateMountPoint(const Share& share, BString& _path)
{
	status_t error = make_network_share_folder();
	if (error != B_OK)
		return error;

	const BString path = _MountPointFor(share);
	if (mkdir(path.String(), 0700) != 0) {
		if (errno != B_FILE_EXISTS)
			return errno;
		// one that was left over will do, if it is an empty folder
		struct stat st;
		if (lstat(path.String(), &st) != 0 || !S_ISDIR(st.st_mode)
			|| BDirectory(path.String()).CountEntries() != 0) {
			return B_FILE_EXISTS;
		}
	}
	struct passwd* entry = getpwuid(share.owner);
	if (chown(path.String(), share.owner,
			entry != NULL ? entry->pw_gid : share.owner) != 0
		|| chmod(path.String(), 0700) != 0) {
		error = errno;
		rmdir(path.String());
		return error;
	}
	_path = path;
	return B_OK;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Whether \a sender may see and use \a share: their own, and for an
	administrator one from before shares had an owner. uid 0 may use all.
*/
/*static*/ bool
NetworkShares::_MayUse(const Share& share, uid_t sender, bool elevated)
{
	return sender == 0 || share.owner == sender
		|| (share.owner == kNoOwner && elevated);
}


/*static*/ BString
NetworkShares::_MountPointFor(const Share& share)
{
	BString path;
	path.SetToFormat("%s/%" B_PRIu32 "-%" B_PRId32, kNetworkShareFolder,
		(uint32)share.owner, share.id);
	return path;
}


/*static*/ BPrivate::network_share_address
NetworkShares::_AddressOf(const Share& share)
{
	BPrivate::network_share_address address;
	address.server = share.server.String();
	address.share = share.share.String();
	address.path = share.path.String();
	address.name = share.name.String();
	address.user = share.user.String();
	address.domain = share.domain.String();
	return address;
}
// SPDX-SnippetEnd


/*!	Whether \a error is one that goes away by itself: the network not being
	there yet, the server not being up. The wrong password is not.
*/
/*static*/ bool
NetworkShares::_IsWorthTryingAgain(status_t error)
{
	switch (error) {
		case B_PERMISSION_DENIED:
		case B_NOT_ALLOWED:
		case B_ENTRY_NOT_FOUND:
		case B_NOT_A_DIRECTORY:
		case B_BAD_VALUE:
		case B_NO_MEMORY:
		case B_FILE_EXISTS:
		case B_DEVICE_NOT_FOUND:
			// userlandfs or smbfs are not installed
		case B_NAME_NOT_FOUND:
			return false;
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case EBADMSG:
		case B_CANCELED:
			// the password was not in the key store, or not allowed out
			return false;
		// SPDX-SnippetEnd
	}

	return true;
}


/*static*/ void
NetworkShares::_Notify(const Share& share, status_t error)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// It appears on the desktop that is shown. What shares someone else has
	// is not for the person there (#5151).
	BString login;
	struct passwd* shown = NULL;
	if (r5_admin_active_session(login) == B_OK)
		shown = getpwnam(login.String());
	if (shown == NULL || shown->pw_uid != share.owner)
		return;
	// SPDX-SnippetEnd

	BString content;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	const char* reason = strerror(error);
	if (error == B_PERMISSION_DENIED) {
		reason = B_TRANSLATE("The server did not accept the user name or the "
			"password.");
	} else if (error == EBADMSG) {
		reason = B_TRANSLATE("The answers are not signed correctly. They may "
			"not come from the server itself.");
	} else if (error == B_CANCELED) {
		reason = B_TRANSLATE("The password could not be read from your key "
			"store. Enter it again in Network shares.");
	}
	content.SetToFormat(B_TRANSLATE("\"%s\" on %s could not be mounted: %s"),
		share.name.String(), share.server.String(), reason);
	// SPDX-SnippetEnd

	BNotification notification(B_ERROR_NOTIFICATION);
	notification.SetGroup(B_TRANSLATE("Network shares"));
	notification.SetTitle(share.name);
	notification.SetContent(content);
	notification.SetMessageID(BString("network-share-") << share.id);
	notification.Send();
}
