/*
 * Copyright 2002-2013, Haiku Inc.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Ingo Weinhold (bonefish@users.sf.net)
 *		Tyler Dauwalder
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


#include "MIMEManager.h"

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// TEMPORARY (#4984, lead runs W and Y): remove before merge.
#include <OS.h>
#include <string.h>
#include <syslog.h>
// SPDX-SnippetEnd
#include <string>

#include <Bitmap.h>
#include <Message.h>
#include <Messenger.h>
#include <Path.h>
#include <RegistrarDefs.h>
#include <String.h>
#include <TypeConstants.h>

#include <mime/AppMetaMimeCreator.h>
#include <mime/database_support.h>
#include <mime/MimeSnifferAddonManager.h>
#include <mime/TextSnifferAddon.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <MessengerPrivate.h>
#include <MimeType.h>
#include <mime/MimeRequest.h>

#include "Registrar.h"
// SPDX-SnippetEnd
#include "CreateAppMetaMimeThread.h"
#include "MessageDeliverer.h"
#include "UpdateMimeInfoThread.h"


using namespace std;
using namespace BPrivate;
using BPrivate::Storage::Mime::MimeSnifferAddonManager;
using BPrivate::Storage::Mime::TextSnifferAddon;


/*!	\class MIMEManager
	\brief MIMEManager handles communication between BMimeType and the system-wide
	MimeDatabase object for BMimeType's write and non-atomic read functions.

*/


static MimeSnifferAddonManager*
init_mime_sniffer_add_on_manager()
{
	if (MimeSnifferAddonManager::CreateDefault() != B_OK)
		return NULL;

	MimeSnifferAddonManager* manager = MimeSnifferAddonManager::Default();
	manager->AddMimeSnifferAddon(new(nothrow) TextSnifferAddon(
		BPrivate::Storage::Mime::default_database_location()));
	return manager;
}


