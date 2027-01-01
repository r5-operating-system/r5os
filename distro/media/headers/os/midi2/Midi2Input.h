/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * MIDI 1.0 bytes to Universal MIDI Packets, for a MIDI 2.0 program that wants
 * to read every device in the same way.
 */

#ifndef _MIDI2_INPUT_H
#define _MIDI2_INPUT_H

#include <stddef.h>

#include <OS.h>


const uint8 B_MIDI2_INPUT_MIDI1 = 1;
	// channel voice messages become type 0x2, with the values they have
const uint8 B_MIDI2_INPUT_MIDI2 = 2;
	// channel voice messages become type 0x4, with the values scaled up


/* One for each device or producer that the program listens to. The fields are
 * private.
 */
struct midi2_input {
	uint8		protocol;
	uint8		status;
	uint8		count;
	uint8		data[2];
	uint8		sysexCount;
	uint8		sysex[6];
	bool		inSysex;
	bool		sysexStarted;
	uint8		channels[9 * 16];
};


void midi2_input_init(midi2_input* input,
	uint8 protocol = B_MIDI2_INPUT_MIDI2);

/* Reads bytes until there is one packet, or until there are no more bytes.
 * _used is how many were read. _wordCount is the length of the packet in
 * words[4], or 0. Call it again with the rest for as long as bytes are left.
 * A message may be spread over more than one call.
 */
status_t midi2_input_add(midi2_input* input, const uint8* bytes,
	size_t length, size_t* _used, uint32 words[4], size_t* _wordCount);


#endif /* _MIDI2_INPUT_H */
