/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Runs Midi2Input.cpp of libmidi2.so on the host. The bytes of each test also
 * go in one by one, which must give the same packets.
 */

#include <stdio.h>
#include <stdlib.h>

#include <vector>

#include "Midi2Input.cpp"


typedef std::vector<uint8> Bytes;
typedef std::vector<uint32> Words;

static int sFailures = 0;


static Words
packets(const Bytes& bytes, uint8 protocol, size_t step)
{
	midi2_input input;
	midi2_input_init(&input, protocol);
	Words all;
	for (size_t at = 0; at < bytes.size(); at += step) {
		size_t end = at + step < bytes.size() ? at + step : bytes.size();
		size_t from = at;
		while (from < end) {
			// a copy of the right size: reading past the end is an error
			Bytes part(bytes.begin() + from, bytes.begin() + end);
			uint32 words[4] = {};
			size_t used = 1000;
			size_t count = 1000;
			if (midi2_input_add(&input, part.data(), part.size(), &used, words,
					&count) != B_OK || used > part.size() || count > 2
				|| (used == 0 && count == 0)) {
				printf("FAIL: used %zu of %zu, %zu words\n", used, part.size(),
					count);
				sFailures++;
				return all;
			}
			if (count > 0 && midi2_ump_word_count(words[0]) != count) {
				printf("FAIL: length of %08x\n", words[0]);
				sFailures++;
			}
			all.insert(all.end(), words, words + count);
			from += used;
		}
	}
	return all;
}


static void
check(const char* what, const Bytes& bytes, const Words& expected,
	uint8 protocol = B_MIDI2_INPUT_MIDI2)
{
	const Words whole = packets(bytes, protocol, bytes.size());
	if (whole == expected && packets(bytes, protocol, 1) == expected)
		return;
	printf("FAIL: %s:", what);
	for (uint32 word : whole)
		printf(" %08x", word);
	printf("\n");
	sFailures++;
}


int
main()
{
	check("note on, note off, and velocity 0",
		{ 0x91, 60, 64, 0x81, 60, 127, 0x91, 60, 0 },
		{ 0x40913c00, 0x80000000, 0x40813c00, 0xffff0000, 0x40813c00,
			0x80000000 });
	check("a status byte for two notes", { 0x90, 60, 64, 62, 64 },
		{ 0x40903c00, 0x80000000, 0x40903e00, 0x80000000 });
	check("MIDI 1.0 values", { 0x91, 60, 0, 0xc2, 5, 0xe0, 1, 2 },
		{ 0x20913c00, 0x20c20500, 0x20e00102 }, B_MIDI2_INPUT_MIDI1);
	check("controller, pressure and bend",
		{ 0xb0, 7, 127, 0xd0, 64, 0xa0, 60, 0, 0xe0, 0, 64 },
		{ 0x40b00700, 0xffffffff, 0x40d00000, 0x80000000, 0x40a03c00, 0,
			0x40e00000, 0x80000000 });
	check("the bank goes with the program", { 0xb0, 0, 3, 32, 4, 0xc0, 9 },
		{ 0x40c00001, 0x09000304 });
	check("a registered parameter",
		{ 0xb0, 101, 0, 100, 1, 6, 64, 38, 0 }, { 0x40200001, 0x80000000 });
	check("system messages", { 0xf1, 5, 0xf2, 1, 2, 0xf3, 7, 0xf6, 0xfe },
		{ 0x10f10500, 0x10f20102, 0x10f30700, 0x10f60000, 0x10fe0000 });
	check("a clock message inside a note", { 0x90, 60, 0xf8, 64 },
		{ 0x10f80000, 0x40903c00, 0x80000000 });
	check("short SysEx", { 0xf0, 1, 2, 3, 0xf7 }, { 0x30030102, 0x03000000 });
	check("empty SysEx", { 0xf0, 0xf7 }, { 0x30000000, 0 });
	check("six bytes of SysEx", { 0xf0, 1, 2, 3, 4, 5, 6, 0xf7 },
		{ 0x30060102, 0x03040506 });
	check("long SysEx with a clock message",
		{ 0xf0, 1, 2, 3, 4, 5, 6, 7, 0xf8, 8, 9, 10, 11, 12, 13, 0xf7 },
		{ 0x30160102, 0x03040506, 0x10f80000, 0x30260708, 0x090a0b0c,
			0x30310d00, 0 });
	check("SysEx that another message ends", { 0xf0, 1, 2, 0x90, 60, 64 },
		{ 0x30020102, 0, 0x40903c00, 0x80000000 });
	check("bytes that belong to nothing",
		{ 1, 2, 0xf4, 3, 0xf7, 4, 0xf9, 0x90, 60, 64, 0xf1, 5, 60, 64 },
		{ 0x40903c00, 0x80000000, 0x10f10500 });

	srand(1);
	for (int round = 0; round < 20000; round++) {
		Bytes bytes(rand() % 60 + 1);
		for (uint8& byte : bytes)
			byte = rand() % 3 == 0 ? 0x80 + rand() % 128 : rand() % 128;
		const uint8 protocol = round % 2 + 1;
		if (packets(bytes, protocol, bytes.size())
				!= packets(bytes, protocol, 1)) {
			printf("FAIL: random bytes, round %d\n", round);
			sFailures++;
			break;
		}
	}

	uint32 words[4];
	size_t size;
	midi2_input input;
	midi2_input_init(&input);
	if (midi2_input_add(&input, NULL, 1, &size, words, &size) != B_BAD_VALUE
		|| midi2_input_add(NULL, NULL, 0, &size, words, &size) != B_BAD_VALUE) {
		printf("FAIL: bad values\n");
		sFailures++;
	}
	printf("midi2-input: %s\n", sFailures == 0 ? "ok" : "failed");
	return sFailures != 0;
}
