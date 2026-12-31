/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


/*!	Host test of the messages for a TV (docs/design/CHROMECAST.md): written,
	read back, and broken in many ways. Run by scripts/quality/host-tests.py
	--only scripts. With a number it goes on breaking messages for that many
	seconds.
*/


#include "CastMessage.cpp"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>


static int sFailed = 0;


static void
check(bool ok, const char* what)
{
	printf("%s %s\n", ok ? "ok  " : "FAIL", what);
	if (!ok)
		sFailed++;
}


static bool
read_text(const std::string& data, CastMessage& _message)
{
	return cast_message_read((const uint8_t*)data.data(), data.size(),
		_message);
}


static std::string
bytes(const char* data, size_t size)
{
	return std::string(data, size);
}


#define BYTES(text) bytes(text, sizeof(text) - 1)


int
main(int argc, char** argv)
{
	CastMessage message;
	message.source = "a";
	message.destination = "bc";
	message.space = "n";
	message.text = "{}";
	// Counted out by hand from cast_channel.proto and the protobuf encoding.
	const std::string known = BYTES("\x08\x00" "\x12\x01" "a" "\x1a\x02" "bc"
		"\x22\x01" "n" "\x28\x00" "\x32\x02" "{}");
	std::string data;
	check(cast_message_write(message, data)
		&& data == BYTES("\0\0\0\x12") + known, "the bytes are as expected");
	check(cast_message_length((const uint8_t*)data.data()) == 18, "the length");

	CastMessage read;
	check(read_text(known, read) && read.source == "a"
		&& read.destination == "bc" && read.space == "n" && read.text == "{}",
		"read back");

	message.text = std::string(60000, 'x');
	check(cast_message_write(message, data) && read_text(data.substr(4), read)
		&& read.text == message.text, "a long text");
	message.text = std::string(kCastMaxMessage, 'x');
	check(!cast_message_write(message, data), "a text that is too long");
	check(cast_message_length((const uint8_t*)"\0\0\0\0") == -1,
		"no length 0");
	check(cast_message_length((const uint8_t*)"\0\1\0\0") == 65536,
		"the largest length");
	check(cast_message_length((const uint8_t*)"\0\1\0\1") == -1
		&& cast_message_length((const uint8_t*)"\xff\xff\xff\xff") == -1,
		"a length that is too large");

	check(read_text(known + BYTES("\x40\x01" "\x48\x05" "\x9a\x06\x01z"
		"\x65" "1234" "\x69" "12345678"), read) && read.text == "{}",
		"fields that are not known are skipped");
	check(read_text(BYTES("\x08\x00\x12\x01" "a\x1a\x01" "b\x22\x01" "n\x28\x01"
		"\x3a\x02\xff\x00"), read) && read.text.empty(),
		"a message with binary contents");
	check(!read_text(BYTES("\x08\x00\x12\x01" "a\x22\x01" "n\x28\x00"), read),
		"a field is missing");
	check(!read_text(known.substr(0, known.size() - 1), read), "cut off");
	check(!read_text(BYTES("\x0a\x01" "a") + known, read),
		"a field of the wrong kind");
	check(!read_text(known + BYTES("\x03"), read), "a kind that is not known");
	check(!read_text(known + BYTES("\x00\x00"), read), "field 0");
	check(!read_text(known
		+ BYTES("\x40\xff\xff\xff\xff\xff\xff\xff\xff\xff\x7f"), read),
		"a number that is too large");
	check(!read_text(known
		+ BYTES("\x32\xff\xff\xff\xff\xff\xff\xff\xff\xff\x01"), read),
		"a text that is longer than the message");

	check(cast_is_utf8("Wohnzimmer Küche 电视 📺"), "UTF-8");
	const char* const kWrong[] = {"\xff", "\x80", "\xc3", "\xc0\x80",
		"\xe0\x80\x80", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xf8\x88\x80\x80"};
	bool refused = true;
	for (const char* wrong : kWrong)
		refused = refused && !cast_is_utf8(wrong);
	check(refused && !cast_is_utf8(BYTES("a\0b")), "not UTF-8");

	// Broken messages: the sanitizers of the host tests look for a wrong read.
	const int seconds = argc > 1 ? atoi(argv[1]) : 1;
	srand(1);
	const time_t end = time(NULL) + seconds;
	long count = 0;
	while (time(NULL) < end) {
		for (int round = 0; round < 1000; round++, count++) {
			std::string broken = known;
			const int changes = 1 + rand() % 4;
			for (int i = 0; i < changes; i++) {
				const size_t at = (size_t)rand() % (broken.size() + 1);
				switch (rand() % 3) {
					case 0:
						if (at < broken.size())
							broken[at] = (char)rand();
						break;
					case 1:
						broken.insert(at, 1, (char)rand());
						break;
					case 2:
						if (broken.size() > 1)
							broken.erase(at < broken.size() ? at : 0, 1);
						break;
				}
			}
			if (read_text(broken, read) && cast_message_write(read, data)) {
				CastMessage again;
				if (!read_text(data.substr(4), again)
					|| again.text != read.text) {
					check(false, "a message that was read can be sent");
					return 1;
				}
			}
		}
	}
	printf("ok   %ld broken messages in %d s\n", count, seconds);

	printf("%d failed\n", sFailed);
	return sFailed == 0 ? 0 : 1;
}
