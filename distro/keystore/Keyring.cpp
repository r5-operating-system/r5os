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
#include "KeyStoreFormat.h"

#include <ByteOrder.h>
#include <DataIO.h>

#include <new>
#include <string.h>

using BPrivate::R5FormatReader;
using BPrivate::R5FormatWriter;
using BPrivate::r5_flatten_secure;
using BPrivate::r5_is_plain_flat_message;
using BPrivate::r5_unflatten_secret;
using BPrivate::r5_wipe_message;
using BSecurityKit::BPasswordHash;
using BSecurityKit::BRandom;
using BSecurityKit::BSealedData;
using BSecurityKit::BSecureBuffer;


/*!	Accounts and privilege audit P13 (9 Dec 2026). Haiku left the
	encryption of a keyring with its own password as a TODO: any password
	opened it. A keyring with a password is now stored as
		"R5KR" | version | 3 zero bytes | memory KiB | passes | lanes
		(little endian uint32) | 16 byte salt | BSealedData
	The key is Argon2id of the password (the "data" of the BPasswordKey);
	the header and the keyring's name are the associated data, so neither
	can be swapped. Version 1 seals a flattened BMessage; version 2 (#4699)
	seals an R5KB body (KeyStoreFormat.h). A keyring saved before P13 is
	read once as it is and sealed when it is saved again; a version 1
	keyring is saved again as version 2 once it is opened.
*/
static const uint8 kSealMagic[4] = { 'R', '5', 'K', 'R' };
static const uint8 kSealVersionMessage = 1;
static const uint8 kSealVersion = 2;
static const size_t kSealHeaderSize = 4 + 4 + 3 * 4 + 16;
// A keyring body is never larger than the store it is in.
static const size_t kMaxBodySize = 32 * 1024 * 1024;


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


//! Returns the seal version (1 or 2), or 0 when data is not sealed.
static uint8
read_seal_header(const uint8* data, size_t size, uint8* salt,
	BPasswordHash::Parameters& params)
{
	if (size < kSealHeaderSize + BSealedData::kOverhead
		|| memcmp(data, kSealMagic, 4) != 0
		|| (data[4] != kSealVersionMessage && data[4] != kSealVersion))
		return 0;
	uint32 values[3];
	memcpy(values, data + 8, sizeof(values));
	params.memoryKiB = B_LENDIAN_TO_HOST_INT32(values[0]);
	params.passes = B_LENDIAN_TO_HOST_INT32(values[1]);
	params.lanes = B_LENDIAN_TO_HOST_INT32(values[2]);
	if (params.memoryKiB < BPasswordHash::kMinMemoryKiB
		|| params.memoryKiB > BPasswordHash::kMaxMemoryKiB
		|| params.passes == 0 || params.passes > BPasswordHash::kMaxPasses
		|| params.lanes == 0 || params.lanes > BPasswordHash::kMaxLanes)
		return 0;
	memcpy(salt, data + 20, 16);
	return data[4];
}


static bool
is_r5_body(const uint8* data, size_t size)
{
	return size >= 4 && memcmp(data, BPrivate::kR5BodyMagic, 4) == 0;
}


static void
write_record(R5FormatWriter& writer, uint32 type, uint32 purpose,
	const BString& identifier, const BString& secondaryIdentifier,
	const void* flat, size_t flatSize)
{
	writer.UInt32(type);
	writer.UInt32(purpose);
	writer.String(identifier);
	writer.String(secondaryIdentifier);
	writer.Blob(flat, flatSize);
}


static bool
read_record(R5FormatReader& reader, KeyView& view)
{
	return reader.UInt32(view.type) && reader.UInt32(view.purpose)
		&& reader.String(view.identifier)
		&& reader.String(view.secondaryIdentifier)
		&& reader.Blob(view.flat, view.flatSize, BPrivate::kR5MaxKeySize)
		&& r5_is_plain_flat_message(view.flat, view.flatSize);
}