class MIMEManager::DatabaseLocker
	: public BPrivate::Storage::Mime::MimeEntryProcessor::DatabaseLocker {
public:
	DatabaseLocker(MIMEManager* manager)
		:
		fManager(manager)
	{
	}

	virtual bool Lock()
	{
		return fManager->Lock();
	}

	virtual void Unlock()
	{
		fManager->Unlock();
	}

private:
	MIMEManager*	fManager;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	Root services audit R9 (9 Dec 2026). The database of one account that
	is not uid 0, read only: that account's program writes it itself
	(<mime/MimeRequest.h>), and the registrar answers the questions that
	need the whole database (installed types, supporting apps, sniffing)
	from it.
*/
struct MIMEManager::UserDatabase {
	UserDatabase(uid_t uid, MIMEManager* manager)
		:
		location(),
		database(NULL)
	{
		if (BPrivate::Storage::Mime::fill_user_database_location(&location,
				uid) == B_OK) {
			database = new(std::nothrow) BPrivate::Storage::Mime::Database(
				&location, MimeSnifferAddonManager::Default(), manager);
		}
	}

	~UserDatabase()
	{
		delete database;
	}

	BPrivate::Storage::Mime::DatabaseLocation	location;
	BPrivate::Storage::Mime::Database*			database;
};
// SPDX-SnippetEnd


/*!	\brief Creates and initializes a MIMEManager.
*/
MIMEManager::MIMEManager()
	:
	BLooper("main_mime"),
	fDatabase(BPrivate::Storage::Mime::default_database_location(),
		init_mime_sniffer_add_on_manager(), this),
	fDatabaseLocker(new(std::nothrow) DatabaseLocker(this)),
	fThreadManager()
{
	AddHandler(&fThreadManager);
}


/*!	\brief Frees all resources associate with this object.
*/
MIMEManager::~MIMEManager()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	for (std::map<uid_t, UserDatabase*>::iterator it = fUserDatabases.begin();
			it != fUserDatabases.end(); it++) {
		delete it->second;
	}
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//!	The uid the kernel named for \a message; false (and refused) without.
bool
MIMEManager::_Sender(BMessage* message, uid_t& uid)
{
	if (Registrar::VerifiedSenderUID(message, &uid))
		return true;
	_Reply(message, B_NOT_ALLOWED);
	return false;
}


/*!	A notice from the registrar (uid 0) goes only to a program of \a uid.
	The owner is the team that owns the messenger's port: the team in a
	BMessenger is the sender's own word.
*/
static bool
watcher_owned_by(const BMessenger& target, uid_t uid)
{
	BMessenger copy(target);
	port_info portInfo;
	team_info teamInfo;
	return get_port_info(BMessenger::Private(copy).Port(), &portInfo) == B_OK
		&& get_team_info(portInfo.team, &teamInfo) == B_OK
		&& teamInfo.uid == uid;
}


BPrivate::Storage::Mime::Database*
MIMEManager::_DatabaseFor(uid_t uid)
{
	if (uid == 0)
		return &fDatabase;

	std::map<uid_t, UserDatabase*>::iterator found = fUserDatabases.find(uid);
	if (found != fUserDatabases.end())
		return found->second->database;

	UserDatabase* user = new(std::nothrow) UserDatabase(uid, this);
	if (user == NULL)
		return NULL;
	if (user->database == NULL || user->database->InitCheck() != B_OK) {
		delete user;
		return NULL;
	}
	fUserDatabases[uid] = user;
	return user->database;
}


/*!	A program of \a uid changed its own database itself and says so: what
	the registrar keeps for that account is read again when next needed,
	and the notices the change caused go to that account's watchers. Only
	B_META_MIME_CHANGED notices, at most 64.
*/
void
MIMEManager::_Refresh(uid_t uid, BMessage* message)
{
	std::map<uid_t, UserDatabase*>::iterator found = fUserDatabases.find(uid);
	if (found != fUserDatabases.end()) {
		delete found->second;
		fUserDatabases.erase(found);
	}

	std::map<uid_t, std::vector<BMessenger> >::iterator watchers
		= fUserWatchers.find(uid);
	// TEMPORARY (#4984, lead run W): remove before merge.
	{
		type_code noticeType;
		int32 noticeCount = 0;
		message->GetInfo("r5:notice", &noticeType, &noticeCount);
		debug_printf("r5-ext-debug: registrar applied uid=%d notices=%"
			B_PRId32 " watchers=%d\n", (int)uid, noticeCount,
			watchers != fUserWatchers.end() ? (int)watchers->second.size() : -1);
	}
	if (watchers != fUserWatchers.end()) {
		BMessage notice;
		for (int32 i = 0; i < 64
				&& message->FindMessage("r5:notice", i, &notice) == B_OK; i++) {
			if (notice.what != B_META_MIME_CHANGED)
				continue;
			for (size_t j = 0; j < watchers->second.size(); j++) {
				// A port can end and its number go to another team.
				if (watcher_owned_by(watchers->second[j], uid)) {
					status_t sent = Notify(&notice, watchers->second[j]);
					// TEMPORARY (#4984, lead run Y): remove before merge.
					debug_printf("r5-ext-debug: registrar notice to watcher "
						"%d: %s\n", (int)j, strerror(sent));
				} else {
					// TEMPORARY (#4984, lead run Y): remove before merge.
					debug_printf("r5-ext-debug: registrar watcher %d not "
						"owned by uid %d\n", (int)j, (int)uid);
				}
			}
		}
	}

	_Reply(message, message->GetInt32("r5:result", B_OK));
}


void
MIMEManager::_Reply(BMessage* message, status_t result)
{
	BMessage reply(B_REG_RESULT);
	reply.AddInt32("result", result);
	message->SendReply(&reply, this);
}
// SPDX-SnippetEnd


/*!	\brief Overrides the super class version to handle the MIME specific
		   messages.
	\param message The message to be handled
*/
void
MIMEManager::MessageReceived(BMessage *message)
{
	BMessage reply;
	status_t err;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Root services audit R9 (9 Dec 2026). The MIME port is behind the
	// registrar's proxy: every request carries the uid the kernel named.
	// uid 0 uses root's own database, as before. Any other account changes
	// its own database in its own program (<mime/MimeRequest.h>) and only
	// tells the registrar ("r5:applied"); a change it asks the registrar
	// to make is refused. Its questions are answered from its own database.
	uid_t senderUid = 0;
	BPrivate::Storage::Mime::Database* database = &fDatabase;
	switch (message->what) {
		case B_REG_MIME_SET_PARAM:
		case B_REG_MIME_DELETE_PARAM:
		case B_REG_MIME_START_WATCHING:
		case B_REG_MIME_STOP_WATCHING:
		case B_REG_MIME_INSTALL:
		case B_REG_MIME_DELETE:
		case B_REG_MIME_GET_INSTALLED_TYPES:
		case B_REG_MIME_GET_INSTALLED_SUPERTYPES:
		case B_REG_MIME_GET_SUPPORTING_APPS:
		case B_REG_MIME_GET_ASSOCIATED_TYPES:
		case B_REG_MIME_SNIFF:
		case B_REG_MIME_CREATE_APP_META_MIME:
		case B_REG_MIME_UPDATE_MIME_INFO:
			// TEMPORARY (#4984, lead run Y): remove before merge. debug_printf goes
			// to the serial port; the registrar's syslog() needs the launch_daemon.
			if (BPrivate::Storage::Mime::is_mime_change_request(message->what)
				|| message->what == B_REG_MIME_START_WATCHING) {
				uid_t probe = 0;
				bool verified = Registrar::VerifiedSenderUID(message, &probe);
				debug_printf("r5-ext-debug: registrar what=0x%08" B_PRIx32
					" stamped=%d verified=%d uid=%d applied=%d\n",
					message->what, (int)message->HasInt32("_r5_sender_uid"),
					(int)verified, (int)probe,
					(int)message->GetBool("r5:applied"));
			}
			if (!_Sender(message, senderUid))
				return;
			if (senderUid == 0) {
				// A change to the system's types (a package, mimeset as
				// root) also changes what every account sees.
				if (BPrivate::Storage::Mime::is_mime_change_request(
						message->what)) {
					for (std::map<uid_t, UserDatabase*>::iterator it
							= fUserDatabases.begin();
							it != fUserDatabases.end(); it++) {
						delete it->second;
					}
					fUserDatabases.clear();
				}
				break;
			}
			if (BPrivate::Storage::Mime::is_mime_change_request(
					message->what)) {
				if (message->GetBool("r5:applied"))
					_Refresh(senderUid, message);
				else
					_Reply(message, B_NOT_ALLOWED);
				return;
			}
			if (message->what == B_REG_MIME_START_WATCHING
				|| message->what == B_REG_MIME_STOP_WATCHING) {
				BMessenger target;
				err = message->FindMessenger("target", &target);
				if (err == B_OK && !target.IsValid())
					err = B_BAD_VALUE;
				// Audit R9 review: only a program of the same account,
				// or the registrar would send notices to anyone's port.
				if (err == B_OK
					&& message->what == B_REG_MIME_START_WATCHING
					&& !watcher_owned_by(target, senderUid)) {
					err = B_NOT_ALLOWED;
				}
				if (err == B_OK) {
					std::vector<BMessenger>& list = fUserWatchers[senderUid];
					// Programs that ended without stopping.
					for (size_t i = list.size(); i-- > 0;) {
						if (!list[i].IsValid())
							list.erase(list.begin() + i);
					}
					std::vector<BMessenger>::iterator it = list.begin();
					while (it != list.end() && *it != target)
						it++;
					if (message->what == B_REG_MIME_START_WATCHING) {
						if (it == list.end())
							list.push_back(target);
					} else if (it != list.end())
						list.erase(it);
					else
						err = B_ENTRY_NOT_FOUND;
				}
				_Reply(message, err);
				return;
			}
			// Sniffing a file reads it: the program does that itself.
			if (message->what == B_REG_MIME_SNIFF
				&& message->HasRef("file ref")) {
				_Reply(message, B_NOT_ALLOWED);
				return;
			}
			database = _DatabaseFor(senderUid);
			if (database == NULL) {
				_Reply(message, B_NO_INIT);
				return;
			}
			break;
	}

// SPDX-SnippetEnd
	switch (message->what) {
		case B_REG_MIME_SET_PARAM:
			HandleSetParam(message);
			break;

		case B_REG_MIME_DELETE_PARAM:
			HandleDeleteParam(message);
			break;

		case B_REG_MIME_START_WATCHING:
		case B_REG_MIME_STOP_WATCHING:
		{
			BMessenger messenger;
			err = message->FindMessenger("target", &messenger);
			if (!err) {
				err = message->what == B_REG_MIME_START_WATCHING
					? fDatabase.StartWatching(messenger)
					: fDatabase.StopWatching(messenger);
			}

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_INSTALL:
		case B_REG_MIME_DELETE:
		{
			const char *type;
			err = message->FindString("type", &type);
			if (!err)
				err = message->what == B_REG_MIME_INSTALL
					? fDatabase.Install(type) : fDatabase.Delete(type);

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_GET_INSTALLED_TYPES:
		{
			const char *supertype;
			err = message->FindString("supertype", &supertype);
			if (err == B_NAME_NOT_FOUND)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				err = database->GetInstalledTypes(&reply);
// SPDX-SnippetEnd
			else if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				err = database->GetInstalledTypes(supertype, &reply);
// SPDX-SnippetEnd

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_GET_INSTALLED_SUPERTYPES:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			err = database->GetInstalledSupertypes(&reply);
// SPDX-SnippetEnd

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_GET_SUPPORTING_APPS:
		{
			const char *type;
			err = message->FindString("type", &type);
			if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				err = database->GetSupportingApps(type, &reply);
// SPDX-SnippetEnd

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_GET_ASSOCIATED_TYPES:
		{
			const char *extension;
			err = message->FindString("extension", &extension);
			if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				err = database->GetAssociatedTypes(extension, &reply);
// SPDX-SnippetEnd

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_SNIFF:
		{
			BString str;
			entry_ref ref;
			const char *filename;
			err = message->FindString("filename", &filename);
			if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
				err = database->GuessMimeType(filename, &str);
// SPDX-SnippetEnd
			else if (err == B_NAME_NOT_FOUND) {
				err = message->FindRef("file ref", &ref);
				if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					err = database->GuessMimeType(&ref, &str);
// SPDX-SnippetEnd
				else if (err == B_NAME_NOT_FOUND) {
					const void *data;
					ssize_t dataSize;
					err = message->FindData("data", B_RAW_TYPE, &data,
						&dataSize);
					if (!err)
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
						err = database->GuessMimeType(data, dataSize, &str);
// SPDX-SnippetEnd
				}
			}
			if (!err)
				err = reply.AddString("mime type", str);

			reply.what = B_REG_RESULT;
			reply.AddInt32("result", err);
			message->SendReply(&reply, this);
			break;
		}

		case B_REG_MIME_CREATE_APP_META_MIME:
		case B_REG_MIME_UPDATE_MIME_INFO:
		{
			using BPrivate::Storage::Mime::MimeUpdateThread;
			using BPrivate::Storage::Mime::CreateAppMetaMimeThread;
			using BPrivate::Storage::Mime::UpdateMimeInfoThread;

			entry_ref root;
			bool recursive;
			bool synchronous = false;
			int32 force;

			MimeUpdateThread *thread = NULL;

			status_t threadStatus = B_NO_INIT;
			bool messageIsDetached = false;
			bool stillOwnsThread = true;

			// Gather our arguments
			err = message->FindRef("entry", &root);
			if (!err)
				err = message->FindBool("recursive", &recursive);
			if (!err)
				err = message->FindBool("synchronous", &synchronous);
			if (!err)
				err = message->FindInt32("force", &force);

			// Detach the message for synchronous calls
			if (!err && synchronous) {
				DetachCurrentMessage();
				messageIsDetached = true;
			}

			// Create the appropriate flavor of mime update thread
			if (!err) {
				switch (message->what) {
					case B_REG_MIME_CREATE_APP_META_MIME:
						thread = new(nothrow) CreateAppMetaMimeThread(
							synchronous ? "create_app_meta_mime (s)"
								: "create_app_meta_mime (a)",
							B_NORMAL_PRIORITY + 1, &fDatabase, fDatabaseLocker,
							BMessenger(&fThreadManager), &root, recursive,
							force, synchronous ? message : NULL);
						break;

					case B_REG_MIME_UPDATE_MIME_INFO:
						thread = new(nothrow) UpdateMimeInfoThread(synchronous
								? "update_mime_info (s)"
								: "update_mime_info (a)",
							B_NORMAL_PRIORITY + 1, &fDatabase, fDatabaseLocker,
							BMessenger(&fThreadManager), &root, recursive,
							force, synchronous ? message : NULL);
						break;

					default:
						err = B_BAD_VALUE;
						break;
				}
			}
			if (!err)
				err = thread ? B_OK : B_NO_MEMORY;
			if (!err)
				err = threadStatus = thread->InitCheck();

			// Launch the thread
			if (!err) {
				err = fThreadManager.LaunchThread(thread);
				if (!err) {
					stillOwnsThread = false;
				}
			}

			// If something went wrong, we need to notify the sender regardless. However,
			// if this is a synchronous call, we've already detached the message, and must
			// be careful that it gets deleted once and only once. Thus, if the MimeUpdateThread
			// object was created successfully, we don't need to delete the message, as that
			// object has assumed control of it. Otherwise, we are still responsible.
			if (err || !synchronous) {
				// Send the reply
				reply.what = B_REG_RESULT;
				reply.AddInt32("result", err);
				message->SendReply(&reply, this);
			}
			// Delete the message if necessary
			if (messageIsDetached && threadStatus != B_OK)
				delete message;
			// Delete the thread if necessary
			if (stillOwnsThread)
				delete thread;
			break;
		}

		default:
			printf("MIMEMan: msg->what == %" B_PRIx32 " (%.4s)\n",
				message->what, (char*)&(message->what));
			BLooper::MessageReceived(message);
			break;
	}
}


status_t
MIMEManager::Notify(BMessage* message, const BMessenger& target)
{
	return MessageDeliverer::Default()->DeliverMessage(message, target);
}


//! Handles all B_REG_MIME_SET_PARAM messages
void
MIMEManager::HandleSetParam(BMessage *message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// The decoding is shared with libbe (<mime/MimeRequest.h>).
	status_t err = BPrivate::Storage::Mime::apply_set_param(fDatabase,
		*message);
// SPDX-SnippetEnd

	BMessage reply(B_REG_RESULT);
	reply.AddInt32("result", err);
	message->SendReply(&reply, this);
}


//! Handles all B_REG_MIME_SET_PARAM messages
void
MIMEManager::HandleDeleteParam(BMessage *message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t err = BPrivate::Storage::Mime::apply_delete_param(fDatabase,
		*message);
// SPDX-SnippetEnd

	BMessage reply(B_REG_RESULT);
	reply.AddInt32("result", err);
	message->SendReply(&reply, this);
}

