/*
 * Copyright 2012, Michael Lotz, mmlr@mlotz.ch. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 *
 * R5 Operating System changes (2026) are MIT, wrapped in SPDX-Snippet
 * markers. The notice above still applies to the rest of the file.
 */


#include "Keyring.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ByteOrder.h>
#include <string.h>

using BSecurityKit::BPasswordHash;
using BSecurityKit::BRandom;
using BSecurityKit::BSealedData;
using BSecurityKit::BSecureBuffer;


/*!	Accounts and privilege audit P13 (9 Dec 2026). Haiku left the
	encryption of a keyring with its own password as a TODO: any password
	opened it. A keyring with a password is now stored as
		"R5KR" | version 1 | 3 zero bytes | memory KiB | passes | lanes
		(little endian uint32) | 16 byte salt | BSealedData
	The key is Argon2id of the password (the "data" of the BPasswordKey);
	the header and the keyring's name are the associated data, so neither
	can be swapped. A keyring saved before this change is read once as it
	is and sealed when it is saved again.
*/
static const uint8 kSealMagic[4] = { 'R', '5', 'K', 'R' };
static const uint8 kSealVersion = 1;
static const size_t kSealHeaderSize = 4 + 4 + 3 * 4 + 16;


static void
wipe_message(BMessage& message)
{
	char* name;
	type_code type;
	for (int32 count = message.CountNames(B_ANY_TYPE); count > 0
			&& message.GetInfo(B_ANY_TYPE, 0, &name, &type) == B_OK; count--) {
		BString field(name);
		BSecureBuffer::WipeMessageField(message, field.String());
	}
	message.MakeEmpty();
}


/*!	#4699: \a message flattened into \a out, which locks and wipes its own
	memory. BMessage::Flatten(BDataIO*) writes in pieces, and a BMallocIO
	that grows leaves the plaintext it had in freed memory.
*/
static status_t
flatten_secure(const BMessage& message, BSecureBuffer& out)
{
	ssize_t size = message.FlattenedSize();
	if (size <= 0)
		return B_ERROR;
	status_t result = out.Allocate((size_t)size);
	if (result == B_OK)
		result = message.Flatten((char*)out.Data(), size);
	if (result != B_OK)
		out.Clear();
	return result;
}


//! #4699: the flat keyring is wiped before it is dropped or replaced.
static void
wipe_flat_buffer(BMallocIO& buffer)
{
	BSecureBuffer::WipeMemory((void*)buffer.Buffer(), buffer.BufferLength());
	buffer.SetSize(0);
	buffer.Seek(0, SEEK_SET);
}


static void
write_seal_header(uint8* header, const uint8* salt,
	const BPasswordHash::Parameters& params)
{
	memset(header, 0, kSealHeaderSize);
	memcpy(header, kSealMagic, 4);
	header[4] = kSealVersion;
	uint32 values[3] = { B_HOST_TO_LENDIAN_INT32(params.memoryKiB),
		B_HOST_TO_LENDIAN_INT32(params.passes),
		B_HOST_TO_LENDIAN_INT32(params.lanes) };
	memcpy(header + 8, values, sizeof(values));
	memcpy(header + 20, salt, 16);
}


static bool
read_seal_header(const uint8* data, size_t size, uint8* salt,
	BPasswordHash::Parameters& params)
{
	if (size < kSealHeaderSize + BSealedData::kOverhead
		|| memcmp(data, kSealMagic, 4) != 0 || data[4] != kSealVersion)
		return false;
	uint32 values[3];
	memcpy(values, data + 8, sizeof(values));
	params.memoryKiB = B_LENDIAN_TO_HOST_INT32(values[0]);
	params.passes = B_LENDIAN_TO_HOST_INT32(values[1]);
	params.lanes = B_LENDIAN_TO_HOST_INT32(values[2]);
	if (params.memoryKiB < BPasswordHash::kMinMemoryKiB
		|| params.memoryKiB > BPasswordHash::kMaxMemoryKiB
		|| params.passes == 0 || params.passes > BPasswordHash::kMaxPasses
		|| params.lanes == 0 || params.lanes > BPasswordHash::kMaxLanes)
		return false;
	memcpy(salt, data + 20, 16);
	return true;
}
// SPDX-SnippetEnd