/*!	BMessage::HasSameData() on two flat keys, as Haiku's RemoveKey()
	compared them, on transient copies that are wiped in place.
*/
static bool
same_key_data(const void* flatOne, size_t sizeOne, const void* flatTwo,
	size_t sizeTwo)
{
	if (sizeOne == sizeTwo && memcmp(flatOne, flatTwo, sizeOne) == 0)
		return true;
	BMessage one;
	BMessage two;
	bool same = r5_unflatten_secret(flatOne, sizeOne, one) == B_OK
		&& r5_unflatten_secret(flatTwo, sizeTwo, two) == B_OK
		&& one.HasSameData(two);
	r5_wipe_message(one);
	r5_wipe_message(two);
	return same;
}
// SPDX-SnippetEnd


Keyring::Keyring()
	:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fKeyCount(0),
// SPDX-SnippetEnd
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
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	fKeyCount(0),
// SPDX-SnippetEnd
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
	// The secure buffers wipe themselves.
	_WipeSecrets();
// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Keyring::ReadFromStore(R5FormatReader& reader)
{
	_WipeSecrets();
	fUnlocked = false;
	fModified = false;

	uint32 flags;
	const uint8* body;
	size_t bodySize;
	if (!reader.String(fName) || fName.IsEmpty() || !reader.UInt32(flags)
		|| !reader.Blob(body, bodySize, kMaxBodySize))
		return B_BAD_DATA;

	fHasUnlockKey = (flags & BPrivate::kR5KeyringHasUnlockKey) != 0;
	fBody.Clear();
	if (bodySize > 0 && fBody.SetTo(body, bodySize) != B_OK)
		return B_NO_MEMORY;

	// A keyring that could not be converted when it was read from an
	// older store is tried again.
	_ConvertLegacyBody();
	return B_OK;
}


status_t
Keyring::WriteToStore(R5FormatWriter& writer)
{
	status_t result = _EncryptToFlatBuffer();
	if (result != B_OK)
		return result;

	writer.String(fName);
	writer.UInt32(fHasUnlockKey ? BPrivate::kR5KeyringHasUnlockKey : 0);
	writer.Blob(fBody.Data(), fBody.Size());
	return writer.Failed() ? B_NO_MEMORY : B_OK;
}


/*!	A keyring from a store written before #4699: "name", "hasUnlockKey",
	and "data" (or "noData"). The data is the flattened container of the
	keys, sealed with the keyring's password since audit P13. A keyring
	without a password of its own is converted at once.
*/
status_t
Keyring::ReadFromMessage(const BMessage& message)
{
	_WipeSecrets();
	fUnlocked = false;
	fModified = false;

	status_t result = message.FindString("name", &fName);
	if (result != B_OK)
		return result;

	result = message.FindBool("hasUnlockKey", &fHasUnlockKey);
	if (result != B_OK)
		return result;

	fBody.Clear();
	if (message.GetBool("noData", false))
		return B_OK;

	ssize_t size;
	const void* data;
	result = message.FindData("data", B_RAW_TYPE, &data, &size);
	if (result != B_OK)
		return result;

	if (size < 0 || (size_t)size > kMaxBodySize)
		return B_ERROR;
	if (size > 0 && fBody.SetTo(data, (size_t)size) != B_OK)
		return B_NO_MEMORY;

	_ConvertLegacyBody();
	return B_OK;
}


