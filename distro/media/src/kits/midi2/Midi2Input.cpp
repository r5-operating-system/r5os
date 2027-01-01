/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <string.h>

#include <Midi2Defs.h>
#include <Midi2Input.h>

// The USB driver does the same translation for a MIDI 2.0 device.
#include "../../add-ons/kernel/drivers/midi/usb_midi/usb_midi_velocity.h"


static_assert(sizeof(usb_midi_translate_state)
		== sizeof(((midi2_input*)NULL)->channels),
	"midi2_input::channels holds the state of the translation");


//!	How many bytes follow a status byte, or -1 when MIDI 1.0 has no such message.
static int
data_bytes(uint8 status)
{
	if (status < 0xf0)
		return (status & 0xe0) == 0xc0 ? 1 : 2;
	switch (status) {
		case 0xf1:
		case 0xf3:
			return 1;
		case 0xf2:
			return 2;
		case 0xf6:
			return 0;
		default:
			return -1;
	}
}


static void
system_packet(uint8 status, const uint8* data, int count, uint32 words[4])
{
	words[0] = (0x1u << 28) | ((uint32)status << 16);
	if (count > 0)
		words[0] |= (uint32)data[0] << 8;
	if (count > 1)
		words[0] |= data[1];
}


//!	The SysEx bytes that wait, as one packet. Returns its length in words.
static size_t
sysex_packet(midi2_input* input, bool last, uint32 words[4])
{
	size_t count = 0;
	midi2_encode_sysex(input->sysex, input->sysexCount, words, 2, &count);
	// 0 is a whole message, 1 the first part, 2 a next part and 3 the last one
	uint32 status = last ? 3 : 2;
	if (!input->sysexStarted)
		status = last ? 0 : 1;
	words[0] = (words[0] & ~(0xfu << 20)) | (status << 20);
	input->sysexCount = 0;
	input->sysexStarted = !last;
	input->inSysex = !last;
	return count;
}


//!	A whole message. Returns the length of its packet in words.
static size_t
message_packet(midi2_input* input, uint32 words[4])
{
	if (input->status >= 0xf0) {
		system_packet(input->status, input->data, input->count, words);
		input->status = 0;
		return 1;
	}

	const uint8 second = input->count > 1 ? input->data[1] : 0;
	const int count = usb_midi_translate_channel(input->protocol,
		input->status, input->data[0], second,
		(usb_midi_translate_state*)input->channels, words);
	if (count > 0)
		return count;
	if (count < 0) {
		// A bank or the number of a parameter. It goes with a later message.
		return 0;
	}
	words[0] = (0x2u << 28) | ((uint32)input->status << 16)
		| ((uint32)input->data[0] << 8) | second;
	return 1;
}


void
midi2_input_init(midi2_input* input, uint8 protocol)
{
	if (input == NULL)
		return;
	memset(input, 0, sizeof(*input));
	input->protocol = protocol;
}


status_t
midi2_input_add(midi2_input* input, const uint8* bytes, size_t length,
	size_t* _used, uint32 words[4], size_t* _wordCount)
{
	if (input == NULL || (bytes == NULL && length > 0) || _used == NULL
		|| words == NULL || _wordCount == NULL) {
		return B_BAD_VALUE;
	}

	*_wordCount = 0;
	for (size_t i = 0; i < length; i++) {
		const uint8 byte = bytes[i];
		if (byte >= 0xf8) {
			// A clock message can come between the bytes of another one.
			if (byte == 0xf9 || byte == 0xfd)
				continue;
			system_packet(byte, NULL, 0, words);
			*_wordCount = 1;
			*_used = i + 1;
			return B_OK;
		}

		if (input->inSysex) {
			if (byte < 0x80 && input->sysexCount < 6) {
				input->sysex[input->sysexCount++] = byte;
				continue;
			}
			// Another status byte than F7 ends the message as well. That byte,
			// or the seventh one, is read in the next call.
			*_wordCount = sysex_packet(input, byte >= 0x80, words);
			*_used = byte == 0xf7 ? i + 1 : i;
			return B_OK;
		}

		if (byte >= 0x80) {
			input->count = 0;
			input->inSysex = byte == 0xf0;
			input->status = data_bytes(byte) < 0 ? 0 : byte;
			if (byte != 0xf6)
				continue;
		} else {
			if (input->status == 0) {
				// Nobody knows what it belongs to.
				continue;
			}
			input->data[input->count++] = byte;
			if (input->count < data_bytes(input->status))
				continue;
		}

		*_wordCount = message_packet(input, words);
		// The next data byte starts a message with the same status.
		input->count = 0;
		if (*_wordCount > 0) {
			*_used = i + 1;
			return B_OK;
		}
	}

	*_used = length;
	return B_OK;
}
