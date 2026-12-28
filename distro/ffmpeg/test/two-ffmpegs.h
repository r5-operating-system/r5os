// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#ifndef R5_TWO_FFMPEGS_H
#define R5_TWO_FFMPEGS_H


/*!	One FFmpeg in a process that holds two. Both halves of the test fill this
	in from the same source, each against its own libraries.
*/
struct ffmpeg_side {
	const char*	version;
	const void*	codec;
		// the H.264 decoder
	int			messages;
		// how often this side's own message hook was called
	int			result;
		// what avcodec_open2() without a decoder gave
};


extern "C" void ffmpeg_side_prepare(struct ffmpeg_side* side);
extern "C" void ffmpeg_side_run(struct ffmpeg_side* side);


#endif	// R5_TWO_FFMPEGS_H