/*static*/ status_t
Keyring::ReadStore(const void* payload, size_t size, KeyringList& keyrings)
{
	if (payload == NULL || size < 4)
		return B_BAD_DATA;

	if (memcmp(payload, BPrivate::kR5StoreMagic, 4) == 0) {
		R5FormatReader reader(payload, size);
		uint32 version;
		uint32 count;
		if (!reader.Magic(BPrivate::kR5StoreMagic) || !reader.UInt32(version)
			|| version != BPrivate::kR5StoreVersion || !reader.UInt32(count))
			return B_BAD_DATA;
		for (uint32 i = 0; i < count; i++) {
			Keyring* keyring = new(std::nothrow) Keyring();
			if (keyring == NULL)
				return B_NO_MEMORY;
			status_t status = keyring->ReadFromStore(reader);
			if (status != B_OK) {
				delete keyring;
				return status;
			}
			if (!keyrings.BinaryInsert(keyring, &Keyring::Compare)) {
				delete keyring;
				return B_NO_MEMORY;
			}
		}
		return reader.AtEnd() ? B_OK : B_BAD_DATA;
	}

	// A store written before #4699: a flattened BMessage with one
	// "keyrings" message per keyring. Each keyring is taken from the
	// store's own data, without a copy that would be left behind.
	BMessage store;
	status_t status = r5_unflatten_secret(payload, size, store);
	if (status != B_OK)
		return status;

	const void* flat;
	ssize_t flatSize;
	for (int32 i = 0; store.FindData("keyrings", B_MESSAGE_TYPE, i, &flat,
			&flatSize) == B_OK; i++) {
		BMessage keyringData;
		if (flatSize <= 0 || r5_unflatten_secret(flat, (size_t)flatSize,
				keyringData) != B_OK)
			continue;
		Keyring* keyring = new(std::nothrow) Keyring();
		if (keyring == NULL) {
			r5_wipe_message(keyringData);
			r5_wipe_message(store);
			return B_NO_MEMORY;
		}
		status = keyring->ReadFromMessage(keyringData);
		r5_wipe_message(keyringData);
		if (status != B_OK
			|| !keyrings.BinaryInsert(keyring, &Keyring::Compare)) {
			delete keyring;
			continue;
		}
	}
	r5_wipe_message(store);
	return B_OK;
}


/*static*/ status_t
Keyring::WriteStore(const KeyringList& keyrings, BSecureBuffer& payload)
{
	payload.Clear();
	size_t size = 0;
	for (int32 pass = 0; pass < 2; pass++) {
		R5FormatWriter writer(pass == 0 ? NULL : payload.Data(), size);
		writer.Bytes(BPrivate::kR5StoreMagic, 4);
		writer.UInt32(BPrivate::kR5StoreVersion);
		writer.UInt32((uint32)keyrings.CountItems());
		for (int32 i = 0; i < keyrings.CountItems(); i++) {
			status_t status = keyrings.ItemAt(i)->WriteToStore(writer);
			if (status != B_OK) {
				payload.Clear();
				return status;
			}
		}
		if (writer.Failed() || (pass == 1 && writer.Size() != size)) {
			payload.Clear();
			return B_ERROR;
		}
		if (pass == 0) {
			size = writer.Size();
			status_t status = payload.Allocate(size);
			if (status != B_OK)
				return status;
		}
	}
	return B_OK;
}


status_t
Keyring::Unlock(const BSecureBuffer* unlockKey)
{
	if (fUnlocked)
		return B_OK;

	if (fHasUnlockKey == (unlockKey == NULL))
		return B_BAD_VALUE;

	if (unlockKey != NULL) {
		if (unlockKey->IsEmpty())
			return B_BAD_VALUE;
		status_t status = fUnlockKey.SetTo(unlockKey->Data(),
			unlockKey->Size());
		if (status != B_OK)
			return status;
	}

	status_t result = _DecryptFromFlatBuffer();
	if (result != B_OK) {
		_WipeSecrets();
		return result;
	}

	fUnlocked = true;
	return B_OK;
}
// SPDX-SnippetEnd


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
const BSecureBuffer&
Keyring::UnlockKey() const
{
	return fUnlockKey;
}


status_t
Keyring::SetUnlockKey(const void* flatKey, size_t size)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;
	if (!r5_is_plain_flat_message(flatKey, size)
		|| size > BPrivate::kR5MaxKeySize)
		return B_BAD_VALUE;

	BSecureBuffer unlockKey;
	status_t status = unlockKey.SetTo(flatKey, size);
	if (status == B_OK)
		status = _NewSealKey(unlockKey);
	if (status != B_OK)
		return status;
	// #4699: the old password is wiped when the new one replaces it.
	status = fUnlockKey.SetTo(unlockKey.Data(), unlockKey.Size());
	if (status != B_OK) {
		fSealKey.Clear();
		return status;
	}
	fHasUnlockKey = true;
	fModified = true;
	return B_OK;
}
// SPDX-SnippetEnd


