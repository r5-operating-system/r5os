/*
 * Copyright 2026, R5 Operating System Contributors.
 * SPDX-License-Identifier: MIT
 */


#include "ReviewAccount.h"

#include <AutoLocker.h>
#include <KeyStore.h>

#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "Logger.h"
#include "ServerSettings.h"


static const char* const kKeyring = "Appsolutely";
static const char* const kKeyKind = "review session";

BLocker ReviewAccount::sLock("review account");
BLocker ReviewAccount::sKeyStoreLock("review key store");
bool ReviewAccount::sLoaded = false;
BString ReviewAccount::sToken;
BString ReviewAccount::sNickname;
uint64 ReviewAccount::sExpiresAt = 0;


/*static*/ void
ReviewAccount::Load()
{
	AutoLocker<BLocker> keyStoreLock(&sKeyStoreLock);
	{
		AutoLocker<BLocker> lock(&sLock);
		if (sLoaded)
			return;
	}

	BKeyStore keyStore;
	BPasswordKey key;
	BString server = ServerSettings::ReviewServerUrl();
	status_t status = server.IsEmpty() ? B_ENTRY_NOT_FOUND
		: keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD, server, kKeyKind, key);

	AutoLocker<BLocker> lock(&sLock);
	sLoaded = true;
	if (status != B_OK)
		return;

	// "token expires nickname", as Set() wrote it
	BString secret(key.Password());
	int32 first = secret.FindFirst(' ');
	int32 second = first < 0 ? -1 : secret.FindFirst(' ', first + 1);
	if (second < 0) {
		HDERROR("the stored review session is not readable");
		return;
	}
	secret.CopyInto(sToken, 0, first);
	secret.CopyInto(sNickname, second + 1, secret.Length() - second - 1);
	sExpiresAt = strtoull(secret.String() + first + 1, NULL, 10);
}


/*static*/ BString
ReviewAccount::Token()
{
	AutoLocker<BLocker> lock(&sLock);
	if (static_cast<uint64>(time(NULL)) * 1000 >= sExpiresAt)
		return BString();
	return sToken;
}


/*static*/ BString
ReviewAccount::Nickname()
{
	AutoLocker<BLocker> lock(&sLock);
	return sNickname;
}


/*static*/ status_t
ReviewAccount::Set(const BString& token, uint64 expiresAt, const BString& nickname)
{
	AutoLocker<BLocker> keyStoreLock(&sKeyStoreLock);
	{
		AutoLocker<BLocker> lock(&sLock);
		sLoaded = true;
		sToken = token;
		sNickname = nickname;
		sExpiresAt = expiresAt;
	}

	BString secret(token);
	secret << ' ' << expiresAt << ' ' << nickname;
	status_t status = _Store(secret);
	if (status != B_OK) {
		HDERROR("the review session is not kept after the store quits: %s",
			strerror(status));
	}
	return status;
}


/*static*/ void
ReviewAccount::Forget(const BString& token)
{
	AutoLocker<BLocker> keyStoreLock(&sKeyStoreLock);
	{
		AutoLocker<BLocker> lock(&sLock);
		if (sToken != token)
			return;
		sToken = "";
		sNickname = "";
		sExpiresAt = 0;
	}
	_Store("");
}


/*!	Puts \a secret in the key store in place of the one there, or only
	takes that away when it is empty.
*/
/*static*/ status_t
ReviewAccount::_Store(const BString& secret)
{
	BKeyStore keyStore;
	BString server = ServerSettings::ReviewServerUrl();
	if (!secret.IsEmpty())
		keyStore.AddKeyring(kKeyring);
			// B_NAME_IN_USE when it is there already

	BPasswordKey old;
	if (keyStore.GetKey(kKeyring, B_KEY_TYPE_PASSWORD, server, kKeyKind, old) == B_OK) {
		status_t status = keyStore.RemoveKey(kKeyring, old);
		if (status != B_OK)
			return status;
	}
	if (secret.IsEmpty())
		return B_OK;

	return keyStore.AddKey(kKeyring,
		BPasswordKey(secret, B_KEY_PURPOSE_WEB, server, kKeyKind));
}
