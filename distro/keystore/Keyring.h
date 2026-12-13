/*
 * Copyright 2012, Michael Lotz, mmlr@mlotz.ch. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * R5 Operating System changes (2026) are MIT, wrapped in SPDX-Snippet
 * markers. The notice above still applies to the rest of the file.
 */
#ifndef _KEYRING_H
#define _KEYRING_H


#include <Key.h>
#include <Message.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ObjectList.h>
#include <R5Security.h>
#include <String.h>


class Keyring;
typedef BObjectList<Keyring, true> KeyringList;

namespace BPrivate {
	class R5FormatReader;
	class R5FormatWriter;
}


/*!	#4699: one stored key, as found by Keyring::FindKey(). The pointers
	point into the keyring's secure memory and stay valid until the keyring
	is changed, locked or deleted.
*/
struct KeyView {
	uint32			type;
	uint32			purpose;
	BString			identifier;
	BString			secondaryIdentifier;
	const uint8*	flat;
	size_t			flatSize;
};
// SPDX-SnippetEnd


class Keyring {
public:
									Keyring();
									Keyring(const char* name);
									~Keyring();

		const char*					Name() const { return fName; }
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// #4699: the keyring as kept in an R5KD store payload.
		status_t					ReadFromStore(
										BPrivate::R5FormatReader& reader);
		status_t					WriteToStore(
										BPrivate::R5FormatWriter& writer);
		// A keyring from a store written before #4699 (a BMessage).
		status_t					ReadFromMessage(const BMessage& message);

		// The whole store payload: R5KD, or an older flattened BMessage
		// store, which is converted as it is read.
	static	status_t				ReadStore(const void* payload, size_t size,
										KeyringList& keyrings);
	static	status_t				WriteStore(const KeyringList& keyrings,
										BSecurityKit::BSecureBuffer& payload);

		// The unlock key is a key message as an application flattened it.
		status_t					Unlock(const BSecurityKit::BSecureBuffer*
										unlockKey);
// SPDX-SnippetEnd
		void						Lock();
		bool						IsUnlocked() const;

		bool						HasUnlockKey() const;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		const BSecurityKit::BSecureBuffer& UnlockKey() const;

		status_t					SetUnlockKey(const void* flatKey,
										size_t size);
// SPDX-SnippetEnd
		status_t					RemoveUnlockKey();

		status_t					GetNextApplication(uint32& cookie,
										BString& signature, BString& path);
		status_t					FindApplication(const char* signature,
										const char* path, BMessage& appMessage);
		status_t					AddApplication(const char* signature,
										const BMessage& appMessage);
		status_t					RemoveApplication(const char* signature,
										const char* path);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status_t					FindKey(const BString& identifier,
										const BString& secondaryIdentifier,
										bool secondaryIdentifierOptional,
										KeyView* _foundKey) const;
		status_t					FindKey(BKeyType type, BKeyPurpose purpose,
										uint32 index,
										KeyView& _foundKey) const;

		// flatKey is the key message as the application flattened it.
		status_t					AddKey(const BString& identifier,
										const BString& secondaryIdentifier,
										uint32 type, uint32 purpose,
										const void* flatKey, size_t size);
		status_t					RemoveKey(const BString& identifier,
										const void* flatKey, size_t size);
// SPDX-SnippetEnd

static	int							Compare(const Keyring* one,
										const Keyring* two);
static	int							Compare(const BString* name,
										const Keyring* keyring);

private:
		status_t					_EncryptToFlatBuffer();
		status_t					_DecryptFromFlatBuffer();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		status_t					_DeriveSealKey(
										const BSecurityKit::BSecureBuffer&
											unlockKey,
										const uint8* salt,
										const BSecurityKit::BPasswordHash
											::Parameters& params);
		status_t					_NewSealKey(
										const BSecurityKit::BSecureBuffer&
											unlockKey);
		void						_WipeSecrets();
		status_t					_EncodeBody(
										BSecurityKit::BSecureBuffer& body);
		status_t					_DecodeBody(const uint8* data,
										size_t size);
		status_t					_DecodeLegacyContainer(const uint8* data,
										size_t size);
		status_t					_ConvertLegacyBody();
// SPDX-SnippetEnd

		BString						fName;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// #4699: no secret is kept in a BMessage. The body is the keyring as
		// stored (R5KB, or R5KR sealed with its own password); fKeys holds
		// the key records while the keyring is unlocked; fUnlockKey is the
		// keyring's password key, flattened. fApplications has no secrets.
		BSecurityKit::BSecureBuffer	fBody;
		BSecurityKit::BSecureBuffer	fKeys;
		uint32						fKeyCount;
		BMessage					fApplications;
		BSecurityKit::BSecureBuffer	fUnlockKey;
// SPDX-SnippetEnd
		bool						fHasUnlockKey;
		bool						fUnlocked;
		bool						fModified;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Accounts and privilege audit P13: the key that seals the keyring
		// with its own password, derived with Argon2id, kept while unlocked.
		BSecurityKit::BSecureBuffer	fSealKey;
		uint8						fSealSalt[16];
		BSecurityKit::BPasswordHash::Parameters fSealParams;
// SPDX-SnippetEnd
};


#endif // _KEYRING_H
