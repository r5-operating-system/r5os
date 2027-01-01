/*
 * Copyright 2012, Michael Lotz, mmlr@mlotz.ch. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */


#include "KeyStoreServer.h"

#include "AppAccessRequestWindow.h"
#include "KeyRequestWindow.h"
#include "Keyring.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include "KeyStoreCrypto.h"
#include "OldKeyStoreWindow.h"
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include "KeyStoreFormat.h"
// SPDX-SnippetEnd

#include <KeyStoreDefs.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <Alert.h>
#include <DataIO.h>
#include <MessagePrivate.h>
#include <MessengerPrivate.h>
#include <RosterPrivate.h>
#include <syscalls.h>
#include <fcntl.h>
// SPDX-SnippetEnd
#include <Directory.h>
#include <Entry.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Roster.h>
#include <String.h>

#include <new>

#include <stdio.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <syslog.h>
#include <unistd.h>
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <OS.h>
#include <SHA256.h>
#include <errno.h>
// SPDX-SnippetEnd


using namespace BPrivate;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
using namespace BSecurityKit;

static const char* kLoginAppSignature = "application/x-vnd.Haiku-Login";
static const uint32 kMsgShowOldKeyStorePrompt = 'r5OP';
static const uint32 kMsgShowMissingProtectorAlert = 'r5MP';
static const uint32 kMsgShowLockedAlert = 'r5LA';


// The three alert messages above are only taken from this team, by its
// token (r5_admin_mark_local()); !IsSourceRemote() trusted the reply
// address, which the sender chooses.
static void
post_local(BLooper* looper, uint32 what)
{
	BMessage message(what);
	r5_admin_mark_local(&message);
	looper->PostMessage(&message);
}


// SPDX-SnippetEnd


static const char* kMasterKeyringName = "Master";
static const char* kKeyringKeysIdentifier = "Keyrings";

static const uint32 kKeyStoreFormatVersion = 1;

static const uint32 kFlagGetKey						= 0x0001;
static const uint32 kFlagEnumerateKeys				= 0x0002;
static const uint32 kFlagAddKey						= 0x0004;
static const uint32 kFlagRemoveKey					= 0x0008;
static const uint32 kFlagAddKeyring					= 0x0010;
static const uint32 kFlagRemoveKeyring				= 0x0020;
static const uint32 kFlagEnumerateKeyrings			= 0x0040;
static const uint32 kFlagSetUnlockKey				= 0x0080;
static const uint32 kFlagRemoveUnlockKey			= 0x0100;
static const uint32 kFlagAddKeyringsToMaster		= 0x0200;
static const uint32 kFlagRemoveKeyringsFromMaster	= 0x0400;
static const uint32 kFlagEnumerateMasterKeyrings	= 0x0800;
static const uint32 kFlagQueryLockState				= 0x1000;
static const uint32 kFlagLockKeyring				= 0x2000;
static const uint32 kFlagEnumerateApplications		= 0x4000;
static const uint32 kFlagRemoveApplications			= 0x8000;

static const uint32 kDefaultAppFlags = kFlagGetKey | kFlagEnumerateKeys
	| kFlagAddKey | kFlagRemoveKey | kFlagAddKeyring | kFlagRemoveKeyring
	| kFlagEnumerateKeyrings | kFlagSetUnlockKey | kFlagRemoveUnlockKey
	| kFlagAddKeyringsToMaster | kFlagRemoveKeyringsFromMaster
	| kFlagEnumerateMasterKeyrings | kFlagQueryLockState | kFlagLockKeyring
	| kFlagEnumerateApplications | kFlagRemoveApplications;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// A program that signs somebody in reads a key and then saves one. That is one
// question (owner, 1 Jan 2027, #6429). Everything else is asked on its own.
static const uint32 kFlagsReadAndSave = kFlagGetKey | kFlagAddKey;

// "Allow once" answers for both. This is how long the second one may take.
static const bigtime_t kAllowOnceTime = 60 * 1000000LL;
// SPDX-SnippetEnd


KeyStoreServer::KeyStoreServer()
	:
	BApplication(kKeyStoreServerSignature),
	fMasterKeyring(NULL),
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	fKeyrings(20),
	fOnceFlags(0),
	fOnceTeam(-1),
	fOnceUntil(0),
	fAdminPort(-1),
	fPublicPort(-1),
	fProxyThread(-1),
	fStoreUnlocked(false),
	fMemoryOnly(false)
{
	memset(fKeyStoreId, 0, sizeof(fKeyStoreId));
	memset(fProxySecret, 0, sizeof(fProxySecret));

	BPath path;
	if (find_directory(B_USER_SETTINGS_DIRECTORY, &path) != B_OK)
		return;

	BDirectory settingsDir(path.Path());
	path.Append("system");
	if (!settingsDir.Contains(path.Path()))
		settingsDir.CreateDirectory(path.Path(), NULL);

	settingsDir.SetTo(path.Path());
	path.Append("keystore");
	if (!settingsDir.Contains(path.Path()))
		settingsDir.CreateDirectory(path.Path(), NULL);
	chmod(path.Path(), 0700);

	fKeyStoreDir = path.Path();
	fDatabasePath.SetToFormat("%s/%s", fKeyStoreDir.String(),
		kR5KSDatabaseFile);
	fProtectorsPath.SetToFormat("%s/%s", fKeyStoreDir.String(),
		kR5KSProtectorsFile);
	fOldDatabasePath.SetToFormat("%s/%s", fKeyStoreDir.String(),
		kR5KSOldDatabaseFile);
	fOldProtectorsPath.SetToFormat("%s/%s", fKeyStoreDir.String(),
		kR5KSOldProtectorsFile);

	// Stay locked until Login hands a derived key over the admin port.
	// Nothing is read or written in plaintext while locked (autologin / live).
	if (r5_admin_port_start("r5 keystore admin", &KeyStoreServer::_AdminRequest,
			this, &fAdminPort) != B_OK) {
		fAdminPort = -1;
		syslog(LOG_ERR, "keystore_server: failed to start admin port");
	}

	// Fast user switching: advertise a public proxy port to be_roster that
	// stamps each incoming message with the kernel-verified sender uid and
	// team (get_port_message_info_etc) and a per-process secret, so
	// _ResolveCallingApp() never trusts message.ReturnAddress().
	bool seeded = false;
	int urand = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
	if (urand >= 0) {
		ssize_t got = read(urand, fProxySecret, sizeof(fProxySecret));
		close(urand);
		seeded = (got == (ssize_t)sizeof(fProxySecret));
	}
	for (int32 attempt = 0; !seeded && attempt < 50; attempt++) {
		// Accounts and privilege audit P22 (9 Dec 2026, R5 Operating
		// System Contributors): the fallback was the time and the
		// thread id, which can be guessed. /dev/urandom is asked
		// again for five seconds; without it the secret stays all
		// zero, which the check refuses (fail closed).
		snooze(100000);
		int retry = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
		if (retry >= 0) {
			seeded = read(retry, fProxySecret, sizeof(fProxySecret))
				== (ssize_t)sizeof(fProxySecret);
			close(retry);
		}
	}
	if (!seeded) {
		memset(fProxySecret, 0, sizeof(fProxySecret));
		syslog(LOG_CRIT, "keystore_server: no random numbers, verified senders refused");
	}
	fPublicPort = create_port(B_LOOPER_PORT_DEFAULT_CAPACITY,
		"keystore_server_public");
	if (fPublicPort >= 0) {
		app_info selfInfo;
		if (be_roster->GetRunningAppInfo(Team(), &selfInfo) == B_OK) {
			BRoster::Private rosterPrivate;
			rosterPrivate.RemoveApp(Team());
			rosterPrivate.AddApplication(kKeyStoreServerSignature,
				&selfInfo.ref, selfInfo.flags, Team(), Thread(), fPublicPort,
				true, NULL, NULL);
		}
		fProxyThread = spawn_thread(&_PortProxyThread, "keystore port proxy",
			B_NORMAL_PRIORITY, this);
		if (fProxyThread >= 0)
			resume_thread(fProxyThread);
	}
}
// SPDX-SnippetEnd


