/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
// For host tests only (scripts/net-host/README.md): the key store is a list
// in memory, which the tests can look into.
#ifndef _KEY_STORE_H
#define _KEY_STORE_H


#include <Key.h>


class BKeyStore {
public:
			status_t			AddKeyring(const char* keyring);
			status_t			GetKey(const char* keyring, BKeyType type,
									const char* identifier,
									const char* secondaryIdentifier,
									BKey& key);
			status_t			AddKey(const char* keyring, const BKey& key);
			status_t			RemoveKey(const char* keyring,
									const BKey& key);
};


extern int32 gKeyCount;
extern status_t gKeyStoreAnswer;
	// for AddKey(), so that a locked key store can be tried


#endif	// _KEY_STORE_H
