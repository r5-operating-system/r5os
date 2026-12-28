/*
 * Copyright 2009-2010, Stephan Amßus <superstippi@gmx.de>
 * Copyright 2018, Dario Casalinuovo
 * All rights reserved. Distributed under the terms of the MIT license.
 */


#include "AVCodecEncoder.h"

#include <new>

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <math.h>
// SPDX-SnippetEnd
#include <stdio.h>
#include <string.h>

#include <Application.h>
#include <Roster.h>

extern "C" {
	#include "rational.h"
}

#include "EncoderTable.h"
#include "gfx_util.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "VideoColors.h"
// SPDX-SnippetEnd


#undef TRACE
//#define TRACE_AV_CODEC_ENCODER
#ifdef TRACE_AV_CODEC_ENCODER
#	define TRACE	printf
#	define TRACE_IO(a...)
#else
#	define TRACE(a...)
#	define TRACE_IO(a...)
#endif


static const size_t kDefaultChunkBufferSize = 2 * 1024 * 1024;


AVCodecEncoder::AVCodecEncoder(uint32 codecID, int bitRateScale)
	:
	Encoder(),
	fBitRateScale(bitRateScale),
	fCodecID((CodecID)codecID),
	fCodec(NULL),
	fCodecContext(NULL),
	fCodecInitStatus(CODEC_INIT_NEEDED),
	fFrame(av_frame_alloc()),
	fSwsContext(NULL),
	fFramesWritten(0)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fInputSampleFormat = AV_SAMPLE_FMT_NONE;
	fResampleContext = NULL;
	fLastDecodeTime = INT64_MIN;
	fRestartTime = INT64_MIN;
	fDrained = false;
// SPDX-SnippetEnd

	TRACE("AVCodecEncoder::AVCodecEncoder()\n");
	_Init();
}


void
AVCodecEncoder::_Init()
{
	fChunkBuffer = new(std::nothrow) uint8[kDefaultChunkBufferSize];
	if (fCodecID > 0) {
		fCodec = avcodec_find_encoder(fCodecID);
		TRACE("  found AVCodec for %u: %p\n", fCodecID, fCodec);
	}

#if LIBAVCODEC_VERSION_MAJOR >= 60
	fAudioFifo = av_fifo_alloc2(0, 1, AV_FIFO_FLAG_AUTO_GROW);
#else
	fAudioFifo = av_fifo_alloc(0);
#endif

	// Initial parameters, so we know if the user changed them
	fEncodeParameters.avg_field_size = 0;
	fEncodeParameters.max_field_size = 0;
	fEncodeParameters.quality = 1.0f;
}


AVCodecEncoder::~AVCodecEncoder()
{
	TRACE("AVCodecEncoder::~AVCodecEncoder()\n");

	if (fSwsContext != NULL)
		sws_freeContext(fSwsContext);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	swr_free(&fResampleContext);
// SPDX-SnippetEnd

#if LIBAVCODEC_VERSION_MAJOR >= 60
	av_fifo_freep2(&fAudioFifo);
#else
	av_fifo_free(fAudioFifo);
#endif

	if (fFrame != NULL) {
		av_frame_free(&fFrame);
	}

	if (fCodecContext != NULL) {
		// R5: this closes the codec too. FFmpeg 8 has no avcodec_close().
		avcodec_free_context(&fCodecContext);
	}

	delete[] fChunkBuffer;
}


status_t
AVCodecEncoder::AcceptedFormat(const media_format* proposedInputFormat,
	media_format* _acceptedInputFormat)
{
	TRACE("AVCodecEncoder::AcceptedFormat(%p, %p)\n", proposedInputFormat,
		_acceptedInputFormat);

	if (proposedInputFormat == NULL)
		return B_BAD_VALUE;

	if (_acceptedInputFormat != NULL) {
		*_acceptedInputFormat = *proposedInputFormat;
	}

	return B_OK;
}


status_t
AVCodecEncoder::SetUp(const media_format* inputFormat)
{
	TRACE("AVCodecEncoder::SetUp()\n");

	if (inputFormat == NULL)
		return B_BAD_VALUE;

	// Codec IDs for raw-formats may need to be figured out here.
	if (fCodec == NULL && fCodecID == AV_CODEC_ID_NONE) {
		fCodecID = raw_audio_codec_id_for(*inputFormat);
		if (fCodecID != AV_CODEC_ID_NONE)
			fCodec = avcodec_find_encoder(fCodecID);
	}
	if (fCodec == NULL) {
		TRACE("  encoder not found!\n");
		return B_NO_INIT;
	}

	fInputFormat = *inputFormat;
	fFramesWritten = 0;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fLastDecodeTime = INT64_MIN;
	fRestartTime = INT64_MIN;
// SPDX-SnippetEnd

	return _Setup();
}