Keyring::Keyring()
	:
	fHasUnlockKey(false),
	fUnlocked(false),
	fModified(false)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	memset(fSealSalt, 0, sizeof(fSealSalt));
	fSealParams = BPasswordHash::DefaultParameters();
// SPDX-SnippetEnd
}


Keyring::Keyring(const char* name)
	:
	fName(name),
	fHasUnlockKey(false),
	fUnlocked(false),
	fModified(false)
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	memset(fSealSalt, 0, sizeof(fSealSalt));
	fSealParams = BPasswordHash::DefaultParameters();
// SPDX-SnippetEnd
}


Keyring::~Keyring()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	_WipeSecrets();
	// #4699: a keyring without its own password is flat in the clear.
	wipe_flat_buffer(fFlatBuffer);
// SPDX-SnippetEnd
}


status_t
Keyring::ReadFromMessage(const BMessage& message)
{
	status_t result = message.FindString("name", &fName);
	if (result != B_OK)
		return result;

	result = message.FindBool("hasUnlockKey", &fHasUnlockKey);
	if (result != B_OK)
		return result;

	if (message.GetBool("noData", false)) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		wipe_flat_buffer(fFlatBuffer);
// SPDX-SnippetEnd
		return B_OK;
	}

	ssize_t size;
	const void* data;
	result = message.FindData("data", B_RAW_TYPE, &data, &size);
	if (result != B_OK)
		return result;

	if (size < 0)
		return B_ERROR;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	wipe_flat_buffer(fFlatBuffer);
	if (fFlatBuffer.SetSize(size) != B_OK) {
		wipe_flat_buffer(fFlatBuffer);
		return B_NO_MEMORY;
	}
// SPDX-SnippetEnd
	ssize_t written = fFlatBuffer.WriteAt(0, data, size);
	if (written != size) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		wipe_flat_buffer(fFlatBuffer);
// SPDX-SnippetEnd
		return written < 0 ? written : B_ERROR;
	}

	return B_OK;
}


status_t
Keyring::WriteToMessage(BMessage& message)
{
	status_t result = _EncryptToFlatBuffer();
	if (result != B_OK)
		return result;

	if (fFlatBuffer.BufferLength() == 0)
		result = message.AddBool("noData", true);
	else {
		result = message.AddData("data", B_RAW_TYPE, fFlatBuffer.Buffer(),
			fFlatBuffer.BufferLength());
	}
	if (result != B_OK)
		return result;

	result = message.AddBool("hasUnlockKey", fHasUnlockKey);
	if (result != B_OK)
		return result;

	return message.AddString("name", fName);
}


status_t
Keyring::Unlock(const BMessage* keyMessage)
{
	if (fUnlocked)
		return B_OK;

	if (fHasUnlockKey == (keyMessage == NULL))
		return B_BAD_VALUE;

	if (keyMessage != NULL)
		fUnlockKey = *keyMessage;

	status_t result = _DecryptFromFlatBuffer();
	if (result != B_OK) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		_WipeSecrets();
// SPDX-SnippetEnd
		return result;
	}

	fUnlocked = true;
	return B_OK;
}


void
Keyring::Lock()
{
	if (!fUnlocked)
		return;

	_EncryptToFlatBuffer();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// Audit P23: the keys and the password are wiped, not only dropped.
	_WipeSecrets();
// SPDX-SnippetEnd
	fUnlocked = false;
}


bool
Keyring::IsUnlocked() const
{
	return fUnlocked;
}


bool
Keyring::HasUnlockKey() const
{
	return fHasUnlockKey;
}


const BMessage&
Keyring::UnlockKey() const
{
	return fUnlockKey;
}


status_t
Keyring::SetUnlockKey(const BMessage& keyMessage)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t status = _NewSealKey(keyMessage);
	if (status != B_OK)
		return status;
// SPDX-SnippetEnd
	fHasUnlockKey = true;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the old password is wiped before the new one replaces it.
	wipe_message(fUnlockKey);
// SPDX-SnippetEnd
	fUnlockKey = keyMessage;
	fModified = true;
	return B_OK;
}


status_t
Keyring::RemoveUnlockKey()
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: wiped, not only dropped.
	wipe_message(fUnlockKey);
	fSealKey.Clear();
// SPDX-SnippetEnd
	fHasUnlockKey = false;
	fModified = true;
	return B_OK;
}


