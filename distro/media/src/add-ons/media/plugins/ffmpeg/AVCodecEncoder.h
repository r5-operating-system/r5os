/*
 * Copyright 2009, Stephan Aßmus <superstippi@gmx.de>.
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#ifndef AVCODEC_ENCODER_H
#define AVCODEC_ENCODER_H


#include <MediaFormats.h>

extern "C" {
	#include "avcodec.h"
	#include "swscale.h"
	#include "libavutil/fifo.h"
}
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
extern "C" {
	#include "swresample.h"
}
// SPDX-SnippetEnd

#include "EncoderPlugin.h"


typedef AVCodecID CodecID;


class AVCodecEncoder : public Encoder {
public:
								AVCodecEncoder(uint32 codecID,
									int bitRateScale);

	virtual						~AVCodecEncoder();

	virtual	status_t			AcceptedFormat(
									const media_format* proposedInputFormat,
									media_format* _acceptedInputFormat = NULL);

	virtual	status_t			SetUp(const media_format* inputFormat);

	virtual status_t			GetEncodeParameters(
									encode_parameters* parameters) const;
	virtual status_t			SetEncodeParameters(
									encode_parameters* parameters);

	virtual status_t			Encode(const void* buffer, int64 frameCount,
									media_encode_info* info);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	virtual	status_t			Flush();

			status_t			GetStreamParameters(
									AVCodecParameters* parameters);
// SPDX-SnippetEnd

private:
			void				_Init();
			status_t			_Setup();

			bool				_OpenCodecIfNeeded();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			_SetupSampleFormat();
			status_t			_FlushAudio(media_encode_info* info);
			status_t			_WritePackets(media_encode_info* info);
// SPDX-SnippetEnd

			status_t			_EncodeAudio(const void* buffer,
									int64 frameCount,
									media_encode_info* info);
			status_t			_EncodeAudio(const uint8* buffer,
									size_t bufferSize, int64 frameCount,
									media_encode_info* info);

			status_t			_EncodeVideo(const void* buffer,
									int64 frameCount,
									media_encode_info* info);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t			_EncodeVideoFrame(AVFrame* frame,
									media_encode_info* info);
// SPDX-SnippetEnd

private:
			media_format		fInputFormat;
			encode_parameters	fEncodeParameters;
			int					fBitRateScale;

			// FFmpeg related members
			// TODO: Refactor common base class from AVCodec[De|En]Coder!
			CodecID				fCodecID;
			const AVCodec*		fCodec;
			AVCodecContext*		fCodecContext;
			
			enum {
				CODEC_INIT_NEEDED = 0,
				CODEC_INIT_DONE,
				CODEC_INIT_FAILED
			};
			uint32                          fCodecInitStatus;

			// For video (color space conversion):
			AVFrame*			fFrame;
			SwsContext*			fSwsContext;

			// For encoded audio:
#if LIBAVCODEC_VERSION_MAJOR >= 60
			AVFifo*				fAudioFifo;
#else
			AVFifoBuffer*		fAudioFifo;
#endif

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// From the format of the program to that of the encoder
			AVSampleFormat		fInputSampleFormat;
			SwrContext*			fResampleContext;

			bigtime_t			fLastDecodeTime;
			bigtime_t			fRestartTime;
									// all up to here was written before the
									// codec started again
			bool				fDrained;
				// Flush() took the last packet of the codec
// SPDX-SnippetEnd

			int64				fFramesWritten;

			uint8*				fChunkBuffer;
};

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	What the writer needs to know of a packet and media_encode_info has no
	field for. AVCodecEncoder gives it to AVFormatWriter as the file format
	data; the times are in microseconds. A picture that others are built from
	is decoded before it is shown, so it has two times.
*/
struct packet_times {
	static const uint32		kMagic = 'r5pt';

	uint32					magic;
	bigtime_t				decode_time;
	bigtime_t				duration;
};

const AVSampleFormat* encoder_sample_formats(const AVCodec* codec);
AVRational video_frame_rate(const media_format& format);
// SPDX-SnippetEnd

#endif // AVCODEC_ENCODER_H
