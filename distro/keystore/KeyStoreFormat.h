/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * #4699: the key store's own record format. keystore_server keeps its keys
 * in BSecureBuffers in this format, not in BMessages: a BMessage copies its
 * data when it grows (realloc) and when a message is added to another one
 * (AddMessage), and frees those copies without wiping them.
 *
 * All numbers are little endian uint32. A string or a blob is its length
 * (uint32) followed by its bytes, without a terminating zero.
 *
 * Store payload (inside the R5KS version 3 seal, KeyStoreProtocol.h):
 *   "R5KD" | version 1 | keyring count
 *   per keyring: name (string) | flags (uint32, bit 0 = has unlock key)
 *                | body (blob, empty when the keyring has no data)
 *
 * Keyring body without a password of its own ("R5KB"):
 *   "R5KB" | version 1 | applications (blob, a flattened BMessage; no
 *   secrets) | key count | key records (blob)
 *
 * Key record:
 *   type | purpose | identifier (string) | secondary identifier (string)
 *   | key (blob: the key exactly as the application flattened it)
 *
 * A keyring with a password of its own keeps an "R5KR" version 2 body
 * (Keyring.cpp): the R5KB body sealed with the key derived from that
 * password.
 */
#ifndef _R5_KEYSTORE_FORMAT_H
#define _R5_KEYSTORE_FORMAT_H


#include <Message.h>
#include <R5Security.h>
#include <String.h>
#include <SupportDefs.h>


namespace BPrivate {


static const uint8 kR5StoreMagic[4] = { 'R', '5', 'K', 'D' };
static const uint32 kR5StoreVersion = 1;
static const uint8 kR5BodyMagic[4] = { 'R', '5', 'K', 'B' };
static const uint32 kR5BodyVersion = 1;
static const uint32 kR5KeyringHasUnlockKey = 0x1;

// Limits for what is read back, so a damaged file cannot ask for more.
static const size_t kR5MaxKeySize = 1024 * 1024;
static const size_t kR5MaxNameSize = 64 * 1024;


/*!	Writes records into a buffer, or only counts their size when the buffer
	is NULL. The same code runs twice: once to size a BSecureBuffer, once to
	fill it, so the buffer never grows and leaves no copy behind.
*/
class R5FormatWriter {
public:
								R5FormatWriter(uint8* buffer = NULL,
									size_t capacity = 0);

			void				Bytes(const void* data, size_t size);
			void				UInt32(uint32 value);
			void				String(const char* string, size_t length);
			void				String(const BString& string);
			void				Blob(const void* data, size_t size);

			size_t				Size() const { return fPosition; }
			bool				Failed() const { return fFailed; }

private:
			uint8*				fBuffer;
			size_t				fCapacity;
			size_t				fPosition;
			bool				fFailed;
};


class R5FormatReader {
public:
								R5FormatReader(const void* data, size_t size);

			bool				Bytes(const uint8*& _data, size_t size);
			bool				UInt32(uint32& _value);
			bool				String(BString& _string,
									size_t maxSize = kR5MaxNameSize);
			bool				Blob(const uint8*& _data, size_t& _size,
									size_t maxSize);
			bool				Magic(const uint8 magic[4]);

			size_t				Position() const { return fPosition; }
			size_t				Remaining() const { return fSize - fPosition; }
			bool				AtEnd() const { return fPosition == fSize; }

private:
			const uint8*		fData;
			size_t				fSize;
			size_t				fPosition;
};


// The flat key an application sent: Haiku's native message format and not
// passed by area. Anything else is refused before it is stored.
bool			r5_is_plain_flat_message(const void* flat, size_t size);

// Unflattens a checked flat message (above) in one exact allocation. The
// message must be wiped with r5_wipe_message() before it goes away.
status_t		r5_unflatten_secret(const void* flat, size_t size,
					BMessage& message);

// Flattens a message in one piece into secure memory of the exact size.
status_t		r5_flatten_secure(const BMessage& message,
					BSecurityKit::BSecureBuffer& out);

// Wipes all the data a message keeps (names and values) in place, then
// empties it. A message whose data lies in a read-only area (a large
// message received by area) is only emptied.
void			r5_wipe_message(BMessage& message);

// Wipes the values of one field in place, without moving the rest of the
// message. Skipped for a message received by area (read-only).
void			r5_wipe_message_field(BMessage& message, const char* name);

// The fields a key record keeps beside the flat key: "identifier" (needed
// when identifier is not NULL), "secondaryIdentifier" (empty if absent),
// "type" and "purpose". Read from a transient copy that is wiped in place.
status_t		r5_read_key_fields(const void* flat, size_t size,
					BString* identifier, BString* secondaryIdentifier,
					uint32& type, uint32& purpose);

// A copy of a flat key with its "identifier" and "secondaryIdentifier"
// replaced, as the master keyring keeps a keyring's password. The secret
// "data" is added last, so the message only grows before it holds it. An
// empty flatKey gives a key with only the two identifiers, as before.
status_t		r5_retag_key(const BSecurityKit::BSecureBuffer& flatKey,
					const char* identifier, const char* secondaryIdentifier,
					BSecurityKit::BSecureBuffer& out);


}	// namespace BPrivate


#endif	// _R5_KEYSTORE_FORMAT_H
