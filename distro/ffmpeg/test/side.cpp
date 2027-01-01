// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT


/*!	One half of the test in two-ffmpegs.cpp. It is compiled into the program
	(with HaikuPorts' ffmpeg8) and into the add-on (with R5's FFmpeg).
*/


#include "two-ffmpegs.h"

#include <stdarg.h>
#include <stddef.h>

extern "C" {
	#include <libavcodec/avcodec.h>
	#include <libavutil/avutil.h>
	#include <libavutil/log.h>
}


static ffmpeg_side* sSide;


static void
count_message(void*, int, const char*, va_list)
{
	sSide->messages++;
}


extern "C" void
ffmpeg_side_prepare(ffmpeg_side* side)
{
	sSide = side;
	side->messages = 0;
	av_log_set_callback(count_message);
	side->version = av_version_info();
	side->codec = avcodec_find_decoder(AV_CODEC_ID_H264);
}


extern "C" void
ffmpeg_side_run(ffmpeg_side* side)
{
	// Without a decoder libavcodec complains through av_log() of libavutil: a
	// call from one library into another, which has to stay on the same side.
	AVCodecContext* context = avcodec_alloc_context3(NULL);
	side->result = avcodec_open2(context, NULL, NULL);
	avcodec_free_context(&context);
}