status_t
Keyring::RemoveUnlockKey()
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// #4699: wiped, not only dropped.
	fUnlockKey.Clear();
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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Keyring::FindKey(const BString& identifier, const BString& secondaryIdentifier,
	bool secondaryIdentifierOptional, KeyView* _foundKey) const
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	// An exact match first; with an optional secondary identifier, the
	// first key with this identifier otherwise (as Haiku did).
	R5FormatReader reader(fKeys.Data(), fKeys.Size());
	KeyView first;
	bool hasFirst = false;
	for (uint32 i = 0; i < fKeyCount; i++) {
		KeyView view;
		if (!read_record(reader, view))
			return B_ERROR;
		if (view.identifier != identifier)
			continue;

		if (view.secondaryIdentifier == secondaryIdentifier) {
			if (_foundKey != NULL)
				*_foundKey = view;
			return B_OK;
		}

		if (!hasFirst) {
			first = view;
			hasFirst = true;
		}
	}

	if (secondaryIdentifierOptional && hasFirst) {
		if (_foundKey != NULL)
			*_foundKey = first;
		return B_OK;
	}

	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::FindKey(BKeyType type, BKeyPurpose purpose, uint32 index,
	KeyView& _foundKey) const
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	// The records are kept grouped by identifier, in the order Haiku's
	// BMessage of keys listed them.
	R5FormatReader reader(fKeys.Data(), fKeys.Size());
	for (uint32 i = 0; i < fKeyCount; i++) {
		KeyView view;
		if (!read_record(reader, view))
			return B_ERROR;

		if (type != B_KEY_TYPE_ANY && view.type != (uint32)type)
			continue;
		if (purpose != B_KEY_PURPOSE_ANY && view.purpose != (uint32)purpose)
			continue;

		if (index == 0) {
			_foundKey = view;
			return B_OK;
		}
		index--;
	}

	return B_ENTRY_NOT_FOUND;
}


status_t
Keyring::AddKey(const BString& identifier, const BString& secondaryIdentifier,
	uint32 type, uint32 purpose, const void* flatKey, size_t size)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	if (identifier.IsEmpty() || !r5_is_plain_flat_message(flatKey, size)
		|| size > BPrivate::kR5MaxKeySize)
		return B_BAD_VALUE;

	// Check for collisions.
	if (FindKey(identifier, secondaryIdentifier, false, NULL) == B_OK)
		return B_NAME_IN_USE;

	// The new record goes after the last key with the same identifier, or
	// at the end: the keys stay grouped by identifier.
	R5FormatReader reader(fKeys.Data(), fKeys.Size());
	size_t insertAt = fKeys.Size();
	for (uint32 i = 0; i < fKeyCount; i++) {
		KeyView view;
		if (!read_record(reader, view))
			return B_ERROR;
		if (view.identifier == identifier)
			insertAt = reader.Position();
	}

	R5FormatWriter counter;
	write_record(counter, type, purpose, identifier, secondaryIdentifier,
		flatKey, size);
	if (counter.Failed())
		return B_BAD_VALUE;

	// A new buffer of the exact size; the old one is wiped when it is
	// replaced.
	BSecureBuffer keys;
	status_t result = keys.Allocate(fKeys.Size() + counter.Size());
	if (result != B_OK)
		return result;
	R5FormatWriter writer(keys.Data(), keys.Size());
	writer.Bytes(fKeys.Data(), insertAt);
	write_record(writer, type, purpose, identifier, secondaryIdentifier,
		flatKey, size);
	writer.Bytes(fKeys.Data() + insertAt, fKeys.Size() - insertAt);
	if (writer.Failed() || writer.Size() != keys.Size())
		return B_ERROR;

	result = fKeys.SetTo(keys.Data(), keys.Size());
	if (result != B_OK)
		return result;
	fKeyCount++;
	fModified = true;
	return B_OK;
}


