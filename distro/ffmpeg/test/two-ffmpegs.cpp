// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT


/*!	Two FFmpegs in one process.

	An application that uses HaikuPorts' ffmpeg8 and also plays a sound gets
	R5's media plugin, and with it R5's FFmpeg, in the same process. This
	program is linked with ffmpeg8 and loads an add-on that is linked with
	r5_ffmpeg. Each side must see its own library, also for the calls that the
	libraries make to each other.

	distro/ffmpeg/test/build.sh builds it. It prints one line per check, and
	ends with status 1 when one fails.
*/


#include "two-ffmpegs.h"

#include <image.h>

#include <stdio.h>
#include <string.h>


static int sFailed;


static void
check(bool good, const char* what)
{
	printf("%s: %s\n", good ? "ok" : "FAILED", what);
	if (!good)
		sFailed = 1;
}


int
main(int argc, char** argv)
{
	if (argc != 2) {
		fprintf(stderr, "usage: %s <add-on>\n", argv[0]);
		return 2;
	}

	image_id image = load_add_on(argv[1]);
	if (image < 0) {
		fprintf(stderr, "%s: %s\n", argv[1], strerror(image));
		return 2;
	}

	void (*prepare)(ffmpeg_side*);
	void (*run)(ffmpeg_side*);
	if (get_image_symbol(image, "ffmpeg_side_prepare", B_SYMBOL_TYPE_TEXT,
			(void**)&prepare) != B_OK
		|| get_image_symbol(image, "ffmpeg_side_run", B_SYMBOL_TYPE_TEXT,
			(void**)&run) != B_OK) {
		fprintf(stderr, "%s: not the add-on of this test\n", argv[1]);
		return 2;
	}

	ffmpeg_side ports;
	ffmpeg_side r5;
	ffmpeg_side_prepare(&ports);
	prepare(&r5);
	printf("the program has FFmpeg %s, the add-on has %s\n", ports.version,
		r5.version);

	check(strstr(ports.version, "R5") == NULL, "the program has HaikuPorts' own");
	check(strstr(r5.version, "R5") != NULL, "the add-on has R5's own");
	check(ports.codec != NULL && r5.codec != NULL && ports.codec != r5.codec,
		"two different H.264 decoders");

	ffmpeg_side_run(&ports);
	check(ports.messages > 0 && r5.messages == 0,
		"a message of the program's FFmpeg stays with the program");

	int messages = ports.messages;
	run(&r5);
	check(r5.messages > 0 && ports.messages == messages,
		"a message of the add-on's FFmpeg stays with the add-on");
	check(ports.result < 0 && r5.result < 0, "both refuse to open nothing");

	return sFailed;
}