status_t
AVCodecEncoder::GetEncodeParameters(encode_parameters* parameters) const
{
	TRACE("AVCodecEncoder::GetEncodeParameters(%p)\n", parameters);

// TODO: Implement maintaining an automatically calculated bit_rate versus
// a user specified (via SetEncodeParameters()) bit_rate. At this point, the
// fCodecContext->bit_rate may not yet have been specified (_Setup() was never
// called yet). So it cannot work like the code below, but in any case, it's
// showing how to convert between the values (albeit untested).
//	int avgBytesPerSecond = fCodecContext->bit_rate / 8;
//	int maxBytesPerSecond = (fCodecContext->bit_rate
//		+ fCodecContext->bit_rate_tolerance) / 8;
//
//	if (fInputFormat.type == B_MEDIA_RAW_AUDIO) {
//		fEncodeParameters.avg_field_size = (int32)(avgBytesPerSecond
//			/ fInputFormat.u.raw_audio.frame_rate);
//		fEncodeParameters.max_field_size = (int32)(maxBytesPerSecond
//			/ fInputFormat.u.raw_audio.frame_rate);
//	} else if (fInputFormat.type == B_MEDIA_RAW_VIDEO) {
//		fEncodeParameters.avg_field_size = (int32)(avgBytesPerSecond
//			/ fInputFormat.u.raw_video.field_rate);
//		fEncodeParameters.max_field_size = (int32)(maxBytesPerSecond
//			/ fInputFormat.u.raw_video.field_rate);
//	}

	parameters->quality = fEncodeParameters.quality;

	return B_OK;
}


status_t
AVCodecEncoder::SetEncodeParameters(encode_parameters* parameters)
{
	TRACE("AVCodecEncoder::SetEncodeParameters(%p)\n", parameters);

	if (fFramesWritten > 0)
		return B_NOT_SUPPORTED;

	fEncodeParameters.quality = parameters->quality;
	TRACE("  quality: %.5f\n", parameters->quality);
	if (fEncodeParameters.quality == 0.0f) {
		TRACE("  using default quality (1.0)\n");
		fEncodeParameters.quality = 1.0f;
	}

// TODO: Auto-bit_rate versus user supplied. See above.
//	int avgBytesPerSecond = 0;
//	int maxBytesPerSecond = 0;
//
//	if (fInputFormat.type == B_MEDIA_RAW_AUDIO) {
//		avgBytesPerSecond = (int)(parameters->avg_field_size
//			* fInputFormat.u.raw_audio.frame_rate);
//		maxBytesPerSecond = (int)(parameters->max_field_size
//			* fInputFormat.u.raw_audio.frame_rate);
//	} else if (fInputFormat.type == B_MEDIA_RAW_VIDEO) {
//		avgBytesPerSecond = (int)(parameters->avg_field_size
//			* fInputFormat.u.raw_video.field_rate);
//		maxBytesPerSecond = (int)(parameters->max_field_size
//			* fInputFormat.u.raw_video.field_rate);
//	}
//
//	if (maxBytesPerSecond < avgBytesPerSecond)
//		maxBytesPerSecond = avgBytesPerSecond;
//
//	// Reset these, so we can tell the difference between uninitialized
//	// and initialized...
//	if (avgBytesPerSecond > 0) {
//		fCodecContext->bit_rate = avgBytesPerSecond * 8;
//		fCodecContext->bit_rate_tolerance = (maxBytesPerSecond
//			- avgBytesPerSecond) * 8;
//		fBitRateControlledByUser = true;
//	}

	return _Setup();
}


