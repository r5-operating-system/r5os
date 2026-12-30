/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_CAST_MESSAGE_H
#define R5_CAST_MESSAGE_H


#include <stddef.h>
#include <stdint.h>

#include <string>


// One message on the connection with a TV (docs/design/CHROMECAST.md): four
// bytes with the length, the highest byte first, and then a small protobuf
// message. Only text is used; it is JSON. This part needs nothing of R5, so
// scripts/test-cast-message.cpp runs it on a PC.
//
// The seven fields and their numbers are those of cast_channel.proto in Open
// Screen (see distro/cast/THIRD_PARTY.md).


static const size_t kCastHeaderSize = 4;
// The largest message, without the four bytes. A device refuses a larger one.
static const size_t kCastMaxMessage = 65536;


struct CastMessage {
			std::string			source;
			std::string			destination;
			std::string			space;
			std::string			text;
};


// The length that the four bytes give, or -1 when that is no message.
int32_t	cast_message_length(const uint8_t* header);

// The message with its four bytes. False when it is too large.
bool	cast_message_write(const CastMessage& message, std::string& _data);

// Reads one message, without the four bytes. False when it is broken, when a
// field is missing, or when a text is not UTF-8. A message with binary
// contents is a message with an empty text.
bool	cast_message_read(const uint8_t* data, size_t size,
			CastMessage& _message);

bool	cast_is_utf8(const std::string& text);


#endif	// R5_CAST_MESSAGE_H