status_t
Keyring::GetNextApplication(uint32& cookie, BString& signature,
	BString& path)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	char* nameFound = NULL;
	status_t result = fApplications.GetInfo(B_MESSAGE_TYPE, cookie++,
		&nameFound, NULL);
	if (result != B_OK)
		return B_ENTRY_NOT_FOUND;

	BMessage appMessage;
	result = fApplications.FindMessage(nameFound, &appMessage);
	if (result != B_OK)
		return B_ENTRY_NOT_FOUND;

	result = appMessage.FindString("path", &path);
	if (result != B_OK)
		return B_ERROR;

	signature = nameFound;
	return B_OK;
}


status_t
Keyring::FindApplication(const char* signature, const char* path,
	BMessage& appMessage)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	int32 count;
	type_code type;
	if (fApplications.GetInfo(signature, &type, &count) != B_OK)
		return B_ENTRY_NOT_FOUND;

	for (int32 i = 0; i < count; i++) {
		if (fApplications.FindMessage(signature, i, &appMessage) != B_OK)
			continue;

		BString appPath;
		if (appMessage.FindString("path", &appPath) != B_OK)
			continue;

		if (appPath == path)
			return B_OK;
	}

	appMessage.MakeEmpty();
	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::AddApplication(const char* signature, const BMessage& appMessage)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	status_t result = fApplications.AddMessage(signature, &appMessage);
	if (result != B_OK)
		return result;

	fModified = true;
	return B_OK;
}


status_t
Keyring::RemoveApplication(const char* signature, const char* path)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	if (path == NULL) {
		// We want all of the entries for this signature removed.
		status_t result = fApplications.RemoveName(signature);
		if (result != B_OK)
			return B_ENTRY_NOT_FOUND;

		fModified = true;
		return B_OK;
	}

	int32 count;
	type_code type;
	if (fApplications.GetInfo(signature, &type, &count) != B_OK)
		return B_ENTRY_NOT_FOUND;

	for (int32 i = 0; i < count; i++) {
		BMessage appMessage;
		if (fApplications.FindMessage(signature, i, &appMessage) != B_OK)
			return B_ERROR;

		BString appPath;
		if (appMessage.FindString("path", &appPath) != B_OK)
			continue;

		if (appPath == path) {
			fApplications.RemoveData(signature, i);
			fModified = true;
			return B_OK;
		}
	}

	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::FindKey(const BString& identifier, const BString& secondaryIdentifier,
	bool secondaryIdentifierOptional, BMessage* _foundKeyMessage) const
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	int32 count;
	type_code type;
	if (fData.GetInfo(identifier, &type, &count) != B_OK)
		return B_ENTRY_NOT_FOUND;

	// We have a matching primary identifier, need to check for the secondary
	// identifier.
	for (int32 i = 0; i < count; i++) {
		BMessage candidate;
		if (fData.FindMessage(identifier, i, &candidate) != B_OK)
			return B_ERROR;

		BString candidateIdentifier;
		if (candidate.FindString("secondaryIdentifier",
				&candidateIdentifier) != B_OK) {
			candidateIdentifier = "";
		}

		if (candidateIdentifier == secondaryIdentifier) {
			if (_foundKeyMessage != NULL)
				*_foundKeyMessage = candidate;
			return B_OK;
		}
	}

	// We didn't find an exact match.
	if (secondaryIdentifierOptional) {
		if (_foundKeyMessage == NULL)
			return B_OK;

		// The secondary identifier is optional, so we just return the
		// first entry.
		return fData.FindMessage(identifier, 0, _foundKeyMessage);
	}

	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::FindKey(BKeyType type, BKeyPurpose purpose, uint32 index,
	BMessage& _foundKeyMessage) const
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	for (int32 keyIndex = 0;; keyIndex++) {
		int32 count = 0;
		char* identifier = NULL;
		if (fData.GetInfo(B_MESSAGE_TYPE, keyIndex, &identifier, NULL,
				&count) != B_OK) {
			break;
		}

		if (type == B_KEY_TYPE_ANY && purpose == B_KEY_PURPOSE_ANY) {
			// No need to inspect the actual keys.
			if ((int32)index >= count) {
				index -= count;
				continue;
			}

			return fData.FindMessage(identifier, index, &_foundKeyMessage);
		}

		// Go through the keys to check their type and purpose.
		for (int32 subkeyIndex = 0; subkeyIndex < count; subkeyIndex++) {
			BMessage subkey;
			if (fData.FindMessage(identifier, subkeyIndex, &subkey) != B_OK)
				return B_ERROR;

			bool match = true;
			if (type != B_KEY_TYPE_ANY) {
				BKeyType subkeyType;
				if (subkey.FindUInt32("type", (uint32*)&subkeyType) != B_OK)
					return B_ERROR;

				match = subkeyType == type;
			}

			if (match && purpose != B_KEY_PURPOSE_ANY) {
				BKeyPurpose subkeyPurpose;
				if (subkey.FindUInt32("purpose", (uint32*)&subkeyPurpose)
						!= B_OK) {
					return B_ERROR;
				}

				match = subkeyPurpose == purpose;
			}

			if (match) {
				if (index == 0) {
					_foundKeyMessage = subkey;
					return B_OK;
				}

				index--;
			}
		}
	}

	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::AddKey(const BString& identifier, const BString& secondaryIdentifier,
	const BMessage& keyMessage)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	// Check for collisions.
	if (FindKey(identifier, secondaryIdentifier, false, NULL) == B_OK)
		return B_NAME_IN_USE;

	// We're fine, just add the new key.
	status_t result = fData.AddMessage(identifier, &keyMessage);
	if (result != B_OK)
		return result;

	fModified = true;
	return B_OK;
}


