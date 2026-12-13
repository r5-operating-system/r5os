/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * #4699: the key store's own record format (KeyStoreFormat.h).
 */


#include "KeyStoreFormat.h"

#include <Key.h>
#include <MessagePrivate.h>

#include <stdint.h>
#include <string.h>


using BSecurityKit::BSecureBuffer;


namespace BPrivate {


// MESSAGE_FORMAT_HAIKU (MessageAdapter.h): BMessage's own flat format.
static const uint32 kMessageFormatHaiku = '1FMH';


R5FormatWriter::R5FormatWriter(uint8* buffer, size_t capacity)
	:
	fBuffer(buffer),
	fCapacity(capacity),
	fPosition(0),
	fFailed(false)
{
}


void
R5FormatWriter::Bytes(const void* data, size_t size)
{
	if (fFailed)
		return;
	if (size > SIZE_MAX - fPosition) {
		fFailed = true;
		return;
	}
	if (fBuffer != NULL) {
		if (fPosition + size > fCapacity) {
			fFailed = true;
			return;
		}
		if (size > 0)
			memcpy(fBuffer + fPosition, data, size);
	}
	fPosition += size;
}


void
R5FormatWriter::UInt32(uint32 value)
{
	uint8 bytes[4] = {
		(uint8)(value & 0xff), (uint8)((value >> 8) & 0xff),
		(uint8)((value >> 16) & 0xff), (uint8)((value >> 24) & 0xff)
	};
	Bytes(bytes, sizeof(bytes));
}


void
R5FormatWriter::String(const char* string, size_t length)
{
	Blob(string, length);
}


void
R5FormatWriter::String(const BString& string)
{
	Blob(string.String(), (size_t)string.Length());
}


void
R5FormatWriter::Blob(const void* data, size_t size)
{
	if (size > 0xffffffffUL) {
		fFailed = true;
		return;
	}
	UInt32((uint32)size);
	Bytes(data, size);
}


R5FormatReader::R5FormatReader(const void* data, size_t size)
	:
	fData((const uint8*)data),
	fSize(data != NULL ? size : 0),
	fPosition(0)
{
}


bool
R5FormatReader::Bytes(const uint8*& _data, size_t size)
{
	if (size > fSize - fPosition)
		return false;
	_data = fData + fPosition;
	fPosition += size;
	return true;
}


bool
R5FormatReader::UInt32(uint32& _value)
{
	const uint8* bytes;
	if (!Bytes(bytes, 4))
		return false;
	_value = (uint32)bytes[0] | ((uint32)bytes[1] << 8)
		| ((uint32)bytes[2] << 16) | ((uint32)bytes[3] << 24);
	return true;
}


bool
R5FormatReader::String(BString& _string, size_t maxSize)
{
	const uint8* data;
	size_t size;
	if (!Blob(data, size, maxSize))
		return false;
	if (memchr(data, '\0', size) != NULL)
		return false;
	_string.SetTo((const char*)data, (int32)size);
	return _string.Length() == (int32)size;
}


bool
R5FormatReader::Blob(const uint8*& _data, size_t& _size, size_t maxSize)
{
	uint32 size;
	if (!UInt32(size) || size > maxSize)
		return false;
	_size = size;
	return Bytes(_data, size);
}


bool
R5FormatReader::Magic(const uint8 magic[4])
{
	const uint8* bytes;
	return Bytes(bytes, 4) && memcmp(bytes, magic, 4) == 0;
}


bool
r5_is_plain_flat_message(const void* flat, size_t size)
{
	if (flat == NULL || size < sizeof(BMessage::message_header))
		return false;
	BMessage::message_header header;
	memcpy(&header, flat, sizeof(header));
	return header.format == kMessageFormatHaiku
		&& (header.flags & MESSAGE_FLAG_PASS_BY_AREA) == 0;
}


status_t
r5_unflatten_secret(const void* flat, size_t size, BMessage& message)
{
	if (!r5_is_plain_flat_message(flat, size))
		return B_BAD_DATA;
	// One allocation each for the fields and the data, of the exact size
	// (BMessage::Unflatten()); nothing is reallocated.
	status_t status = message.Unflatten(flat, size);
	if (status != B_OK)
		r5_wipe_message(message);
	return status;
}


status_t
r5_flatten_secure(const BMessage& message, BSecureBuffer& out)
{
	ssize_t size = message.FlattenedSize();
	if (size <= 0)
		return B_ERROR;
	status_t status = out.Allocate((size_t)size);
	if (status == B_OK)
		status = message.Flatten((char*)out.Data(), size);
	if (status != B_OK)
		out.Clear();
	return status;
}


static bool
owns_writable_data(BMessage& message)
{
	BMessage::Private messagePrivate(message);
	BMessage::message_header* header = messagePrivate.GetMessageHeader();
	return header != NULL && header->message_area < 0
		&& messagePrivate.GetMessageData() != NULL;
}


void
r5_wipe_message(BMessage& message)
{
	if (owns_writable_data(message)) {
		BMessage::Private messagePrivate(message);
		BSecureBuffer::WipeMemory(messagePrivate.GetMessageData(),
			messagePrivate.GetMessageHeader()->data_size);
	}
	message.MakeEmpty();
}


void
r5_wipe_message_field(BMessage& message, const char* name)
{
	if (name == NULL || !owns_writable_data(message))
		return;
	type_code type;
	int32 count;
	if (message.GetInfo(name, &type, &count) != B_OK)
		return;
	for (int32 i = 0; i < count; i++) {
		const void* data = NULL;
		ssize_t size = 0;
		if (message.FindData(name, type, i, &data, &size) == B_OK && size > 0)
			BSecureBuffer::WipeMemory(const_cast<void*>(data), (size_t)size);
	}
}


status_t
r5_read_key_fields(const void* flat, size_t size, BString* identifier,
	BString* secondaryIdentifier, uint32& type, uint32& purpose)
{
	BMessage key;
	status_t status = r5_unflatten_secret(flat, size, key);
	if (status != B_OK)
		return status;
	if (identifier != NULL && key.FindString("identifier", identifier) != B_OK)
		status = B_BAD_VALUE;
	if (secondaryIdentifier != NULL)
		*secondaryIdentifier = key.GetString("secondaryIdentifier", "");
	type = key.GetUInt32("type", B_KEY_TYPE_GENERIC);
	purpose = key.GetUInt32("purpose", B_KEY_PURPOSE_GENERIC);
	r5_wipe_message(key);
	return status;
}


static status_t
copy_field(const BMessage& source, const char* name, BMessage& target)
{
	type_code type;
	int32 count;
	bool fixedSize;
	status_t status = source.GetInfo(name, &type, &count, &fixedSize);
	for (int32 i = 0; status == B_OK && i < count; i++) {
		const void* data = NULL;
		ssize_t size = 0;
		status = source.FindData(name, type, i, &data, &size);
		if (status == B_OK)
			status = target.AddData(name, type, data, size, fixedSize);
	}
	return status;
}


status_t
r5_retag_key(const BSecureBuffer& flatKey, const char* identifier,
	const char* secondaryIdentifier, BSecureBuffer& out)
{
	out.Clear();
	BMessage source;
	status_t status = B_OK;
	if (!flatKey.IsEmpty())
		status = r5_unflatten_secret(flatKey.Data(), flatKey.Size(), source);
	if (status != B_OK)
		return status;

	BMessage target;
	char* name = NULL;
	for (int32 i = 0; status == B_OK
			&& source.GetInfo(B_ANY_TYPE, i, &name, NULL, NULL) == B_OK; i++) {
		if (strcmp(name, "identifier") == 0
			|| strcmp(name, "secondaryIdentifier") == 0
			|| strcmp(name, "data") == 0)
			continue;
		status = copy_field(source, name, target);
	}
	if (status == B_OK)
		status = target.AddString("identifier", identifier);
	if (status == B_OK)
		status = target.AddString("secondaryIdentifier", secondaryIdentifier);
	if (status == B_OK && source.HasData("data", B_ANY_TYPE))
		status = copy_field(source, "data", target);
	if (status == B_OK)
		status = r5_flatten_secure(target, out);

	r5_wipe_message(target);
	r5_wipe_message(source);
	return status;
}


}	// namespace BPrivate