status_t
Keyring::RemoveKey(const BString& identifier, const void* flatKey, size_t size)
{
	if (!fUnlocked)
		return B_NOT_ALLOWED;

	R5FormatReader reader(fKeys.Data(), fKeys.Size());
	for (uint32 i = 0; i < fKeyCount; i++) {
		size_t start = reader.Position();
		KeyView view;
		if (!read_record(reader, view))
			return B_ERROR;
		if (view.identifier != identifier)
			continue;

		// We require an exact match.
		if (!same_key_data(view.flat, view.flatSize, flatKey, size))
			continue;

		size_t end = reader.Position();
		size_t remaining = fKeys.Size() - (end - start);
		if (remaining == 0) {
			fKeys.Clear();
		} else {
			BSecureBuffer keys;
			status_t result = keys.Allocate(remaining);
			if (result != B_OK)
				return result;
			memcpy(keys.Data(), fKeys.Data(), start);
			memcpy(keys.Data() + start, fKeys.Data() + end,
				fKeys.Size() - end);
			result = fKeys.SetTo(keys.Data(), keys.Size());
			if (result != B_OK)
				return result;
		}
		fKeyCount--;
		fModified = true;
		return B_OK;
	}

	return B_ENTRY_NOT_FOUND;
}
// SPDX-SnippetEnd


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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
Keyring::_EncryptToFlatBuffer()
{
	if (!fModified)
		return B_OK;

	if (!fUnlocked)
		return B_NOT_ALLOWED;

	BSecureBuffer plain;
	status_t result = _EncodeBody(plain);
	if (result != B_OK)
		return result;

	if (!fHasUnlockKey) {
		// A keyring without a password of its own stays in the clear here,
		// in secure memory; the whole store is sealed with the master key
		// when it is written.
		result = fBody.SetTo(plain.Data(), plain.Size());
		if (result != B_OK)
			return result;
		fModified = false;
		return B_OK;
	}

	// Sealed with the keyring's own password (audit P13).
	if (fSealKey.IsEmpty())
		return B_NOT_ALLOWED;
	uint8 header[kSealHeaderSize];
	write_seal_header(header, fSealSalt, fSealParams);
	BMallocIO aad;
	aad.Write(header, sizeof(header));
	aad.Write(fName.String(), fName.Length());

	BSecureBuffer sealed;
	size_t capacity = kSealHeaderSize + plain.Size() + BSealedData::kOverhead;
	result = sealed.Allocate(capacity);
	size_t sealedSize = 0;
	if (result == B_OK) {
		memcpy(sealed.Data(), header, sizeof(header));
		result = BSealedData::Seal(fSealKey, plain.Data(), plain.Size(),
			aad.Buffer(), aad.BufferLength(), sealed.Data() + kSealHeaderSize,
			capacity - kSealHeaderSize, &sealedSize);
	}
	plain.Clear();
	if (result == B_OK)
		result = fBody.SetTo(sealed.Data(), kSealHeaderSize + sealedSize);
	if (result != B_OK)
		return result;

	fModified = false;
	return B_OK;
}


status_t
Keyring::_DecryptFromFlatBuffer()
{
	fKeys.Clear();
	fKeyCount = 0;
	fApplications.MakeEmpty();

	if (fBody.IsEmpty())
		return B_OK;

	const uint8* data = fBody.Data();
	size_t size = fBody.Size();
	status_t result;

	if (!fHasUnlockKey) {
		if (is_r5_body(data, size))
			return _DecodeBody(data, size);
		// Saved before #4699: converted, and saved again in R5KB.
		result = _DecodeLegacyContainer(data, size);
		if (result == B_OK)
			fModified = true;
		return result;
	}

	uint8 salt[16];
	BPasswordHash::Parameters params;
	uint8 version = read_seal_header(data, size, salt, params);
	if (version == 0) {
		// Saved before the keyring was sealed: read it as it is, and seal
		// it with this password when it is saved.
		result = _DecodeLegacyContainer(data, size);
		if (result == B_OK)
			result = _NewSealKey(fUnlockKey);
		if (result == B_OK)
			fModified = true;
		return result;
	}

	result = _DeriveSealKey(fUnlockKey, salt, params);
	if (result != B_OK)
		return result;
	BMallocIO aad;
	aad.Write(data, kSealHeaderSize);
	aad.Write(fName.String(), fName.Length());
	BSecureBuffer plain;
	result = BSealedData::Open(fSealKey, data + kSealHeaderSize,
		size - kSealHeaderSize, aad.Buffer(), aad.BufferLength(), plain);
	if (result != B_OK) {
		// The wrong password: nothing is opened.
		fSealKey.Clear();
		return B_NOT_ALLOWED;
	}

	if (version == kSealVersion)
		return _DecodeBody(plain.Data(), plain.Size());

	// Version 1 sealed a flattened BMessage: converted, and sealed again
	// as version 2 when it is saved.
	result = _DecodeLegacyContainer(plain.Data(), plain.Size());
	if (result == B_OK)
		fModified = true;
	return result;
}


