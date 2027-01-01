/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CastMessage.h"


namespace {


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2019 The Chromium Authors
// SPDX-License-Identifier: BSD-3-Clause
// The numbers of the fields, from cast_channel.proto (message CastMessage).
enum {
	kFieldVersion		= 1,
	kFieldSource		= 2,
	kFieldDestination	= 3,
	kFieldNamespace		= 4,
	kFieldPayloadType	= 5,
	kFieldText			= 6,
	kFieldBinary		= 7
};
// SPDX-SnippetEnd


// How protobuf writes a value: the lowest three bits of a field's key.
enum {
	kWireNumber	= 0,
	kWire64Bits	= 1,
	kWireBytes	= 2,
	kWire32Bits	= 5
};


void
write_number(std::string& data, uint64_t value)
{
	while (value >= 0x80) {
		data += (char)(uint8_t)(value | 0x80);
		value >>= 7;
	}
	data += (char)(uint8_t)value;
}


void
write_number_field(std::string& data, int field, uint64_t value)
{
	write_number(data, (uint64_t)(field << 3 | kWireNumber));
	write_number(data, value);
}


void
write_text_field(std::string& data, int field, const std::string& text)
{
	write_number(data, (uint64_t)(field << 3 | kWireBytes));
	write_number(data, text.size());
	data += text;
}


class Reader {
public:
	Reader(const uint8_t* data, size_t size)
		:
		fData(data),
		fLeft(size)
	{
	}

	bool AtEnd() const
	{
		return fLeft == 0;
	}

	bool Number(uint64_t& _value)
	{
		_value = 0;
		for (int shift = 0; shift < 64; shift += 7) {
			if (fLeft == 0)
				return false;
			const uint8_t byte = *fData;
			Skip(1);
			// Only the lowest bit of the tenth byte fits.
			if (shift == 63 && byte > 1)
				return false;
			_value |= (uint64_t)(byte & 0x7f) << shift;
			if ((byte & 0x80) == 0)
				return true;
		}
		return false;
	}

	bool Skip(size_t size)
	{
		if (size > fLeft)
			return false;
		fData += size;
		fLeft -= size;
		return true;
	}

	bool Bytes(std::string& _bytes)
	{
		uint64_t size;
		if (!Number(size) || size > fLeft)
			return false;
		_bytes.assign((const char*)fData, (size_t)size);
		return Skip((size_t)size);
	}

private:
			const uint8_t*		fData;
			size_t				fLeft;
};


} // namespace


int32_t
cast_message_length(const uint8_t* header)
{
	const uint32_t length = (uint32_t)header[0] << 24
		| (uint32_t)header[1] << 16 | (uint32_t)header[2] << 8 | header[3];
	if (length == 0 || length > kCastMaxMessage)
		return -1;
	return (int32_t)length;
}


bool
cast_message_write(const CastMessage& message, std::string& _data)
{
	std::string body;
	write_number_field(body, kFieldVersion, 0);
	write_text_field(body, kFieldSource, message.source);
	write_text_field(body, kFieldDestination, message.destination);
	write_text_field(body, kFieldNamespace, message.space);
	write_number_field(body, kFieldPayloadType, 0);
	write_text_field(body, kFieldText, message.text);
	if (body.size() > kCastMaxMessage)
		return false;

	const uint32_t length = (uint32_t)body.size();
	_data.clear();
	_data += (char)(uint8_t)(length >> 24);
	_data += (char)(uint8_t)(length >> 16);
	_data += (char)(uint8_t)(length >> 8);
	_data += (char)(uint8_t)length;
	_data += body;
	return true;
}


bool
cast_message_read(const uint8_t* data, size_t size, CastMessage& _message)
{
	if (size == 0 || size > kCastMaxMessage)
		return false;

	_message = CastMessage();
	uint32_t seen = 0;
	Reader reader(data, size);
	while (!reader.AtEnd()) {
		uint64_t key;
		if (!reader.Number(key))
			return false;
		const uint64_t field = key >> 3;
		const int wire = (int)(key & 7);
		if (field == 0 || field > 0x1fffffff)
			return false;

		uint64_t number;
		std::string bytes;
		switch (wire) {
			case kWireNumber:
				if (!reader.Number(number))
					return false;
				break;
			case kWire64Bits:
				if (!reader.Skip(8))
					return false;
				break;
			case kWire32Bits:
				if (!reader.Skip(4))
					return false;
				break;
			case kWireBytes:
				if (!reader.Bytes(bytes))
					return false;
				break;
			default:
				return false;
		}

		// A field that is not known is skipped: a newer device may send one.
		int expected;
		switch (field) {
			case kFieldVersion:
			case kFieldPayloadType:
				expected = kWireNumber;
				break;
			case kFieldSource:
			case kFieldDestination:
			case kFieldNamespace:
			case kFieldText:
			case kFieldBinary:
				expected = kWireBytes;
				break;
			default:
				continue;
		}
		if (wire != expected)
			return false;
		seen |= 1U << field;

		if (field == kFieldSource)
			_message.source.swap(bytes);
		else if (field == kFieldDestination)
			_message.destination.swap(bytes);
		else if (field == kFieldNamespace)
			_message.space.swap(bytes);
		else if (field == kFieldText)
			_message.text.swap(bytes);
	}

	const uint32_t required = 1U << kFieldVersion | 1U << kFieldSource
		| 1U << kFieldDestination | 1U << kFieldNamespace
		| 1U << kFieldPayloadType;
	return (seen & required) == required && cast_is_utf8(_message.source)
		&& cast_is_utf8(_message.destination) && cast_is_utf8(_message.space)
		&& cast_is_utf8(_message.text);
}


/*!	A 0 byte is refused as well: these texts end up in C strings. */
bool
cast_is_utf8(const std::string& text)
{
	for (size_t i = 0; i < text.size();) {
		const uint8_t first = (uint8_t)text[i++];
		if (first == 0)
			return false;
		if (first < 0x80)
			continue;

		int more;
		uint32_t code;
		uint32_t least;
		if ((first & 0xe0) == 0xc0) {
			more = 1;
			code = first & 0x1f;
			least = 0x80;
		} else if ((first & 0xf0) == 0xe0) {
			more = 2;
			code = first & 0x0f;
			least = 0x800;
		} else if ((first & 0xf8) == 0xf0) {
			more = 3;
			code = first & 0x07;
			least = 0x10000;
		} else
			return false;

		for (; more > 0; more--) {
			if (i == text.size() || ((uint8_t)text[i] & 0xc0) != 0x80)
				return false;
			code = code << 6 | ((uint8_t)text[i++] & 0x3f);
		}
		if (code < least || code > 0x10ffff
			|| (code >= 0xd800 && code <= 0xdfff)) {
			return false;
		}
	}
	return true;
}