KeyStoreServer::~KeyStoreServer()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (fPublicPort >= 0) {
		delete_port(fPublicPort);
		fPublicPort = -1;
	}
	if (fProxyThread >= 0) {
		status_t threadStatus;
		wait_for_thread(fProxyThread, &threadStatus);
		fProxyThread = -1;
	}
	if (fAdminPort >= 0) {
		r5_admin_port_stop(fAdminPort);
		fAdminPort = -1;
	}
	_LockStore();
// SPDX-SnippetEnd
}


void
KeyStoreServer::MessageReceived(BMessage* message)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (message->what == R5_ADMIN_PORT_REQUEST) {
		r5_admin_port_reply(message, fAdminPort);
		return;
	}
	if (message->what == kMsgShowOldKeyStorePrompt) {
		if (r5_admin_is_local(message) && fStoreUnlocked && _HasOldKeyStore())
			(new OldKeyStoreWindow(this))->Show();
		return;
	}
	if (message->what == kMsgShowMissingProtectorAlert) {
		if (r5_admin_is_local(message)) {
			BAlert* alert = new BAlert("Key store",
				"Your key store protector file was missing. The previous "
				"encrypted database was kept as a backup and a new empty "
				"key store was created.",
				"OK", NULL, NULL, B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
		}
		return;
	}
	if (message->what == kMsgShowLockedAlert) {
		const char* text = message->GetString("text", NULL);
		if (r5_admin_is_local(message) && text != NULL) {
			BAlert* alert = new BAlert("Key store", text, "OK", NULL, NULL,
				B_WIDTH_AS_USUAL, B_WARNING_ALERT);
			alert->SetFlags(alert->Flags() | B_CLOSE_ON_ESCAPE);
			alert->Go(NULL);
		}
		return;
	}
// SPDX-SnippetEnd

	BMessage reply;
	status_t result = B_UNSUPPORTED;
	app_info callingAppInfo;

	uint32 accessFlags = _AccessFlagsFor(message->what);
	if (accessFlags == 0)
		message->what = 0;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (message->what != 0 && !fStoreUnlocked) {
		// Locked key store (e.g. autologin / no password): refuse all BKeyStore
		// operations with a clear locked error and never write plaintext.
		if (message->IsSourceWaiting()) {
			reply.what = KEY_STORE_RESULT;
			reply.AddInt32("result", B_NOT_ALLOWED);
			message->SendReply(&reply);
		}
		// #4699: a key the request carried.
		r5_wipe_message_field(*message, "key");
		return;
	}
// SPDX-SnippetEnd

	if (message->what != 0) {
		result = _ResolveCallingApp(*message, callingAppInfo);
		if (result != B_OK)
			message->what = 0;
	}

	// Resolve the keyring for the relevant messages.
	Keyring* keyring = NULL;
	switch (message->what) {
		case KEY_STORE_GET_KEY:
		case KEY_STORE_GET_NEXT_KEY:
		case KEY_STORE_ADD_KEY:
		case KEY_STORE_REMOVE_KEY:
		case KEY_STORE_IS_KEYRING_UNLOCKED:
		case KEY_STORE_LOCK_KEYRING:
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case KEY_STORE_REMOVE_KEYRING:
		case KEY_STORE_GET_NEXT_KEYRING:
		// SPDX-SnippetEnd
		case KEY_STORE_SET_UNLOCK_KEY:
		case KEY_STORE_REMOVE_UNLOCK_KEY:
		case KEY_STORE_ADD_KEYRING_TO_MASTER:
		case KEY_STORE_REMOVE_KEYRING_FROM_MASTER:
		case KEY_STORE_GET_NEXT_APPLICATION:
		case KEY_STORE_REMOVE_APPLICATION:
		{
			BString keyringName;
			if (message->FindString("keyring", &keyringName) != B_OK)
				keyringName = "";
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			// Listing the keyrings is checked against the master keyring.
			if (message->what == KEY_STORE_GET_NEXT_KEYRING)
				keyringName = "";
			// SPDX-SnippetEnd

			keyring = _FindKeyring(keyringName);
			if (keyring == NULL) {
				result = B_BAD_VALUE;
				message->what = 0;
					// So that we don't do anything in the second switch.
				break;
			}

			switch (message->what) {
				case KEY_STORE_GET_KEY:
				case KEY_STORE_GET_NEXT_KEY:
				case KEY_STORE_ADD_KEY:
				case KEY_STORE_REMOVE_KEY:
				case KEY_STORE_SET_UNLOCK_KEY:
				case KEY_STORE_REMOVE_UNLOCK_KEY:
				case KEY_STORE_ADD_KEYRING_TO_MASTER:
				case KEY_STORE_GET_NEXT_APPLICATION:
				case KEY_STORE_REMOVE_APPLICATION:
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				// Accounts and privilege audit P14 (9 Dec 2026): removing a
				// keyring, taking it off the master keyring and listing the
				// keyrings asked nobody, so any program of the person could
				// delete every secret. They are now asked like the rest.
				case KEY_STORE_REMOVE_KEYRING:
				case KEY_STORE_REMOVE_KEYRING_FROM_MASTER:
				case KEY_STORE_GET_NEXT_KEYRING:
				// SPDX-SnippetEnd
				{
					// These need keyring access to do anything.
					while (!keyring->IsUnlocked()) {
						status_t unlockResult = _UnlockKeyring(*keyring);
						if (unlockResult != B_OK) {
							result = unlockResult;
							message->what = 0;
							break;
						}
					}
					// SPDX-SnippetBegin
					// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
					// SPDX-License-Identifier: MIT
					// Not unlocked: nothing to ask, nothing to do.
					if (message->what == 0)
						break;
					// SPDX-SnippetEnd

					status_t validateResult = _ValidateAppAccess(*keyring,
						callingAppInfo, accessFlags);
					if (validateResult != B_OK) {
						result = validateResult;
						message->what = 0;
						break;
					}

					break;
				}
				// SPDX-SnippetBegin
				// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
				// SPDX-License-Identifier: MIT
				case KEY_STORE_LOCK_KEYRING:
				{
					if (!keyring->IsUnlocked())
						break;
					status_t validateResult = _ValidateAppAccess(*keyring,
						callingAppInfo, accessFlags);
					if (validateResult != B_OK) {
						result = validateResult;
						message->what = 0;
					}
					break;
				}
				// SPDX-SnippetEnd
			}

			break;
		}
	}

	switch (message->what) {
		case KEY_STORE_GET_KEY:
		{
			BString identifier;
			if (message->FindString("identifier", &identifier) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			bool secondaryIdentifierOptional;
			if (message->FindBool("secondaryIdentifierOptional",
					&secondaryIdentifierOptional) != B_OK) {
				secondaryIdentifierOptional = false;
			}

			BString secondaryIdentifier;
			if (message->FindString("secondaryIdentifier",
					&secondaryIdentifier) != B_OK) {
				secondaryIdentifier = "";
				secondaryIdentifierOptional = true;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// #4699: the key goes into the reply as the application
			// flattened it, straight from secure memory, as its last field.
			KeyView key;
			result = keyring->FindKey(identifier, secondaryIdentifier,
				secondaryIdentifierOptional, &key);
			if (result == B_OK) {
				result = reply.AddData("key", B_MESSAGE_TYPE, key.flat,
					key.flatSize, false);
			}
// SPDX-SnippetEnd

			break;
		}

		case KEY_STORE_GET_NEXT_KEY:
		{
			BKeyType type;
			BKeyPurpose purpose;
			uint32 cookie;
			if (message->FindUInt32("type", (uint32*)&type) != B_OK
				|| message->FindUInt32("purpose", (uint32*)&purpose) != B_OK
				|| message->FindUInt32("cookie", &cookie) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			KeyView key;
			result = keyring->FindKey(type, purpose, cookie, key);
			if (result == B_OK) {
				cookie++;
				reply.AddUInt32("cookie", cookie);
				// #4699: last, so the reply does not grow after it.
				result = reply.AddData("key", B_MESSAGE_TYPE, key.flat,
					key.flatSize, false);
			}
// SPDX-SnippetEnd

			break;
		}

		case KEY_STORE_ADD_KEY:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// #4699: the key is kept as the application flattened it; only
			// its identifiers, type and purpose are read from it.
			const void* flatKey = NULL;
			ssize_t flatSize = 0;
			BString identifier;
			BString secondaryIdentifier;
			uint32 type;
			uint32 purpose;
			if (message->FindData("key", B_MESSAGE_TYPE, &flatKey, &flatSize)
					!= B_OK || flatSize <= 0
				|| r5_read_key_fields(flatKey, (size_t)flatSize, &identifier,
					&secondaryIdentifier, type, purpose) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			result = keyring->AddKey(identifier, secondaryIdentifier, type,
				purpose, flatKey, (size_t)flatSize);
// SPDX-SnippetEnd
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_REMOVE_KEY:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			const void* flatKey = NULL;
			ssize_t flatSize = 0;
			BString identifier;
			uint32 type;
			uint32 purpose;
			if (message->FindData("key", B_MESSAGE_TYPE, &flatKey, &flatSize)
					!= B_OK || flatSize <= 0
				|| r5_read_key_fields(flatKey, (size_t)flatSize, &identifier,
					NULL, type, purpose) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			result = keyring->RemoveKey(identifier, flatKey, (size_t)flatSize);
// SPDX-SnippetEnd
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_ADD_KEYRING:
		{
			BMessage keyMessage;
			BString keyring;
			if (message->FindString("keyring", &keyring) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			result = _AddKeyring(keyring);
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_REMOVE_KEYRING:
		{
			BString keyringName;
			if (message->FindString("keyring", &keyringName) != B_OK)
				keyringName = "";

			result = _RemoveKeyring(keyringName);
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_GET_NEXT_KEYRING:
		{
			uint32 cookie;
			if (message->FindUInt32("cookie", &cookie) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			keyring = fKeyrings.ItemAt(cookie);
			if (keyring == NULL) {
				result = B_ENTRY_NOT_FOUND;
				break;
			}

			cookie++;
			reply.AddUInt32("cookie", cookie);
			reply.AddString("keyring", keyring->Name());
			result = B_OK;
			break;
		}

		case KEY_STORE_IS_KEYRING_UNLOCKED:
		{
			reply.AddBool("unlocked", keyring->IsUnlocked());
			result = B_OK;
			break;
		}

		case KEY_STORE_LOCK_KEYRING:
		{
			keyring->Lock();
			result = B_OK;
			break;
		}

		case KEY_STORE_SET_UNLOCK_KEY:
		{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			const void* flatKey = NULL;
			ssize_t flatSize = 0;
			if (message->FindData("key", B_MESSAGE_TYPE, &flatKey, &flatSize)
					!= B_OK || flatSize <= 0) {
				result = B_BAD_VALUE;
				break;
			}

			result = keyring->SetUnlockKey(flatKey, (size_t)flatSize);
// SPDX-SnippetEnd
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			// TODO: Update the key in the master if this keyring was added.
			break;
		}

		case KEY_STORE_REMOVE_UNLOCK_KEY:
		{
			result = keyring->RemoveUnlockKey();
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_ADD_KEYRING_TO_MASTER:
		case KEY_STORE_REMOVE_KEYRING_FROM_MASTER:
		{
			// We also need access to the master keyring.
			while (!fMasterKeyring->IsUnlocked()) {
				status_t unlockResult = _UnlockKeyring(*fMasterKeyring);
				if (unlockResult != B_OK) {
					result = unlockResult;
					message->what = 0;
					break;
				}
			}

			if (message->what == 0)
				break;

			BString secondaryIdentifier = keyring->Name();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// #4699: the keyring's password key, relabelled in secure
			// memory, without RemoveName()/AddString() moving the password
			// around inside a BMessage.
			BSecureBuffer masterEntry;
			uint32 type = B_KEY_TYPE_GENERIC;
			uint32 purpose = B_KEY_PURPOSE_GENERIC;
			result = r5_retag_key(keyring->UnlockKey(), kKeyringKeysIdentifier,
				secondaryIdentifier, masterEntry);
			if (result == B_OK) {
				result = r5_read_key_fields(masterEntry.Data(),
					masterEntry.Size(), NULL, NULL, type, purpose);
			}
			if (result != B_OK)
				break;

			switch (message->what) {
				case KEY_STORE_ADD_KEYRING_TO_MASTER:
					result = fMasterKeyring->AddKey(kKeyringKeysIdentifier,
						secondaryIdentifier, type, purpose, masterEntry.Data(),
						masterEntry.Size());
					break;

				case KEY_STORE_REMOVE_KEYRING_FROM_MASTER:
					result = fMasterKeyring->RemoveKey(kKeyringKeysIdentifier,
						masterEntry.Data(), masterEntry.Size());
					break;
			}
// SPDX-SnippetEnd

			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case KEY_STORE_GET_NEXT_APPLICATION:
		{
			uint32 cookie;
			if (message->FindUInt32("cookie", &cookie) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			BString signature;
			BString path;
			result = keyring->GetNextApplication(cookie, signature, path);
			if (result != B_OK)
				break;

			reply.AddUInt32("cookie", cookie);
			reply.AddString("signature", signature);
			reply.AddString("path", path);
			result = B_OK;
			break;
		}

		case KEY_STORE_REMOVE_APPLICATION:
		{
			const char* signature = NULL;
			const char* path = NULL;

			if (message->FindString("signature", &signature) != B_OK) {
				result = B_BAD_VALUE;
				break;
			}

			if (message->FindString("path", &path) != B_OK)
				path = NULL;

			result = keyring->RemoveApplication(signature, path);
			if (result == B_OK)
				_WriteKeyStoreDatabase();

			break;
		}

		case 0:
		{
			// Just the error case from above.
			break;
		}

		default:
		{
			printf("unknown message received: %" B_PRIu32 " \"%.4s\"\n",
				message->what, (const char*)&message->what);
			break;
		}
	}

	if (message->IsSourceWaiting()) {
		if (result == B_OK)
			reply.what = KEY_STORE_SUCCESS;
		else {
			reply.what = KEY_STORE_RESULT;
			reply.AddInt32("result", result);
		}

		message->SendReply(&reply);
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the key in the reply and the one in the request, wiped where
	// they lie before the messages are freed. What libbe copied to send the
	// reply is outside the server's reach; the application has the key now.
	r5_wipe_message(reply);
	r5_wipe_message_field(*message, "key");
// SPDX-SnippetEnd
}


status_t
KeyStoreServer::_ReadKeyStoreDatabase()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fStoreUnlocked || fMasterKey.Size() != BSealedData::kKeySize)
		return B_NOT_ALLOWED;
	if (fMemoryOnly)
		return B_OK;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the store is opened into secure memory and read as records;
	// no BMessage holds its secrets.
	BSecureBuffer payload;
	uint32 version = 0;
	status_t result = R5KeyStoreCrypto::ReadEncryptedStore(
		fDatabasePath.String(), fKeyStoreId, fMasterKey, payload, &version);
	if (result != B_OK)
		return result;

	result = _LoadKeyrings(payload);
	payload.Clear();
	if (result != B_OK || version == kR5KSStoreFormatVersion)
		return result;

	// A store from before #4699 (format 2): converted once, now. The new
	// file is written beside the old one, read back and compared, and only
	// then renamed over it. When that fails, the old file stays, the keys
	// are used from memory, and the next save tries again.
	result = _WriteKeyStoreDatabase();
	if (result == B_OK) {
		syslog(LOG_INFO, "keystore_server: key store converted to format %"
			B_PRIu32, kR5KSStoreFormatVersion);
	} else {
		syslog(LOG_ERR, "keystore_server: key store not converted (%s); the "
			"old file is kept", strerror(result));
	}
	return B_OK;
// SPDX-SnippetEnd
}


status_t
KeyStoreServer::_WriteKeyStoreDatabase()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	if (!fStoreUnlocked || fMasterKey.Size() != BSealedData::kKeySize)
		return B_NOT_ALLOWED;
	// Try R5: the key store lives in memory only and is never written.
	if (fMemoryOnly)
		return B_OK;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the keyrings as one R5KD payload in secure memory, sealed as
	// an R5KS format 3 file that replaces the old one only once it has
	// been read back.
	BSecureBuffer payload;
	status_t result = Keyring::WriteStore(fKeyrings, payload);
	if (result == B_OK) {
		result = R5KeyStoreCrypto::WriteEncryptedStore(fDatabasePath.String(),
			fKeyStoreId, fMasterKey, payload);
	}
	payload.Clear();
	return result;
// SPDX-SnippetEnd
}


uint32
KeyStoreServer::_AccessFlagsFor(uint32 command) const
{
	switch (command) {
		case KEY_STORE_GET_KEY:
			return kFlagGetKey;
		case KEY_STORE_GET_NEXT_KEY:
			return kFlagEnumerateKeys;
		case KEY_STORE_ADD_KEY:
			return kFlagAddKey;
		case KEY_STORE_REMOVE_KEY:
			return kFlagRemoveKey;
		case KEY_STORE_ADD_KEYRING:
			return kFlagAddKeyring;
		case KEY_STORE_REMOVE_KEYRING:
			return kFlagRemoveKeyring;
		case KEY_STORE_GET_NEXT_KEYRING:
			return kFlagEnumerateKeyrings;
		case KEY_STORE_SET_UNLOCK_KEY:
			return kFlagSetUnlockKey;
		case KEY_STORE_REMOVE_UNLOCK_KEY:
			return kFlagRemoveUnlockKey;
		case KEY_STORE_ADD_KEYRING_TO_MASTER:
			return kFlagAddKeyringsToMaster;
		case KEY_STORE_REMOVE_KEYRING_FROM_MASTER:
			return kFlagRemoveKeyringsFromMaster;
		case KEY_STORE_GET_NEXT_MASTER_KEYRING:
			return kFlagEnumerateMasterKeyrings;
		case KEY_STORE_IS_KEYRING_UNLOCKED:
			return kFlagQueryLockState;
		case KEY_STORE_LOCK_KEYRING:
			return kFlagLockKeyring;
		case KEY_STORE_GET_NEXT_APPLICATION:
			return kFlagEnumerateApplications;
		case KEY_STORE_REMOVE_APPLICATION:
			return kFlagRemoveApplications;
	}

	return 0;
}


const char*
KeyStoreServer::_AccessStringFor(uint32 accessFlag) const
{
	switch (accessFlag) {
		// SPDX-SnippetBegin
		// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// SPDX-License-Identifier: MIT
		case kFlagsReadAndSave:
			return "Read keys from the keyring and save keys in it.";
		// SPDX-SnippetEnd
		case kFlagGetKey:
			return "Get keys from the keyring.";
		case kFlagEnumerateKeys:
			return "Enumerate and get keys from the keyring.";
		case kFlagAddKey:
			return "Add keys to the keyring.";
		case kFlagRemoveKey:
			return "Remove keys from the keyring.";
		case kFlagAddKeyring:
			return "Add new keyrings.";
		case kFlagRemoveKeyring:
			return "Remove keyrings.";
		case kFlagEnumerateKeyrings:
			return "Enumerate the available keyrings.";
		case kFlagSetUnlockKey:
			return "Set the unlock key of the keyring.";
		case kFlagRemoveUnlockKey:
			return "Remove the unlock key of the keyring.";
		case kFlagAddKeyringsToMaster:
			return "Add the keyring key to the master keyring.";
		case kFlagRemoveKeyringsFromMaster:
			return "Remove the keyring key from the master keyring.";
		case kFlagEnumerateMasterKeyrings:
			return "Enumerate keyrings added to the master keyring.";
		case kFlagQueryLockState:
			return "Query the lock state of the keyring.";
		case kFlagLockKeyring:
			return "Lock the keyring.";
		case kFlagEnumerateApplications:
			return "Enumerate the applications of the keyring.";
		case kFlagRemoveApplications:
			return "Remove applications from the keyring.";
	}

	return NULL;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/*static*/ status_t
KeyStoreServer::_PortProxyThread(void* data)
{
	((KeyStoreServer*)data)->_PortProxyLoop();
	return B_OK;
}


void
KeyStoreServer::_PortProxyLoop()
{
	port_id innerPort = BMessenger::Private(be_app_messenger).Port();
	team_id selfTeam = Team();
	while (true) {
		port_message_info info;
		status_t status;
		do {
			status = get_port_message_info_etc(fPublicPort, &info, 0, 0);
		} while (status == B_INTERRUPTED);
		if (status != B_OK)
			break;

		char* buffer = info.size > 0 ? (char*)malloc(info.size) : NULL;
		if (info.size > 0 && buffer == NULL) {
			char discard[256];
			int32 dropCode = 0;
			ssize_t dropped = read_port_etc(fPublicPort, &dropCode, discard,
				sizeof(discard), B_RELATIVE_TIMEOUT, 0);
			if (dropped > 0 && dropped <= (ssize_t)sizeof(discard)) {
				BMessage droppedMsg;
				if (droppedMsg.Unflatten(discard, dropped) == B_OK
					&& droppedMsg.IsSourceWaiting()) {
					droppedMsg.SendReply(B_NO_REPLY);
				}
			}
			continue;
		}

		int32 code = 0;
		// Accounts audit P2: the sender stamped below comes from the message
		// that is read, in the same step (docs/KERNEL.md, "Ports").
		// B_BUFFER_OVERFLOW: a larger message is first now; look again.
		ssize_t bytesRead = _kern_r5_read_port_with_info_etc(fPublicPort,
			&code, buffer, info.size, &info, sizeof(info), B_RELATIVE_TIMEOUT,
			0);
		if (bytesRead < 0) {
			free(buffer);
			if (bytesRead == B_BAD_PORT_ID)
				break;
			continue;
		}

		if (bytesRead > 0 && buffer != NULL) {
			BMessage msg;
			if (msg.Unflatten(buffer, bytesRead) == B_OK) {
				// #4699: a request can carry a key to save.
				BSecureBuffer::WipeMemory(buffer, (size_t)bytesRead);
				free(buffer);
				buffer = NULL;

				msg.RemoveName("_r5_sender_uid");
				msg.RemoveName("_r5_sender_team");
				msg.RemoveName("_r5_proxy_secret");
				status_t stampErr = msg.AddInt32("_r5_sender_uid",
					(int32)info.sender);
				if (stampErr == B_OK) {
					stampErr = msg.AddInt32("_r5_sender_team",
						(int32)info.sender_team);
				}
				if (stampErr == B_OK) {
					stampErr = msg.AddData("_r5_proxy_secret", B_RAW_TYPE,
						fProxySecret, sizeof(fProxySecret));
				}

				if (stampErr == B_OK) {
					BMessage::Private msgPriv(msg);
					bool replyRequired = msg.IsSourceWaiting();
					BMessenger replyTo;
					status_t sendErr = msgPriv.SendMessage(innerPort, selfTeam,
						msgPriv.GetTarget(), B_INFINITE_TIMEOUT, replyRequired,
						replyTo);
					if (sendErr != B_OK && msg.IsSourceWaiting())
						msg.SendReply(B_NO_REPLY);
				} else if (msg.IsSourceWaiting()) {
					msg.SendReply(B_NO_REPLY);
				}
				// #4699: the proxy's copy, wiped where it lies.
				r5_wipe_message(msg);
				continue;
			}
		}

		status_t writeErr;
		do {
			writeErr = write_port_etc(innerPort, code, buffer, bytesRead,
				B_RELATIVE_TIMEOUT, 5000000);
		} while (writeErr == B_INTERRUPTED);
		(void)writeErr;
		// #4699: wiped like the copy above.
		if (buffer != NULL && bytesRead > 0)
			BSecureBuffer::WipeMemory(buffer, (size_t)bytesRead);
		free(buffer);
	}
}


bool
KeyStoreServer::_VerifiedSender(const BMessage& message, uid_t& _uid,
	team_id& _team) const
{
	const void* secret = NULL;
	ssize_t secretSize = 0;
	if (message.FindData("_r5_proxy_secret", B_RAW_TYPE, &secret, &secretSize)
			!= B_OK
		|| secret == NULL
		|| secretSize != (ssize_t)sizeof(fProxySecret)) {
		return false;
	}
	const uint8* got = (const uint8*)secret;
	uint8 diff = 0;
	// Audit P22: a secret that was never seeded is all zero and proves nothing.
	uint8 seededBits = 0;
	for (size_t i = 0; i < sizeof(fProxySecret); i++)
		seededBits |= fProxySecret[i];
	if (seededBits == 0)
		return false;
	for (size_t i = 0; i < sizeof(fProxySecret); i++)
		diff |= got[i] ^ fProxySecret[i];
	if (diff != 0)
		return false;

	int32 uid = -1;
	int32 team = -1;
	if (message.FindInt32("_r5_sender_uid", &uid) != B_OK || uid < 0
		|| message.FindInt32("_r5_sender_team", &team) != B_OK || team < 0) {
		return false;
	}
	_uid = (uid_t)uid;
	_team = (team_id)team;
	return true;
}
// SPDX-SnippetEnd


status_t
KeyStoreServer::_ResolveCallingApp(const BMessage& message,
	app_info& callingAppInfo) const
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	// Fast user switching: identify the caller solely from the kernel-verified
	// port proxy stamp (never ReturnAddress()).
	uid_t senderUid = 0;
	team_id callingTeam = -1;
	if (!_VerifiedSender(message, senderUid, callingTeam))
		return B_PERMISSION_DENIED;
// SPDX-SnippetEnd

	status_t result = be_roster->GetRunningAppInfo(callingTeam,
		&callingAppInfo);
	if (result != B_OK)
		return result;

	// Do some sanity checks.
	if (callingAppInfo.team != callingTeam)
		return B_ERROR;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	bool isLogin = senderUid == 0
		&& strcmp(callingAppInfo.signature, "application/x-vnd.Haiku-Login")
			== 0;
	if (senderUid != geteuid() && !isLogin)
		return B_PERMISSION_DENIED;
// SPDX-SnippetEnd

	return B_OK;
}


status_t
KeyStoreServer::_ValidateAppAccess(Keyring& keyring, const app_info& appInfo,
	uint32 accessFlags)
{
	BMessage appMessage;
	BPath path(&appInfo.ref);
	status_t result = keyring.FindApplication(appInfo.signature,
		path.Path(), appMessage);
	if (result != B_OK && result != B_ENTRY_NOT_FOUND)
		return result;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// Accounts and privilege audit P14: "checksum" was the path, so any
	// program put at an allowed path had the access. It is the SHA-256 of
	// the program file now; a changed program is asked again.
	// Review A (9 Dec 2026): the path is the one the program gave the
	// roster when it registered, so another program of the person named an
	// approved program there and got its keys. The file hashed must be the
	// program the calling team runs, as the kernel names it (its
	// B_APP_IMAGE), and that must be the file at the path.
	image_info image;
	int32 cookie = 0;
	bool foundImage = false;
	while (get_next_image_info(appInfo.team, &cookie, &image) == B_OK) {
		if (image.type == B_APP_IMAGE) {
			foundImage = true;
			break;
		}
	}
	if (!foundImage || path.InitCheck() != B_OK)
		return B_NOT_ALLOWED;
	BString checksum;
	result = _ProgramChecksum(path.Path(), image.device, image.node,
		checksum);
	if (result != B_OK)
		return result;
	result = B_OK;
	// SPDX-SnippetEnd

	bool appIsNew = false;
	bool appWasUpdated = false;
	uint32 appFlags = 0;
	BString appSum = "";
	if (result == B_OK) {
		if (appMessage.FindUInt32("flags", &appFlags) != B_OK
			|| appMessage.FindString("checksum", &appSum) != B_OK) {
			appIsNew = true;
			appFlags = 0;
		} else if (appSum != checksum) {
			appWasUpdated = true;
			appFlags = 0;
		}
	} else
		appIsNew = true;

	if ((accessFlags & appFlags) == accessFlags)
		return B_OK;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The other half of a question that was answered with "Allow once": for
	// the same running program and keyring, one time and not much later.
	const bigtime_t now = system_time();
	if (fOnceFlags == accessFlags && fOnceTeam == appInfo.team
		&& fOnceKeyring == keyring.Name() && fOnceChecksum == checksum) {
		fOnceFlags = 0;
		if (now < fOnceUntil)
			return B_OK;
	}

	const uint32 askedFor = accessFlags;
	if ((accessFlags & kFlagsReadAndSave) != 0)
		accessFlags |= kFlagsReadAndSave;
	// SPDX-SnippetEnd

	const char* accessString = _AccessStringFor(accessFlags);
	bool allowAlways = false;
	result = _RequestAppAccess(keyring.Name(), appInfo.signature, path.Path(),
		accessString, appIsNew, appWasUpdated, accessFlags, allowAlways);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (result == B_OK && !allowAlways) {
		fOnceFlags = accessFlags & ~(askedFor | appFlags);
		fOnceTeam = appInfo.team;
		fOnceKeyring = keyring.Name();
		fOnceChecksum = checksum;
		fOnceUntil = system_time() + kAllowOnceTime;
	}
	// SPDX-SnippetEnd
	if (result != B_OK || !allowAlways)
		return result;

	appMessage.MakeEmpty();
	appMessage.AddString("path", path.Path());
	appMessage.AddUInt32("flags", appFlags | accessFlags);
	appMessage.AddString("checksum", checksum);

	keyring.RemoveApplication(appInfo.signature, path.Path());
	if (keyring.AddApplication(appInfo.signature, appMessage) == B_OK)
		_WriteKeyStoreDatabase();

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The SHA-256 of the program file, as "sha256:" and hex. Read through an
	open file, the result kept per path while the file's inode, size and
	modification time stay the same. The open file must be \a device and
	\a node (the caller's B_APP_IMAGE), or B_NOT_ALLOWED.
*/
status_t
KeyStoreServer::_ProgramChecksum(const char* path, dev_t device, ino_t node,
	BString& checksum)
{
	static BString sPath;
	static BString sChecksum;
	static ino_t sNode = 0;
	static dev_t sDevice = 0;
	static off_t sSize = -1;
	static bigtime_t sModified = 0;

	if (path == NULL)
		return B_BAD_VALUE;
	int fd = open(path, O_RDONLY | O_CLOEXEC);
	if (fd < 0)
		return errno;
	struct stat st;
	if (fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)
		|| st.st_dev != device || st.st_ino != node) {
		close(fd);
		return B_NOT_ALLOWED;
	}
	bigtime_t modified = (bigtime_t)st.st_mtim.tv_sec * 1000000
		+ st.st_mtim.tv_nsec / 1000;
	if (sPath == path && sNode == st.st_ino && sDevice == st.st_dev
		&& sSize == st.st_size && sModified == modified) {
		close(fd);
		checksum = sChecksum;
		return B_OK;
	}

	SHA256 hash;
	hash.Init();
	// Small enough for the looper's stack.
	uint8 buffer[16384];
	ssize_t got;
	while ((got = read(fd, buffer, sizeof(buffer))) > 0)
		hash.Update(buffer, (size_t)got);
	close(fd);
	if (got < 0)
		return errno;

	const uint8* digest = hash.Digest();
	checksum = "sha256:";
	for (size_t i = 0; i < hash.DigestLength(); i++)
		checksum << BString().SetToFormat("%02x", digest[i]);

	sPath = path;
	sChecksum = checksum;
	sNode = st.st_ino;
	sDevice = st.st_dev;
	sSize = st.st_size;
	sModified = modified;
	return B_OK;
}
// SPDX-SnippetEnd


status_t
KeyStoreServer::_RequestAppAccess(const BString& keyringName,
	const char* signature, const char* path, const char* accessString,
	bool appIsNew, bool appWasUpdated, uint32 accessFlags, bool& allowAlways)
{
	AppAccessRequestWindow* requestWindow
		= new(std::nothrow) AppAccessRequestWindow(keyringName, signature, path,
			accessString, appIsNew, appWasUpdated);
	if (requestWindow == NULL)
		return B_NO_MEMORY;

	return requestWindow->RequestAppAccess(allowAlways);
}


Keyring*
KeyStoreServer::_FindKeyring(const BString& name)
{
	if (name.IsEmpty() || name == kMasterKeyringName)
		return fMasterKeyring;

	return fKeyrings.BinarySearchByKey(name, &Keyring::Compare);
}


status_t
KeyStoreServer::_AddKeyring(const BString& name)
{
	if (_FindKeyring(name) != NULL)
		return B_NAME_IN_USE;

	Keyring* keyring = new(std::nothrow) Keyring(name);
	if (keyring == NULL)
		return B_NO_MEMORY;

	if (!fKeyrings.BinaryInsert(keyring, &Keyring::Compare)) {
		delete keyring;
		return B_ERROR;
	}

	return B_OK;
}


status_t
KeyStoreServer::_RemoveKeyring(const BString& name)
{
	Keyring* keyring = _FindKeyring(name);
	if (keyring == NULL)
		return B_ENTRY_NOT_FOUND;

	if (keyring == fMasterKeyring) {
		// The master keyring can't be removed.
		return B_NOT_ALLOWED;
	}

	return fKeyrings.RemoveItem(keyring) ? B_OK : B_ERROR;
}


status_t
KeyStoreServer::_UnlockKeyring(Keyring& keyring)
{
	if (!keyring.HasUnlockKey())
		return keyring.Unlock(NULL);

	// If we are accessing a keyring that has been added to master access we
	// get the key from the master keyring and unlock with that.
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the key is copied from secure memory to secure memory.
	BSecureBuffer unlockKey;
	if (&keyring != fMasterKeyring && fMasterKeyring->IsUnlocked()) {
		KeyView masterEntry;
		if (fMasterKeyring->FindKey(kKeyringKeysIdentifier, keyring.Name(),
				false, &masterEntry) == B_OK
			&& unlockKey.SetTo(masterEntry.flat, masterEntry.flatSize)
				== B_OK) {
			// We found a key for this keyring, try to unlock with it.
			if (keyring.Unlock(&unlockKey) == B_OK)
				return B_OK;
		}
	}

	// No key, we need to request one from the user.
	status_t result = _RequestKey(keyring.Name(), unlockKey);
	if (result != B_OK)
		return result;

	return keyring.Unlock(&unlockKey);
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
KeyStoreServer::_RequestKey(const BString& keyringName,
	BSecureBuffer& unlockKey)
{
	KeyRequestWindow* requestWindow = new(std::nothrow) KeyRequestWindow();
	if (requestWindow == NULL)
		return B_NO_MEMORY;

	// #4699: the typed password leaves the window's key message for secure
	// memory at once, and the message is wiped where it lies.
	BMessage keyMessage;
	status_t result = requestWindow->RequestKey(keyringName, keyMessage);
	if (result == B_OK)
		result = r5_flatten_secure(keyMessage, unlockKey);
	r5_wipe_message(keyMessage);
	return result;
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
/* static */ void
KeyStoreServer::_AdminRequest(BMessage* request, const r5_admin_sender& sender,
	BMessage* reply, void* cookie)
{
	KeyStoreServer* server = static_cast<KeyStoreServer*>(cookie);
	if (server == NULL || request == NULL || reply == NULL)
		return;

	// Only accept key handoff / rewrap / lock from Login (uid 0).
	team_id loginTeam = be_roster->TeamFor(kLoginAppSignature);
	if (sender.uid != 0 || loginTeam < 0 || sender.team != loginTeam) {
		reply->AddInt32(kR5KSFieldStatus, B_NOT_ALLOWED);
		return;
	}

	if (!server->Lock()) {
		reply->AddInt32(kR5KSFieldStatus, B_ERROR);
		return;
	}

	status_t status = B_BAD_VALUE;
	switch (request->what) {
		case kMsgR5KeyStoreUnlock:
		{
			if (request->GetBool(kR5KSFieldMemoryOnly, false)) {
				status = server->_UnlockInMemory();
				break;
			}

			const void* kekData = NULL;
			ssize_t kekSize = 0;
			if (request->FindData(kR5KSFieldKek, B_RAW_TYPE, &kekData, &kekSize)
					!= B_OK
				|| kekSize != static_cast<ssize_t>(BSealedData::kKeySize)) {
				status = B_BAD_VALUE;
				break;
			}

			BSecureBuffer kek;
			status = kek.SetTo(kekData, static_cast<size_t>(kekSize));
			if (status != B_OK)
				break;

			const void* saltData = NULL;
			ssize_t saltSize = 0;
			uint8 initSalt[16];
			bool hasInitParams = false;
			BPasswordHash::Parameters initParams
				= BPasswordHash::DefaultParameters();
			if (request->FindData(kR5KSFieldSalt, B_RAW_TYPE, &saltData,
					&saltSize) == B_OK
				&& saltSize == 16
				&& request->FindUInt32(kR5KSFieldMemKiB, &initParams.memoryKiB)
					== B_OK
				&& request->FindUInt32(kR5KSFieldPasses, &initParams.passes)
					== B_OK
				&& request->FindUInt32(kR5KSFieldLanes, &initParams.lanes)
					== B_OK) {
				memcpy(initSalt, saltData, 16);
				hasInitParams = true;
			}
			if (hasInitParams
				&& !R5KeyStoreCrypto::IsAllowedPasswordParams(initParams)) {
				kek.Clear();
				status = B_BAD_VALUE;
				break;
			}

			bool recoverMismatch = request->GetBool(kR5KSFieldRecoverMismatch,
				false);
			bool hasOld = false;
			status = server->_UnlockWithKek(kek,
				hasInitParams ? initSalt : NULL, hasInitParams, initParams,
				recoverMismatch, &hasOld);
			kek.Clear();
			reply->AddBool(kR5KSFieldHasOld, hasOld);
			break;
		}

		case kMsgR5KeyStoreRewrap:
		{
			const void* oldData = NULL;
			ssize_t oldSize = 0;
			const void* newData = NULL;
			ssize_t newSize = 0;
			const void* saltData = NULL;
			ssize_t saltSize = 0;
			BPasswordHash::Parameters newParams;
			if (request->FindData(kR5KSFieldOldKek, B_RAW_TYPE, &oldData,
					&oldSize) != B_OK
				|| oldSize != static_cast<ssize_t>(BSealedData::kKeySize)
				|| request->FindData(kR5KSFieldNewKek, B_RAW_TYPE, &newData,
					&newSize) != B_OK
				|| newSize != static_cast<ssize_t>(BSealedData::kKeySize)
				|| request->FindData(kR5KSFieldSalt, B_RAW_TYPE, &saltData,
					&saltSize) != B_OK
				|| saltSize != 16
				|| request->FindUInt32(kR5KSFieldMemKiB, &newParams.memoryKiB)
					!= B_OK
				|| request->FindUInt32(kR5KSFieldPasses, &newParams.passes)
					!= B_OK
				|| request->FindUInt32(kR5KSFieldLanes, &newParams.lanes)
					!= B_OK
				|| !R5KeyStoreCrypto::IsAllowedPasswordParams(newParams)) {
				status = B_BAD_VALUE;
				break;
			}

			BSecureBuffer oldKek;
			BSecureBuffer newKek;
			status = oldKek.SetTo(oldData, static_cast<size_t>(oldSize));
			if (status == B_OK)
				status = newKek.SetTo(newData, static_cast<size_t>(newSize));
			if (status == B_OK) {
				status = server->_RewrapPasswordProtector(oldKek, newKek,
					static_cast<const uint8*>(saltData), newParams);
			}
			oldKek.Clear();
			newKek.Clear();
			break;
		}

		case kMsgR5KeyStoreLock:
			server->_LockStore();
			status = B_OK;
			break;

		default:
			status = B_BAD_VALUE;
			break;
	}

	reply->AddInt32(kR5KSFieldStatus, status);
	BSecureBuffer::WipeMessageField(*request, kR5KSFieldKek);
	BSecureBuffer::WipeMessageField(*request, kR5KSFieldOldKek);
	BSecureBuffer::WipeMessageField(*request, kR5KSFieldNewKek);
	server->Unlock();
}


/*!	#4699: the keyrings of a store payload, in the key store's own format
	or (from before #4699) a flattened BMessage, which is converted as it is
	read.
*/
status_t
KeyStoreServer::_LoadKeyrings(const BSecureBuffer& payload)
{
	fKeyrings.MakeEmpty();
	fMasterKeyring = NULL;

	status_t result = Keyring::ReadStore(payload.Data(), payload.Size(),
		fKeyrings);
	if (result != B_OK) {
		fKeyrings.MakeEmpty();
		return result;
	}

	BString masterName(kMasterKeyringName);
	fMasterKeyring = fKeyrings.BinarySearchByKey(masterName,
		&Keyring::Compare);
	if (fMasterKeyring == NULL) {
		fMasterKeyring = new(std::nothrow) Keyring(kMasterKeyringName);
		if (fMasterKeyring == NULL)
			return B_NO_MEMORY;
		fKeyrings.BinaryInsert(fMasterKeyring, &Keyring::Compare);
	}

	return B_OK;
}


status_t
KeyStoreServer::_MergeKeyrings(KeyringList& oldKeyrings)
{
	// #4699: the old store's keyrings are read like the current ones; each
	// is taken out of oldKeyrings here and either kept or deleted.
	while (Keyring* oldRing = oldKeyrings.RemoveItemAt(0)) {
		Keyring* existing = _FindKeyring(oldRing->Name());
		if (existing == NULL) {
			fKeyrings.BinaryInsert(oldRing, &Keyring::Compare);
			continue;
		}

		// Merge keys from oldRing into existing keyring if both can be unlocked
		// without a per-keyring password (the common Master keyring case).
		if (!oldRing->HasUnlockKey() && oldRing->Unlock(NULL) == B_OK
			&& (!existing->HasUnlockKey() || existing->IsUnlocked())) {
			if (!existing->IsUnlocked())
				existing->Unlock(NULL);
			uint32 cookie = 0;
			KeyView key;
			while (oldRing->FindKey(B_KEY_TYPE_ANY, B_KEY_PURPOSE_ANY,
					cookie, key) == B_OK) {
				cookie++;
				// #4699: record to record, in secure memory.
				existing->AddKey(key.identifier, key.secondaryIdentifier,
					key.type, key.purpose, key.flat, key.flatSize);
			}
			uint32 appCookie = 0;
			BString sig;
			BString path;
			while (oldRing->GetNextApplication(appCookie, sig, path) == B_OK) {
				BMessage appMsg;
				if (oldRing->FindApplication(sig.String(), path.String(),
						appMsg) == B_OK) {
					BMessage existingApp;
					if (existing->FindApplication(sig.String(), path.String(),
							existingApp) != B_OK) {
						existing->AddApplication(sig.String(), appMsg);
					}
				}
			}
			delete oldRing;
			continue;
		}

		// If the old keyring has its own per-keyring unlock key and the
		// colliding existing keyring is an empty post-reset placeholder,
		// replace the placeholder with the old keyring so no keys are lost.
		if (oldRing->HasUnlockKey() && !existing->HasUnlockKey()) {
			if (!existing->IsUnlocked())
				existing->Unlock(NULL);
			KeyView probe;
			if (existing->FindKey(B_KEY_TYPE_ANY, B_KEY_PURPOSE_ANY, 0, probe)
					== B_ENTRY_NOT_FOUND) {
				bool isMaster = (existing == fMasterKeyring);
				fKeyrings.RemoveItem(existing);
				fKeyrings.BinaryInsert(oldRing, &Keyring::Compare);
				if (isMaster)
					fMasterKeyring = oldRing;
				continue;
			}
		}

		// Cannot safely merge a colliding locked keyring: keep .old intact.
		delete oldRing;
		return B_BUSY;
	}
	return B_OK;
}


status_t
KeyStoreServer::_UnlockWithKek(const BSecureBuffer& kek,
	const uint8* initSalt, bool hasInitParams,
	const BPasswordHash::Parameters& initParams, bool recoverMismatch,
	bool* _hasOld)
{
	if (_hasOld != NULL)
		*_hasOld = false;
	if (fDatabasePath.IsEmpty() || fProtectorsPath.IsEmpty())
		return B_NO_INIT;

	_LockStore();
	fMemoryOnly = false;

	struct stat protSt;
	bool hasProtector = (lstat(fProtectorsPath.String(), &protSt) == 0);

	if (hasProtector && !recoverMismatch) {
		status_t status = R5KeyStoreCrypto::UnwrapMasterKey(
			fProtectorsPath.String(), kek, fMasterKey, fKeyStoreId);
		// Only a protector that does not open with this password is a
		// mismatch; Login moves the store aside for that case alone
		// (B_PERMISSION_DENIED). A damaged database below is not a mismatch:
		// moving it aside would ask for an old password that cannot help.
		if (status == B_NOT_ALLOWED)
			return B_PERMISSION_DENIED;
		if (status != B_OK)
			return status;

		fStoreUnlocked = true;

		struct stat dbSt;
		if (lstat(fDatabasePath.String(), &dbSt) == 0) {
			status = _ReadKeyStoreDatabase();
			if (status != B_OK) {
				_LockStore();
				_PostLockedAlert("Your saved passwords could not be read: the "
					"key store file is damaged. It was left as it is, and "
					"apps cannot use saved passwords in this session.");
				return status;
			}
		} else {
			fMasterKeyring = new(std::nothrow) Keyring(kMasterKeyringName);
			if (fMasterKeyring == NULL) {
				_LockStore();
				return B_NO_MEMORY;
			}
			fKeyrings.BinaryInsert(fMasterKeyring, &Keyring::Compare);
			status = _WriteKeyStoreDatabase();
			if (status != B_OK) {
				_LockStore();
				return status;
			}
		}
	} else {
		// First sign in with a password, mismatch recovery after an
		// out-of-band password change (e.g. passwd in Terminal), or missing
		// protector recovery.
		if (!hasInitParams || initSalt == NULL)
			return B_BAD_VALUE;

		bool missingProtectorBackup = false;
		if (hasProtector && recoverMismatch) {
			status_t moveStatus = R5KeyStoreCrypto::PreserveCurrentAsOld(
				fKeyStoreDir.String(), true);
			if (moveStatus != B_OK && moveStatus != B_ENTRY_NOT_FOUND) {
				if (moveStatus == B_DEVICE_FULL)
					_PostSlotsFullAlert();
				return moveStatus;
			}
		} else {
			// Check for an existing database when keystore_protectors is absent:
			// migrate a valid legacy plaintext database once; if it is already
			// encrypted (R5KS) or unparseable, preserve it aside as .old* and
			// notify the user rather than staying permanently locked.
			uint8* legacyData = NULL;
			size_t legacySize = 0;
			status_t readStatus = R5KeyStoreCrypto::ReadFileBounded(
				fDatabasePath.String(), &legacyData, &legacySize);
			if (readStatus == B_OK) {
				bool needBackup = R5KeyStoreCrypto::IsEncryptedDatabase(
					legacyData, legacySize);
				if (!needBackup && legacySize > 0) {
					// #4699: the plaintext store, read as records and
					// written below in the new format.
					BSecureBuffer legacyPayload;
					status_t loadStatus = legacyPayload.SetTo(legacyData,
						legacySize);
					if (loadStatus == B_OK
						&& r5_is_plain_flat_message(legacyData, legacySize))
						loadStatus = _LoadKeyrings(legacyPayload);
					else if (loadStatus == B_OK)
						loadStatus = B_BAD_DATA;
					legacyPayload.Clear();
					if (loadStatus == B_BAD_DATA) {
						fKeyrings.MakeEmpty();
						fMasterKeyring = NULL;
						needBackup = true;
					} else if (loadStatus != B_OK) {
						BSecureBuffer::WipeMemory(legacyData, legacySize);
						free(legacyData);
						_LockStore();
						return loadStatus;
					}
				}
				BSecureBuffer::WipeMemory(legacyData, legacySize);
				free(legacyData);

				if (needBackup) {
					status_t moveStatus
						= R5KeyStoreCrypto::PreserveCurrentAsOld(
							fKeyStoreDir.String(), false);
					if (moveStatus != B_OK) {
						_LockStore();
						if (moveStatus == B_DEVICE_FULL)
							_PostSlotsFullAlert();
						return moveStatus;
					}
					missingProtectorBackup = true;
				}
			} else if (readStatus != B_ENTRY_NOT_FOUND) {
				_LockStore();
				return readStatus;
			}
		}

		if (BRandom::Fill(fKeyStoreId, sizeof(fKeyStoreId)) != B_OK
			|| BRandom::Fill(fMasterKey, BSealedData::kKeySize) != B_OK) {
			_LockStore();
			return B_ERROR;
		}

		if (fMasterKeyring == NULL) {
			fMasterKeyring = new(std::nothrow) Keyring(kMasterKeyringName);
			if (fMasterKeyring == NULL) {
				_LockStore();
				return B_NO_MEMORY;
			}
			fKeyrings.BinaryInsert(fMasterKeyring, &Keyring::Compare);
		}

		status_t status = R5KeyStoreCrypto::WritePasswordProtector(
			fProtectorsPath.String(), fKeyStoreId, fMasterKey, kek, initSalt,
			initParams);
		if (status != B_OK) {
			_LockStore();
			return status;
		}

		fStoreUnlocked = true;
		status = _WriteKeyStoreDatabase();
		if (status != B_OK) {
			// Roll back protector file so next sign-in is not wedged.
			unlink(fProtectorsPath.String());
			_LockStore();
			return status;
		}

		if (missingProtectorBackup)
			post_local(this, kMsgShowMissingProtectorAlert);
	}

	bool hasOld = _HasOldKeyStore();
	if (_hasOld != NULL)
		*_hasOld = hasOld;
	if (hasOld)
		post_local(this, kMsgShowOldKeyStorePrompt);

	return B_OK;
}


status_t
KeyStoreServer::_RewrapPasswordProtector(const BSecureBuffer& oldKek,
	const BSecureBuffer& newKek, const uint8 newSalt[16],
	const BPasswordHash::Parameters& newParams)
{
	if (fProtectorsPath.IsEmpty())
		return B_NO_INIT;
	// A key store in memory has no protector to rewrap.
	if (fMemoryOnly)
		return B_NOT_ALLOWED;
	return R5KeyStoreCrypto::RewrapPasswordProtector(fProtectorsPath.String(),
		oldKek, newKek, newSalt, newParams);
}


/*
 * Accounts step 5: the key store of Try R5, where the account has no
 * password. A random master key in memory, an empty master keyring, and no
 * file read or written. Everything in it is gone when the store is locked at
 * log out, or when the computer shuts down.
 */
status_t
KeyStoreServer::_UnlockInMemory()
{
	_LockStore();

	status_t status = BRandom::Fill(fMasterKey, BSealedData::kKeySize);
	if (status == B_OK)
		status = BRandom::Fill(fKeyStoreId, sizeof(fKeyStoreId));
	if (status != B_OK) {
		_LockStore();
		return status;
	}

	fMasterKeyring = new(std::nothrow) Keyring(kMasterKeyringName);
	if (fMasterKeyring == NULL) {
		_LockStore();
		return B_NO_MEMORY;
	}
	fKeyrings.BinaryInsert(fMasterKeyring, &Keyring::Compare);
	fMemoryOnly = true;
	fStoreUnlocked = true;
	return B_OK;
}


/*!	#4699, a stuck looper: Login asks for this lock (the admin port thread
	takes the looper lock) before it asks keystore_server to quit. If the
	looper is stuck, for example in a keyring password window, the request
	times out and Login stops the team with kill_team(). There is on purpose
	no second way in that skips the looper lock: it would wipe the buffers
	while the looper may still read them. A killed team leaves nothing to
	find either: every secret here lives in BSecureBuffers, locked out of
	the swap file where mlock() is allowed, and the kernel gives every new
	mapping of another program cleared pages (vm_soft_fault(),
	VM_PAGE_ALLOC_CLEAR).
*/
void
KeyStoreServer::_LockStore()
{
	fStoreUnlocked = false;
	fMasterKey.Clear();
	BSecureBuffer::WipeMemory(fKeyStoreId, sizeof(fKeyStoreId));
	fKeyrings.MakeEmpty();
	fMasterKeyring = NULL;
}


/*
 * Tell the user why saved passwords are not available in this session,
 * instead of only a line in the session log (review of PR #4592).
 */
void
KeyStoreServer::_PostLockedAlert(const char* text)
{
	BMessage message(kMsgShowLockedAlert);
	r5_admin_mark_local(&message);
	message.AddString("text", text);
	PostMessage(&message);
}


void
KeyStoreServer::_PostSlotsFullAlert()
{
	_PostLockedAlert("Your saved passwords cannot be opened with your current "
		"password, and all 16 backup places for older key stores are in use, "
		"so nothing was moved. Saved passwords stay locked in this session. "
		"Recover or remove an older key store (keystore_database.old*) in "
		"~/config/settings/system/keystore to make room.");
}


bool
KeyStoreServer::_HasOldKeyStore() const
{
	if (fKeyStoreDir.IsEmpty())
		return false;
	for (int32 slot = 1; slot <= kR5KSMaxOldBackups; slot++) {
		BString dbName;
		BString protName;
		R5KeyStoreCrypto::OldBackupNames(slot, dbName, protName);
		BString dbPath;
		BString protPath;
		dbPath.SetToFormat("%s/%s", fKeyStoreDir.String(), dbName.String());
		protPath.SetToFormat("%s/%s", fKeyStoreDir.String(), protName.String());
		struct stat dbSt;
		struct stat protSt;
		if (lstat(dbPath.String(), &dbSt) == 0 && S_ISREG(dbSt.st_mode)
			&& lstat(protPath.String(), &protSt) == 0
			&& S_ISREG(protSt.st_mode))
			return true;
	}
	return false;
}


status_t
KeyStoreServer::RecoverOldKeyStore(const char* oldPassword)
{
	if (oldPassword == NULL || oldPassword[0] == '\0')
		return B_BAD_VALUE;
	if (!Lock())
		return B_ERROR;

	// A store in memory (Try R5) never merges an old store: its write does
	// not reach the disk, so the old files must stay.
	if (fMemoryOnly) {
		Unlock();
		return B_NOT_ALLOWED;
	}
	if (!fStoreUnlocked || !_HasOldKeyStore()) {
		Unlock();
		return B_ENTRY_NOT_FOUND;
	}

	int32 recovered = 0;
	status_t lastError = B_NOT_ALLOWED;
	for (int32 slot = 1; slot <= kR5KSMaxOldBackups; slot++) {
		BString dbName;
		BString protName;
		R5KeyStoreCrypto::OldBackupNames(slot, dbName, protName);
		BString dbPath;
		BString protPath;
		dbPath.SetToFormat("%s/%s", fKeyStoreDir.String(), dbName.String());
		protPath.SetToFormat("%s/%s", fKeyStoreDir.String(), protName.String());

		struct stat dbSt;
		struct stat protSt;
		if (lstat(dbPath.String(), &dbSt) != 0 || !S_ISREG(dbSt.st_mode)
			|| lstat(protPath.String(), &protSt) != 0
			|| !S_ISREG(protSt.st_mode))
			continue;

		R5PasswordProtectorParams oldParams;
		status_t status = R5KeyStoreCrypto::ReadPasswordProtectorParams(
			protPath.String(), oldParams);
		if (status != B_OK) {
			lastError = status;
			continue;
		}

		BSecureBuffer oldKek;
		status = BPasswordHash::DeriveKey(oldPassword, strlen(oldPassword),
			oldParams.salt, sizeof(oldParams.salt), oldParams.kdf, oldKek,
			BSealedData::kKeySize);
		if (status != B_OK) {
			lastError = status;
			continue;
		}

		BSecureBuffer oldMasterKey;
		uint8 oldKeystoreId[kR5KSIdSize];
		status = R5KeyStoreCrypto::UnwrapMasterKey(protPath.String(),
			oldKek, oldMasterKey, oldKeystoreId);
		oldKek.Clear();
		if (status != B_OK) {
			lastError = status;
			continue;
		}

		// #4699: an old store of format 2 or 3, read into secure memory.
		BSecureBuffer oldPayload;
		status = R5KeyStoreCrypto::ReadEncryptedStore(dbPath.String(),
			oldKeystoreId, oldMasterKey, oldPayload);
		oldMasterKey.Clear();
		if (status != B_OK) {
			lastError = status;
			continue;
		}

		KeyringList oldKeyrings(20);
		status = Keyring::ReadStore(oldPayload.Data(), oldPayload.Size(),
			oldKeyrings);
		oldPayload.Clear();
		if (status == B_OK)
			status = _MergeKeyrings(oldKeyrings);
		if (status != B_OK) {
			lastError = status;
			continue;
		}
		status = _WriteKeyStoreDatabase();
		if (status != B_OK) {
			lastError = status;
			continue;
		}

		unlink(dbPath.String());
		unlink(protPath.String());
		recovered++;
	}

	Unlock();
	return recovered > 0 ? B_OK : lastError;
}
// SPDX-SnippetEnd


int
main(int argc, char* argv[])
{
	KeyStoreServer* app = new(std::nothrow) KeyStoreServer();
	if (app == NULL)
		return 1;

	app->Run();
	delete app;
	return 0;
}