status_t
Keyring::_DeriveSealKey(const BSecureBuffer& unlockKey, const uint8* salt,
	const BPasswordHash::Parameters& params)
{
	BMessage keyMessage;
	status_t status = r5_unflatten_secret(unlockKey.Data(), unlockKey.Size(),
		keyMessage);
	if (status != B_OK)
		return B_BAD_VALUE;

	const void* password = NULL;
	ssize_t length = 0;
	if (keyMessage.FindData("data", B_RAW_TYPE, &password, &length) != B_OK
		|| password == NULL || length <= 0) {
		r5_wipe_message(keyMessage);
		return B_BAD_VALUE;
	}
	fSealKey.Clear();
	status = BPasswordHash::DeriveKey(password, (size_t)length,
		salt, 16, params, fSealKey, BSealedData::kKeySize);
	r5_wipe_message(keyMessage);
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
Keyring::_NewSealKey(const BSecureBuffer& unlockKey)
{
	uint8 salt[16];
	status_t status = BRandom::Fill(salt, sizeof(salt));
	if (status != B_OK)
		return status;
	return _DeriveSealKey(unlockKey, salt,
		BPasswordHash::DefaultParameters());
}


void
Keyring::_WipeSecrets()
{
	fSealKey.Clear();
	fUnlockKey.Clear();
	fKeys.Clear();
	fKeyCount = 0;
	fApplications.MakeEmpty();
}


//! The keyring's keys and applications as an R5KB body.
status_t
Keyring::_EncodeBody(BSecureBuffer& body)
{
	body.Clear();
	BSecureBuffer applications;
	status_t result = r5_flatten_secure(fApplications, applications);
	if (result != B_OK)
		return result;

	size_t size = 0;
	for (int32 pass = 0; pass < 2; pass++) {
		R5FormatWriter writer(pass == 0 ? NULL : body.Data(), size);
		writer.Bytes(BPrivate::kR5BodyMagic, 4);
		writer.UInt32(BPrivate::kR5BodyVersion);
		writer.Blob(applications.Data(), applications.Size());
		writer.UInt32(fKeyCount);
		writer.Blob(fKeys.Data(), fKeys.Size());
		if (writer.Failed() || (pass == 1 && writer.Size() != size)) {
			body.Clear();
			return B_ERROR;
		}
		if (pass == 0) {
			size = writer.Size();
			result = body.Allocate(size);
			if (result != B_OK)
				return result;
		}
	}
	return B_OK;
}


status_t
Keyring::_DecodeBody(const uint8* data, size_t size)
{
	R5FormatReader reader(data, size);
	uint32 version;
	const uint8* applications;
	size_t applicationsSize;
	uint32 count;
	const uint8* keys;
	size_t keysSize;
	if (!reader.Magic(BPrivate::kR5BodyMagic) || !reader.UInt32(version)
		|| version != BPrivate::kR5BodyVersion
		|| !reader.Blob(applications, applicationsSize, kMaxBodySize)
		|| !reader.UInt32(count)
		|| !reader.Blob(keys, keysSize, kMaxBodySize) || !reader.AtEnd())
		return B_BAD_DATA;

	// Every record must be whole, and the last one must end the keys.
	R5FormatReader check(keys, keysSize);
	for (uint32 i = 0; i < count; i++) {
		KeyView view;
		if (!read_record(check, view))
			return B_BAD_DATA;
	}
	if (!check.AtEnd())
		return B_BAD_DATA;

	status_t result = fApplications.Unflatten(applications, applicationsSize);
	if (result != B_OK) {
		fApplications.MakeEmpty();
		return result;
	}

	if (keysSize == 0)
		fKeys.Clear();
	else {
		result = fKeys.SetTo(keys, keysSize);
		if (result != B_OK) {
			fApplications.MakeEmpty();
			return result;
		}
	}
	fKeyCount = count;
	return B_OK;
}


/*!	The keys as Haiku and R5 before #4699 kept them: a flattened container
	with a "data" message (one field per identifier, one message per key)
	and an "applications" message. Each key is taken from the container's
	own data as it is; the copies made to read the container are wiped in
	place.
*/
status_t
Keyring::_DecodeLegacyContainer(const uint8* data, size_t size)
{
	BMessage container;
	status_t result = r5_unflatten_secret(data, size, container);
	if (result != B_OK)
		return result;

	const void* keysFlat = NULL;
	ssize_t keysFlatSize = 0;
	BMessage keys;
	result = container.FindData("data", B_MESSAGE_TYPE, &keysFlat,
		&keysFlatSize);
	if (result == B_OK && keysFlatSize <= 0)
		result = B_BAD_DATA;
	if (result == B_OK)
		result = r5_unflatten_secret(keysFlat, (size_t)keysFlatSize, keys);
	if (result == B_OK)
		result = container.FindMessage("applications", &fApplications);

	BSecureBuffer records;
	uint32 count = 0;
	size_t recordsSize = 0;
	for (int32 pass = 0; pass < 2 && result == B_OK; pass++) {
		R5FormatWriter writer(pass == 0 ? NULL : records.Data(),
			recordsSize);
		count = 0;
		char* identifier = NULL;
		int32 valueCount = 0;
		for (int32 i = 0; result == B_OK && keys.GetInfo(B_MESSAGE_TYPE, i,
				&identifier, NULL, &valueCount) == B_OK; i++) {
			BString identifierString(identifier);
			for (int32 j = 0; j < valueCount; j++) {
				const void* flat = NULL;
				ssize_t flatSize = 0;
				result = keys.FindData(identifier, B_MESSAGE_TYPE, j, &flat,
					&flatSize);
				if (result != B_OK)
					break;
				if (flatSize <= 0 || (size_t)flatSize > BPrivate::kR5MaxKeySize) {
					result = B_BAD_DATA;
					break;
				}
				BString secondaryIdentifier;
				uint32 type;
				uint32 purpose;
				result = BPrivate::r5_read_key_fields(flat,
					(size_t)flatSize, NULL, &secondaryIdentifier, type,
					purpose);
				if (result != B_OK)
					break;
				write_record(writer, type, purpose, identifierString,
					secondaryIdentifier, flat, (size_t)flatSize);
				count++;
			}
		}
		if (result == B_OK && (writer.Failed()
				|| (pass == 1 && writer.Size() != recordsSize)))
			result = B_ERROR;
		if (result == B_OK && pass == 0) {
			recordsSize = writer.Size();
			if (recordsSize > 0)
				result = records.Allocate(recordsSize);
		}
	}

	if (result == B_OK && recordsSize > 0)
		result = fKeys.SetTo(records.Data(), records.Size());
	if (result == B_OK)
		fKeyCount = count;
	else {
		fKeys.Clear();
		fKeyCount = 0;
		fApplications.MakeEmpty();
	}

	r5_wipe_message(keys);
	r5_wipe_message(container);
	return result;
}


/*!	A keyring without a password of its own that is still in the format
	from before #4699 is converted as soon as it is read: opened, and saved
	again as R5KB. One with a password of its own can only be converted
	when it is opened with that password. When the conversion fails, the
	body stays as it was.
*/
status_t
Keyring::_ConvertLegacyBody()
{
	if (fHasUnlockKey || fUnlocked || fBody.IsEmpty()
		|| is_r5_body(fBody.Data(), fBody.Size()))
		return B_OK;

	status_t result = Unlock(NULL);
	if (result != B_OK)
		return result;
	result = _EncryptToFlatBuffer();
	_WipeSecrets();
	fUnlocked = false;
	// A body that could not be written again stays as it was, and is not
	// marked as changed while the keyring is locked.
	fModified = false;
	return result;
}
// SPDX-SnippetEnd