status_t
Keyring::RemoveKey(const BString& identifier,
	const BMessage& keyMessage)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	int32 count;
	type_code type;
	if (fData.GetInfo(identifier, &type, &count) != B_OK)
		return B_ENTRY_NOT_FOUND;

	for (int32 i = 0; i < count; i++) {
		BMessage candidate;
		if (fData.FindMessage(identifier, i, &candidate) != B_OK)
			return B_ERROR;

		// We require an exact match.
		if (!candidate.HasSameData(keyMessage))
			continue;

		status_t result = fData.RemoveData(identifier, i);
		if (result != B_OK)
			return result;

		fModified = true;
		return B_OK;
	}

	return B_ENTRY_NOT_FOUND;
}


int
Keyring::Compare(const Keyring* one, const Keyring* two)
{
	return strcmp(one->Name(), two->Name());
}


int
Keyring::Compare(const BString* name, const Keyring* keyring)
{
	return strcmp(name->String(), keyring->Name());
}


status_t
Keyring::_EncryptToFlatBuffer()
{
	if (!fModified)
		return B_OK;

	if (!fUnlocked)
		return B_NOT_ALLOWED;

	BMessage container;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	status_t result = container.AddMessage("data", &fData);
	if (result == B_OK)
		result = container.AddMessage("applications", &fApplications);
	// #4699: the container holds a copy of every key in the clear.
	if (result != B_OK) {
		wipe_message(container);
		return result;
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fHasUnlockKey) {
		// Sealed with the keyring's own password (audit P13).
		if (fSealKey.IsEmpty())
			return B_NOT_ALLOWED;
		BSecureBuffer plain;
		result = flatten_secure(container, plain);
		wipe_message(container);
		if (result != B_OK)
			return result;
		uint8 header[kSealHeaderSize];
		write_seal_header(header, fSealSalt, fSealParams);
		BMallocIO aad;
		aad.Write(header, sizeof(header));
		aad.Write(fName.String(), fName.Length());
		size_t capacity = plain.Size() + BSealedData::kOverhead;
		BSecureBuffer sealed;
		result = sealed.Allocate(capacity);
		size_t sealedSize = 0;
		if (result == B_OK) {
			result = BSealedData::Seal(fSealKey, plain.Data(),
				plain.Size(), aad.Buffer(), aad.BufferLength(),
				sealed.Data(), capacity, &sealedSize);
		}
		plain.Clear();
		if (result != B_OK)
			return result;
		wipe_flat_buffer(fFlatBuffer);
		if (fFlatBuffer.Write(header, sizeof(header)) != (ssize_t)sizeof(header)
			|| fFlatBuffer.Write(sealed.Data(), sealedSize)
				!= (ssize_t)sealedSize) {
			wipe_flat_buffer(fFlatBuffer);
			return B_NO_MEMORY;
		}
		fModified = false;
		return B_OK;
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A keyring without a password of its own stays flat in the clear
	// here; the whole store is sealed with the master key when written.
	// It is flattened in one piece, into a buffer of the exact size.
	BSecureBuffer plain;
	result = flatten_secure(container, plain);
	wipe_message(container);
	if (result != B_OK)
		return result;
	wipe_flat_buffer(fFlatBuffer);
	if (fFlatBuffer.SetSize(plain.Size()) != B_OK
		|| fFlatBuffer.WriteAt(0, plain.Data(), plain.Size())
			!= (ssize_t)plain.Size()) {
		wipe_flat_buffer(fFlatBuffer);
		return B_NO_MEMORY;
	}
// SPDX-SnippetEnd

	fModified = false;
	return B_OK;
}


status_t
Keyring::_DecryptFromFlatBuffer()
{
	if (fFlatBuffer.BufferLength() == 0)
		return B_OK;

	BMessage container;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	status_t result;
	// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	if (fHasUnlockKey) {
		const uint8* data = (const uint8*)fFlatBuffer.Buffer();
		size_t size = fFlatBuffer.BufferLength();
		uint8 salt[16];
		BPasswordHash::Parameters params;
		if (read_seal_header(data, size, salt, params)) {
			result = _DeriveSealKey(fUnlockKey, salt, params);
			if (result != B_OK)
				return result;
			BMallocIO aad;
			aad.Write(data, kSealHeaderSize);
			aad.Write(fName.String(), fName.Length());
			BSecureBuffer plain;
			result = BSealedData::Open(fSealKey, data + kSealHeaderSize,
				size - kSealHeaderSize, aad.Buffer(), aad.BufferLength(),
				plain);
			if (result != B_OK) {
				// The wrong password: nothing is opened.
				fSealKey.Clear();
				return B_NOT_ALLOWED;
			}
			result = container.Unflatten(plain.Data(), plain.Size());
		} else {
			// Saved before the keyring was sealed: read it as it is, and
			// seal it with this password when it is saved.
			fFlatBuffer.Seek(0, SEEK_SET);
			result = container.Unflatten(&fFlatBuffer);
			if (result == B_OK)
				result = _NewSealKey(fUnlockKey);
			if (result == B_OK)
				fModified = true;
		}
	} else {
// SPDX-SnippetEnd
	fFlatBuffer.Seek(0, SEEK_SET);
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	result = container.Unflatten(&fFlatBuffer);
	// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	}
// SPDX-SnippetEnd
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: the container and the keys are wiped, not only dropped, on
	// every path.
	if (result != B_OK) {
		wipe_message(container);
		return result;
	}

	result = container.FindMessage("data", &fData);
	if (result != B_OK) {
		wipe_message(container);
		wipe_message(fData);
		return result;
	}

	result = container.FindMessage("applications", &fApplications);
	if (result != B_OK) {
		wipe_message(container);
		wipe_message(fData);
		return result;
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	wipe_message(container);
// SPDX-SnippetEnd
	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Keyring::_DeriveSealKey(const BMessage& keyMessage, const uint8* salt,
	const BPasswordHash::Parameters& params)
{
	const void* password = NULL;
	ssize_t length = 0;
	if (keyMessage.FindData("data", B_RAW_TYPE, &password, &length) != B_OK
		|| password == NULL || length <= 0)
		return B_BAD_VALUE;
	fSealKey.Clear();
	status_t status = BPasswordHash::DeriveKey(password, (size_t)length,
		salt, 16, params, fSealKey, BSealedData::kKeySize);
	if (status != B_OK) {
		fSealKey.Clear();
		return status;
	}
	memcpy(fSealSalt, salt, sizeof(fSealSalt));
	fSealParams = params;
	return B_OK;
}


//! A new salt for a new or changed keyring password.
status_t
Keyring::_NewSealKey(const BMessage& keyMessage)
{
	uint8 salt[16];
	status_t status = BRandom::Fill(salt, sizeof(salt));
	if (status != B_OK)
		return status;
	return _DeriveSealKey(keyMessage, salt,
		BPasswordHash::DefaultParameters());
}


void
Keyring::_WipeSecrets()
{
	fSealKey.Clear();
	wipe_message(fUnlockKey);
	wipe_message(fData);
	fApplications.MakeEmpty();
}
// SPDX-SnippetEnd