status_t
AVCodecEncoder::Encode(const void* buffer, int64 frameCount,
	media_encode_info* info)
{
	TRACE("AVCodecEncoder::Encode(%p, %" B_PRId64 ", %p)\n", buffer, frameCount, info);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (fDrained) {
		// A codec that gave its last packet takes nothing more. A new one goes
		// on where it stopped.
		status_t status = _Setup();
		if (status != B_OK)
			return status;
		fCodecInitStatus = CODEC_INIT_NEEDED;
		fDrained = false;
		fRestartTime = fLastDecodeTime;
	}
// SPDX-SnippetEnd

	if (!_OpenCodecIfNeeded())
		return B_NO_INIT;

	if (fInputFormat.type == B_MEDIA_RAW_AUDIO)
		return _EncodeAudio(buffer, frameCount, info);
	else if (fInputFormat.type == B_MEDIA_RAW_VIDEO)
		return _EncodeVideo(buffer, frameCount, info);
	else
		return B_NO_INIT;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Writes what is still held back: the samples that do not fill a frame of
	the codec, and the packets that the codec keeps until it has seen more.
*/
status_t
AVCodecEncoder::Flush()
{
	if (fCodecInitStatus != CODEC_INIT_DONE || fDrained)
		return B_OK;

	media_encode_info info;
	status_t status = fInputFormat.type == B_MEDIA_RAW_AUDIO
		? _FlushAudio(&info) : _EncodeVideoFrame(NULL, &info);
	fDrained = true;
	return status;
}
// SPDX-SnippetEnd


// #pragma mark -


static int
get_channel_count(AVCodecContext* context)
{
#if LIBAVCODEC_VERSION_MAJOR >= 60
	return context->ch_layout.nb_channels;
#else
	return context->channels;
#endif
}


static void
set_channel_count(AVCodecContext* context, int count)
{
#if LIBAVCODEC_VERSION_MAJOR >= 60
	context->ch_layout.nb_channels = count;
#else
	context->channels = count;
#endif
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	The number of pictures in a second as a fraction, 0 when the format does
	not say. 29.97 is 30000/1001 to a codec, and 29 or 30 would give a wrong
	time.
*/
AVRational
video_frame_rate(const media_format& format)
{
	const double rate = format.u.raw_video.field_rate;
	if (!(rate > 0 && rate < INT16_MAX))
		return av_make_q(0, 1);

	const int whole = (int)ceil(rate - 0.0001);
	if (fabs(rate - whole) < 0.0001)
		return av_make_q(whole, 1);
	// MPEG-4 has 16 bits for the first number, so not for 119.88
	if (whole * 1000 <= UINT16_MAX
		&& fabs(rate - whole * 1000.0 / 1001) < 0.005) {
		return av_make_q(whole * 1000, 1001);
	}
	return av_d2q(rate, UINT16_MAX);
}


/*!	The picture formats that the encoder takes, NULL when it does not say.
	The list ends with AV_PIX_FMT_NONE. FFmpeg 8 has a call for this, and drops
	the field that FFmpeg 6 has.
*/
static const AVPixelFormat*
encoder_pixel_formats(const AVCodec* codec)
{
#if LIBAVCODEC_VERSION_MAJOR >= 62
	const void* formats = NULL;
	if (avcodec_get_supported_config(NULL, codec, AV_CODEC_CONFIG_PIX_FORMAT,
			0, &formats, NULL) < 0) {
		return NULL;
	}
	return static_cast<const AVPixelFormat*>(formats);
#else
	return codec->pix_fmts;
#endif
}


/*!	The sample formats that the encoder takes, NULL when it does not say.
	The list ends with AV_SAMPLE_FMT_NONE. FFmpeg 8 has a call for this, and
	drops the field that FFmpeg 6 has.
*/
const AVSampleFormat*
encoder_sample_formats(const AVCodec* codec)
{
#if LIBAVCODEC_VERSION_MAJOR >= 62
	const void* formats = NULL;
	if (avcodec_get_supported_config(NULL, codec,
			AV_CODEC_CONFIG_SAMPLE_FORMAT, 0, &formats, NULL) < 0) {
		return NULL;
	}
	return static_cast<const AVSampleFormat*>(formats);
#else
	return codec->sample_fmts;
#endif
}


/*!	What the writer needs to know of the stream before the first packet: the
	setup data that FLAC, AAC and Theora have in the header of the file, and
	for sound the size of a packet. SetUp() comes first; it opens the codec,
	so this is for an encoder that is not used for anything else.
*/
status_t
AVCodecEncoder::GetStreamParameters(AVCodecParameters* parameters)
{
	if (fCodecContext == NULL || !_OpenCodecIfNeeded())
		return B_NO_INIT;
	return avcodec_parameters_from_context(parameters, fCodecContext) < 0
		? B_NO_MEMORY : B_OK;
}


/*!	Programs give the samples of all channels next to each other. AAC and
	AC-3 want each channel by itself, so the samples are converted. The type
	of the samples stays the same.
*/
status_t
AVCodecEncoder::_SetupSampleFormat()
{
	fInputSampleFormat = fCodecContext->sample_fmt;

	const AVSampleFormat planar
		= av_get_planar_sample_fmt(fInputSampleFormat);
	const AVSampleFormat* formats = encoder_sample_formats(fCodec);
	for (; formats != NULL && *formats != AV_SAMPLE_FMT_NONE; formats++) {
		if (*formats == fInputSampleFormat) {
			fCodecContext->sample_fmt = fInputSampleFormat;
			break;
		}
		if (*formats == planar)
			fCodecContext->sample_fmt = planar;
	}

	swr_free(&fResampleContext);
	if (swr_alloc_set_opts2(&fResampleContext, &fCodecContext->ch_layout,
			fCodecContext->sample_fmt, fCodecContext->sample_rate,
			&fCodecContext->ch_layout, fInputSampleFormat,
			fCodecContext->sample_rate, 0, NULL) < 0
		|| swr_init(fResampleContext) < 0) {
		return B_MEDIA_BAD_FORMAT;
	}

	// AVFrame::pts is in this unit, and so is the time of a packet
	fCodecContext->time_base = av_make_q(1, 1000000);
	return B_OK;
}


/*!	The end of the sound. A codec takes one short frame, as its last. */
status_t
AVCodecEncoder::_FlushAudio(media_encode_info* info)
{
#if LIBAVCODEC_VERSION_MAJOR >= 60
	size_t size = av_fifo_can_read(fAudioFifo);
#else
	size_t size = av_fifo_size(fAudioFifo);
#endif
	if (size > 0) {
		uint8* buffer = new(std::nothrow) uint8[size];
		if (buffer == NULL)
			return B_NO_MEMORY;
#if LIBAVCODEC_VERSION_MAJOR >= 60
		av_fifo_read(fAudioFifo, buffer, size);
#else
		av_fifo_generic_read(fAudioFifo, buffer, size, NULL);
#endif
		size_t frameSize = fInputFormat.u.raw_audio.channel_count
			* (fInputFormat.u.raw_audio.format & media_raw_audio_format::B_AUDIO_SIZE_MASK);
		status_t status = _EncodeAudio(buffer, size, size / frameSize, info);
		delete[] buffer;
		if (status != B_OK)
			return status;
	}
	return _EncodeAudio(NULL, 0, 0, info);
}


/*!	Writes all packets that the codec has ready. */
status_t
AVCodecEncoder::_WritePackets(media_encode_info* info)
{
	AVPacket* packet = av_packet_alloc();
	if (packet == NULL)
		return B_NO_MEMORY;

	void* programData = info->file_format_data;
	size_t programDataSize = info->file_format_data_size;

	status_t status = B_OK;
	int result = 0;
	while (status == B_OK) {
		result = avcodec_receive_packet(fCodecContext, packet);
		if (result < 0)
			break;

		// FLAC ends with a packet without data, only for the header.
		const AVRational microseconds = av_make_q(1, 1000000);
		bigtime_t decodeTime = av_rescale_q(packet->dts, fCodecContext->time_base,
			microseconds);

		// A codec that starts again after Flush() repeats a little sound to
		// warm up. The file has that already.
		bool repeated = fInputFormat.type == B_MEDIA_RAW_AUDIO
			&& decodeTime <= fRestartTime;
		if (packet->size > 0 && !repeated) {
			info->start_time = av_rescale_q(packet->pts, fCodecContext->time_base,
				microseconds);
			info->flags = (packet->flags & AV_PKT_FLAG_KEY) != 0 ? B_MEDIA_KEY_FRAME : 0;

			packet_times times;
			times.magic = packet_times::kMagic;
			times.decode_time = decodeTime;
			times.duration = av_rescale_q(packet->duration, fCodecContext->time_base,
				microseconds);
			info->file_format_data = &times;
			info->file_format_data_size = sizeof(times);

			status = WriteChunk(packet->data, packet->size, info);
			fLastDecodeTime = decodeTime;
		}
		av_packet_unref(packet);
	}

	info->file_format_data = programData;
	info->file_format_data_size = programDataSize;
	av_packet_free(&packet);

	if (status != B_OK) {
		TRACE("  error writing chunk: %s\n", strerror(status));
		return status;
	}
	return result == AVERROR(EAGAIN) || result == AVERROR_EOF ? B_OK : B_ERROR;
}
// SPDX-SnippetEnd


status_t
AVCodecEncoder::_Setup()
{
	TRACE("AVCodecEncoder::_Setup\n");

	int rawBitRate;

	if (fCodecContext != NULL) {
		// R5: this closes the codec too. FFmpeg 8 has no avcodec_close().
		avcodec_free_context(&fCodecContext);
	}

	if (fSwsContext != NULL) {
		sws_freeContext(fSwsContext);
		fSwsContext = NULL;
	}

	fCodecContext = avcodec_alloc_context3(fCodec);
	if (fCodecContext == NULL)
		return B_NO_INIT;

	if (fInputFormat.type == B_MEDIA_RAW_VIDEO) {
		TRACE("  B_MEDIA_RAW_VIDEO\n");

		// Check input parameters
		AVPixelFormat pixFmt = colorspace_to_pixfmt(
			fInputFormat.u.raw_video.display.format);
		if (pixFmt == AV_PIX_FMT_NONE) {
			TRACE("Invalid input colorspace\n");
			return B_BAD_DATA;
		}

		// frame rate
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		fCodecContext->framerate = video_frame_rate(fInputFormat);
		if (fCodecContext->framerate.num <= 0)
			return B_MEDIA_BAD_FORMAT;
		fCodecContext->time_base = av_inv_q(fCodecContext->framerate);
// SPDX-SnippetEnd

		// video size
		fCodecContext->width = fInputFormat.u.raw_video.display.line_width;
		fCodecContext->height = fInputFormat.u.raw_video.display.line_count;
		fCodecContext->gop_size = 12;

		// TODO: Fix pixel format or setup conversion method...
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		const AVPixelFormat* pixelFormats = encoder_pixel_formats(fCodec);
		if (pixelFormats != NULL) {
			for (int i = 0; pixelFormats[i] != AV_PIX_FMT_NONE; i++) {
				// Use the last supported pixel format, which we hope is the
				// one with the best quality.
				fCodecContext->pix_fmt = pixelFormats[i];
			}
		}
// SPDX-SnippetEnd

		// TODO: Setup rate control:
//		fCodecContext->rate_emu = 0;
//		fCodecContext->rc_eq = NULL;
//		fCodecContext->rc_max_rate = 0;
//		fCodecContext->rc_min_rate = 0;
		// TODO: Try to calculate a good bit rate...
		rawBitRate = (int)(fCodecContext->width * fCodecContext->height * 2
			* fInputFormat.u.raw_video.field_rate) * 8;

		// Pixel aspect ratio
		fCodecContext->sample_aspect_ratio.num
			= fInputFormat.u.raw_video.pixel_width_aspect;
		fCodecContext->sample_aspect_ratio.den
			= fInputFormat.u.raw_video.pixel_height_aspect;
		if (fCodecContext->sample_aspect_ratio.num == 0
			|| fCodecContext->sample_aspect_ratio.den == 0) {
			av_reduce(&fCodecContext->sample_aspect_ratio.num,
				&fCodecContext->sample_aspect_ratio.den, fCodecContext->width,
				fCodecContext->height, 255);
		}

		// TODO: This should already happen in AcceptFormat()
		if (fInputFormat.u.raw_video.display.bytes_per_row == 0) {
			fInputFormat.u.raw_video.display.bytes_per_row
				= fCodecContext->width * 4;
		}

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// not 0 when the program goes on after Flush()
		fFrame->pts = fFramesWritten;
// SPDX-SnippetEnd

		fSwsContext = sws_getContext(fCodecContext->width,
			fCodecContext->height, pixFmt,
			fCodecContext->width, fCodecContext->height,
			fCodecContext->pix_fmt, SWS_FAST_BILINEAR, NULL, NULL, NULL);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The colors a player expects for this size, and named in the file
		// when its format can. A JPEG picture is always BT.601.
		const AVPixFmtDescriptor* target
			= av_pix_fmt_desc_get(fCodecContext->pix_fmt);
		if (fSwsContext != NULL && target != NULL
			&& (target->flags & AV_PIX_FMT_FLAG_RGB) == 0
			&& target->nb_components >= 3) {
			fCodecContext->colorspace = video_color_matrix(
				fCodecContext->codec_id == AV_CODEC_ID_MJPEG
					? AVCOL_SPC_BT470BG : AVCOL_SPC_UNSPECIFIED,
				fCodecContext->width, fCodecContext->height);
			set_video_colors(fSwsContext, fCodecContext->colorspace,
				AVCOL_RANGE_UNSPECIFIED);
		}
// SPDX-SnippetEnd

	} else if (fInputFormat.type == B_MEDIA_RAW_AUDIO) {
		TRACE("  B_MEDIA_RAW_AUDIO\n");
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (!(fInputFormat.u.raw_audio.frame_rate >= 1)
			|| fInputFormat.u.raw_audio.channel_count == 0) {
			return B_MEDIA_BAD_FORMAT;
		}
// SPDX-SnippetEnd
		// frame rate
		fCodecContext->sample_rate = (int)fInputFormat.u.raw_audio.frame_rate;
		// channels
		set_channel_count(fCodecContext, fInputFormat.u.raw_audio.channel_count);
		// raw bitrate
		rawBitRate = fCodecContext->sample_rate * get_channel_count(fCodecContext)
			* (fInputFormat.u.raw_audio.format & media_raw_audio_format::B_AUDIO_SIZE_MASK) * 8;
		// sample format
		switch (fInputFormat.u.raw_audio.format) {
			case media_raw_audio_format::B_AUDIO_FLOAT:
				fCodecContext->sample_fmt = AV_SAMPLE_FMT_FLT;
				break;
			case media_raw_audio_format::B_AUDIO_DOUBLE:
				fCodecContext->sample_fmt = AV_SAMPLE_FMT_DBL;
				break;
			case media_raw_audio_format::B_AUDIO_INT:
				fCodecContext->sample_fmt = AV_SAMPLE_FMT_S32;
				break;
			case media_raw_audio_format::B_AUDIO_SHORT:
				fCodecContext->sample_fmt = AV_SAMPLE_FMT_S16;
				break;
			case media_raw_audio_format::B_AUDIO_UCHAR:
				fCodecContext->sample_fmt = AV_SAMPLE_FMT_U8;
				break;

			case media_raw_audio_format::B_AUDIO_CHAR:
			default:
				return B_MEDIA_BAD_FORMAT;
				break;
		}
#if LIBAVCODEC_VERSION_MAJOR >= 60
		if (fInputFormat.u.raw_audio.channel_mask == 0) {
			// guess the channel mask...
			av_channel_layout_default(&fCodecContext->ch_layout,
				fInputFormat.u.raw_audio.channel_count);
		} else {
			// The bits match 1:1 for media_multi_channels and FFmpeg defines.
			av_channel_layout_from_mask(&fCodecContext->ch_layout,
				fInputFormat.u.raw_audio.channel_mask);
		}
#else
		if (fInputFormat.u.raw_audio.channel_mask == 0) {
			// guess the channel mask...
			switch (fInputFormat.u.raw_audio.channel_count) {
				default:
				case 2:
					fCodecContext->channel_layout = AV_CH_LAYOUT_STEREO;
					break;
				case 1:
					fCodecContext->channel_layout = AV_CH_LAYOUT_MONO;
					break;
				case 3:
					fCodecContext->channel_layout = AV_CH_LAYOUT_SURROUND;
					break;
				case 4:
					fCodecContext->channel_layout = AV_CH_LAYOUT_QUAD;
					break;
				case 5:
					fCodecContext->channel_layout = AV_CH_LAYOUT_5POINT0;
					break;
				case 6:
					fCodecContext->channel_layout = AV_CH_LAYOUT_5POINT1;
					break;
				case 8:
					fCodecContext->channel_layout = AV_CH_LAYOUT_7POINT1;
					break;
				case 10:
					fCodecContext->channel_layout = AV_CH_LAYOUT_7POINT1_WIDE;
					break;
			}
		} else {
			// The bits match 1:1 for media_multi_channels and FFmpeg defines.
			fCodecContext->channel_layout = fInputFormat.u.raw_audio.channel_mask;
		}
#endif
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		status_t status = _SetupSampleFormat();
		if (status != B_OK)
			return status;
// SPDX-SnippetEnd
	} else {
		TRACE("  UNSUPPORTED MEDIA TYPE!\n");
		return B_NOT_SUPPORTED;
	}

	// TODO: Support letting the user overwrite this via
	// SetEncodeParameters(). See comments there...
	int wantedBitRate = (int)(rawBitRate / fBitRateScale * fEncodeParameters.quality);
	if (wantedBitRate == 0)
		wantedBitRate = (int)(rawBitRate / fBitRateScale);

	fCodecContext->bit_rate = wantedBitRate;

	if (fInputFormat.type == B_MEDIA_RAW_AUDIO) {
		// Some audio encoders support certain bitrates only. Use the
		// closest match to the wantedBitRate.
		const int kBitRates[] = {
			32000, 40000, 48000, 56000, 64000, 80000, 96000, 112000, 128000,
			160000, 192000, 224000, 256000, 320000, 384000, 448000, 512000,
			576000, 640000
		};
		int diff = wantedBitRate;
		for (unsigned int i = 0; i < sizeof(kBitRates) / sizeof(int); i++) {
			int currentDiff = abs(wantedBitRate - kBitRates[i]);
			if (currentDiff < diff) {
				fCodecContext->bit_rate = kBitRates[i];
				diff = currentDiff;
			} else
				break;
		}
	}

	TRACE("  rawBitRate: %d, wantedBitRate: %d (%.1f), context bitrate: %" PRId64 "\n",
		rawBitRate, wantedBitRate, fEncodeParameters.quality, fCodecContext->bit_rate);

	// Add some known fixes from the FFmpeg API example:
	if (fCodecContext->codec_id == AV_CODEC_ID_MPEG2VIDEO) {
		// Just for testing, we also add B frames */
		fCodecContext->max_b_frames = 2;
	} else if (fCodecContext->codec_id == AV_CODEC_ID_MPEG1VIDEO) {
		// Needed to avoid using macroblocks in which some coeffs overflow.
		// This does not happen with normal video, it just happens here as
		// the motion of the chroma plane does not match the luma plane.
		fCodecContext->mb_decision = 2;
	}

	// Unfortunately, we may fail later, when we try to open the codec
	// for real... but we need to delay this because we still allow
	// parameter/quality changes.
	return B_OK;
}


bool
AVCodecEncoder::_OpenCodecIfNeeded()
{
	if (fCodecInitStatus == CODEC_INIT_DONE)
		return true;

	if (fCodecInitStatus == CODEC_INIT_FAILED)
		return false;

	fCodecContext->strict_std_compliance = FF_COMPLIANCE_EXPERIMENTAL;

	// Some codecs need this to be set before open
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	int64_t pts = fFrame->pts;
	av_frame_unref(fFrame);
	fFrame->pts = pts;
// SPDX-SnippetEnd
	fFrame->format = fCodecContext->pix_fmt;
	fFrame->width = fCodecContext->width;
	fFrame->height = fCodecContext->height;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fFrame->colorspace = fCodecContext->colorspace;
// SPDX-SnippetEnd
	av_frame_get_buffer(fFrame, 0);

	// Open the codec
	int result = avcodec_open2(fCodecContext, fCodec, NULL);
	if (result >= 0)
		fCodecInitStatus = CODEC_INIT_DONE;
	else
		fCodecInitStatus = CODEC_INIT_FAILED;

	TRACE("  avcodec_open(%p, %p): %d\n", fCodecContext, fCodec, result);

	return fCodecInitStatus == CODEC_INIT_DONE;

}


status_t
AVCodecEncoder::_EncodeAudio(const void* _buffer, int64 frameCount,
	media_encode_info* info)
{
	TRACE("AVCodecEncoder::_EncodeAudio(%p, %" B_PRId64 ", %p)\n", _buffer, frameCount, info);

	if (fChunkBuffer == NULL)
		return B_NO_MEMORY;

	status_t ret = B_OK;

	const uint8* buffer = reinterpret_cast<const uint8*>(_buffer);

	size_t inputSampleSize = fInputFormat.u.raw_audio.format
		& media_raw_audio_format::B_AUDIO_SIZE_MASK;
	size_t inputFrameSize = inputSampleSize
		* fInputFormat.u.raw_audio.channel_count;

	size_t bufferSize = frameCount * inputFrameSize;

	if (fCodecContext->frame_size > 1) {
		// Encoded audio. Things work differently from raw audio. We need
		// the fAudioFifo to pipe data.
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		size_t frameBytes = fCodecContext->frame_size * inputFrameSize;
		uint8* tempBuffer = new(std::nothrow) uint8[frameBytes];
		if (tempBuffer == NULL)
			return B_NO_MEMORY;

		// The FIFO holds one frame of the codec at most, however much the
		// program gives in one call. FFmpeg refuses to let it grow above
		// 1 MiB, and then takes nothing of what was to be written.
		while (bufferSize > 0) {
#if LIBAVCODEC_VERSION_MAJOR >= 60
			size_t part = min_c(bufferSize, frameBytes - av_fifo_can_read(fAudioFifo));
			int result = av_fifo_write(fAudioFifo, buffer, part);
#else
			size_t part = min_c(bufferSize, frameBytes - av_fifo_size(fAudioFifo));
			int result = av_fifo_realloc2(fAudioFifo, frameBytes);
			if (result >= 0) {
				result = av_fifo_generic_write(fAudioFifo, const_cast<uint8*>(buffer), part,
					NULL);
			}
#endif
			if (result < 0) {
				TRACE("  writing to the FIFO failed: %d\n", result);
				ret = B_NO_MEMORY;
				break;
			}
			buffer += part;
			bufferSize -= part;

			// What does not fill a frame waits for the next call.
#if LIBAVCODEC_VERSION_MAJOR >= 60
			if (av_fifo_can_read(fAudioFifo) < frameBytes)
				break;
			av_fifo_read(fAudioFifo, tempBuffer, frameBytes);
#else
			if (av_fifo_size(fAudioFifo) < (int32)frameBytes)
				break;
			av_fifo_generic_read(fAudioFifo, tempBuffer, frameBytes, NULL);
#endif

			ret = _EncodeAudio(tempBuffer, frameBytes, fCodecContext->frame_size, info);
			if (ret != B_OK)
				break;
		}

		delete[] tempBuffer;
// SPDX-SnippetEnd
	} else {
		// Raw audio. The number of bytes returned from avcodec_encode_audio()
		// is always the same as the number of input bytes.
		return _EncodeAudio(buffer, bufferSize, frameCount,
			info);
	}

	return ret;
}


status_t
AVCodecEncoder::_EncodeAudio(const uint8* buffer, size_t bufferSize,
	int64 frameCount, media_encode_info* info)
{
	// Encode one audio chunk/frame.
	if (buffer != NULL) {
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// FFmpeg refuses a frame without a format and a channel layout, and
		// av_frame_unref() clears both.
		av_frame_unref(fFrame);
		fFrame->nb_samples = frameCount;
		fFrame->format = fCodecContext->sample_fmt;
		fFrame->sample_rate = fCodecContext->sample_rate;
		int count = av_channel_layout_copy(&fFrame->ch_layout,
			&fCodecContext->ch_layout);
		if (count >= 0)
			count = av_frame_get_buffer(fFrame, 0);
		if (count >= 0) {
			count = swr_convert(fResampleContext, fFrame->extended_data,
				frameCount, &buffer, frameCount);
		}
// SPDX-SnippetEnd

		if (count < 0) {
			TRACE("  avcodec_encode_audio() failed filling data: %d\n", count);
			return B_ERROR;
		}

		/* Set the presentation time of the frame */
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// A float has too few digits for more than a few minutes.
		fFrame->pts = (bigtime_t)(fFramesWritten * 1000000.0
			/ fInputFormat.u.raw_audio.frame_rate);
// SPDX-SnippetEnd
		fFramesWritten += fFrame->nb_samples;
	}

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Without a frame the codec gives all that it still has.
	int result = avcodec_send_frame(fCodecContext, buffer != NULL ? fFrame : NULL);
	if (result < 0) {
		TRACE("  avcodec_send_frame() failed: %d\n", result);
		return B_ERROR;
	}
	return _WritePackets(info);
// SPDX-SnippetEnd
}


status_t
AVCodecEncoder::_EncodeVideo(const void* buffer, int64 frameCount,
	media_encode_info* info)
{
	TRACE_IO("AVCodecEncoder::_EncodeVideo(%p, %lld, %p)\n", buffer, frameCount,
		info);

	if (fChunkBuffer == NULL)
		return B_NO_MEMORY;

	status_t encodeStatus = B_OK;
	while (frameCount > 0) {
		int bpr = fInputFormat.u.raw_video.display.bytes_per_row;
		size_t bufferSize = fInputFormat.u.raw_video.display.line_count * bpr;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		// The codec may still hold the picture before this one, in the same
		// memory.
		if (av_frame_make_writable(fFrame) < 0) {
			encodeStatus = B_NO_MEMORY;
			break;
		}
// SPDX-SnippetEnd

		// Run the pixel format conversion
		const uint8_t* buf8 = (const uint8_t*)buffer;
		sws_scale(fSwsContext, &buf8, &bpr, 0,
			fInputFormat.u.raw_video.display.line_count, fFrame->data,
			fFrame->linesize);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		encodeStatus = _EncodeVideoFrame(fFrame, info);
// SPDX-SnippetEnd
		if (encodeStatus != B_OK)
			break;

		// Skip to the next frame (but usually, there is only one to encode
		// for video).
		frameCount--;
		fFramesWritten++;
		buffer = (const void*)((const uint8*)buffer + bufferSize);
	}

	return encodeStatus;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Without a frame the codec gives all pictures that it still holds. */
status_t
AVCodecEncoder::_EncodeVideoFrame(AVFrame* frame, media_encode_info* info)
{
	// Encode one video chunk/frame.
	int result = avcodec_send_frame(fCodecContext, frame);
	if (result < 0) {
		TRACE("  avcodec_send_frame() failed: %d\n", result);
		return B_ERROR;
	}

	// Increase the frame pts as in the ffmpeg sample code
	if (frame != NULL)
		frame->pts++;

	return _WritePackets(info);
}
// SPDX-SnippetEnd
