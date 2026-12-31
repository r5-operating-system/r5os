/*
 * Copyright (C) 2001 Carlos Hasan
 * Copyright (C) 2001 François Revol
 * Copyright (C) 2001 Axel Dörfler
 * Copyright (C) 2004 Marcus Overhagen
 * Copyright (C) 2009 Stephan Amßus <superstippi@gmx.de>
 * Copyright (C) 2014 Colin Günther <coling@gmx.de>
 * Copyright (C) 2015 Adrien Destugues <pulkomandy@pulkomandy.tk>
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */

//! libavcodec based decoder for Haiku


#include "AVCodecDecoder.h"

#include <new>

#include <assert.h>
#include <string.h>
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <syslog.h>
// SPDX-SnippetEnd

#include <Bitmap.h>
#include <Debug.h>
#include <OS.h>
#include <String.h>

#include "Utilities.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "DecodedPicture.h"
#include "MediaMisc.h"
#include "ServerInterface.h"
#include "VideoCheck.h"
#include "VideoColors.h"
// SPDX-SnippetEnd


#undef TRACE
//#define TRACE_AV_CODEC
#ifdef TRACE_AV_CODEC
#	define TRACE(x...)	printf(x)
#	define TRACE_AUDIO(x...)	printf(x)
#	define TRACE_VIDEO(x...)	printf(x)
#else
#	define TRACE(x...)
#	define TRACE_AUDIO(x...)
#	define TRACE_VIDEO(x...)
#endif

//#define LOG_STREAM_TO_FILE
#ifdef LOG_STREAM_TO_FILE
#	include <File.h>
	static BFile sAudioStreamLogFile(
		"/boot/home/Desktop/AVCodecDebugAudioStream.raw",
		B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	static BFile sVideoStreamLogFile(
		"/boot/home/Desktop/AVCodecDebugVideoStream.raw",
		B_CREATE_FILE | B_ERASE_FILE | B_WRITE_ONLY);
	static int sDumpedPackets = 0;
#endif

typedef AVCodecID CodecID;

struct wave_format_ex {
	uint16 format_tag;
	uint16 channels;
	uint32 frames_per_sec;
	uint32 avg_bytes_per_sec;
	uint16 block_align;
	uint16 bits_per_sample;
	uint16 extra_size;
	// extra_data[extra_size]
} _PACKED;

struct avformat_codec_context {
	int sample_rate;
	int channels;
};


// profiling related globals
#define DO_PROFILING 0
#if DO_PROFILING
static bigtime_t decodingTime = 0;
static bigtime_t conversionTime = 0;
static long profileCounter = 0;
#endif


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// What is kept for the processor when the graphics card fails. 64 MiB is five
// seconds of video at 100 Mbit/s, and a key frame comes more often than that in
// most files.
static const size_t kMaxHeldSize = 64 * 1024 * 1024;
static const size_t kMaxHeldPackets = 2048;

// After the start or a seek a stream can refer to pictures that are not there.
// That is not a fault of the graphics card, so this many are passed over.
static const int32 kMaxErrorsBeforePicture = 16;

// A film is reported after this many pictures and this much time, so that a
// thumbnail and the cover of a song are not.
static const int32 kPicturesBeforeReport = 10;
static const bigtime_t kTimeBeforeReport = 1000000;


/*!	The name on the box of a film. FFmpeg's own is "H.264 / AVC / MPEG-4 AVC /
	MPEG-4 part 10".
*/
static BString
short_format_name(const AVCodec* codec)
{
	switch (codec->id) {
		case AV_CODEC_ID_AV1:
			return "AV1";
		case AV_CODEC_ID_VP8:
			return "VP8";
		case AV_CODEC_ID_VP9:
			return "VP9";
		case AV_CODEC_ID_MPEG1VIDEO:
			return "MPEG-1";
		case AV_CODEC_ID_MPEG2VIDEO:
			return "MPEG-2";
		case AV_CODEC_ID_MPEG4:
			return "MPEG-4";
		default:
			break;
	}
	BString name(codec->long_name != NULL ? codec->long_name : codec->name);
	static const char* const kEnds[] = { " / ", " (" };
	for (size_t i = 0; i < B_COUNT_OF(kEnds); i++) {
		int32 end = name.FindFirst(kEnds[i]);
		if (end > 0)
			name.Truncate(end);
	}
	return name;
}


static double
display_aspect(const AVFrame* picture)
{
	double aspect = (double)picture->width / picture->height;
	const AVRational pixel = picture->sample_aspect_ratio;
	if (pixel.num > 0 && pixel.den > 0)
		aspect *= av_q2d(pixel);
	return aspect;
}
// SPDX-SnippetEnd


AVCodecDecoder::AVCodecDecoder()
	:
	fHeader(),
	fInputFormat(),
	fFrame(0),
	fIsAudio(false),
	fCodec(NULL),
	fCodecContext(NULL),
	fResampleContext(NULL),
	fDecodedData(NULL),
	fDecodedDataSizeInBytes(0),
	fPostProcessedDecodedPicture(av_frame_alloc()),
	fRawDecodedPicture(av_frame_alloc()),
	fRawDecodedAudio(av_frame_alloc()),

	fCodecInitDone(false),

	fSwsContext(NULL),

	fExtraData(NULL),
	fExtraDataSize(0),
	fBlockAlign(0),

	fOutputColorSpace(B_NO_COLOR_SPACE),
	fOutputFrameCount(0),
	fOutputFrameRate(1.0),
	fOutputFrameSize(0),
	fInputFrameSize(0),

	fChunkBuffer(NULL),
	fChunkBufferSize(0),
	fAudioDecodeError(false),

	fDecodedDataBuffer(av_frame_alloc()),
	fDecodedDataBufferOffset(0),
	fDecodedDataBufferSize(0),
	fTempPacket(NULL),
	fBufferSinkContext(NULL),
	fBufferSourceContext(NULL),
	fFilterGraph(NULL),
	fFilterFrame(NULL)
{
	TRACE("AVCodecDecoder::AVCodecDecoder()\n");

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fOutputWidth = 0;
	fOutputHeight = 0;
	fOutputAspect = 0;
	fHardwareSettings = hardware_video_settings();
	fHardwareDevice = NULL;
	fHardwarePicture = NULL;
	fHardware = false;
	fKeepOnCard = false;
	fFinishedPicture = NULL;
	fHardwareRefused = false;
	fHardwareFailedCheck = false;
	fHardwarePictures = 0;
	fHardwareErrors = 0;
	fHardwarePicturesSinceSeek = 0;
	static int32 sReportNumber = 0;
	fReportNumber = atomic_add(&sReportNumber, 1);
	fPicturesToReport = kPicturesBeforeReport;
	fNextReportTime = 0;
	fReported = false;
	fHeldSize = 0;
	fNextHeldPacket = 0;
	fHoldPackets = false;
	fWaitForKeyFrame = false;
	fLastPacketNumber = 0;
	fNextPictureTime = 0;
	fLastPictureTime = AV_NOPTS_VALUE;
// SPDX-SnippetEnd
}


AVCodecDecoder::~AVCodecDecoder()
{
	TRACE("[%c] AVCodecDecoder::~AVCodecDecoder()\n", fIsAudio ? 'a' : 'v');

#if DO_PROFILING
	if (profileCounter > 0) {
		printf("[%c] profile: d1 = %lld, d2 = %lld (%lld)\n",
			fIsAudio ? 'a' : 'v', decodingTime / profileCounter,
			conversionTime / profileCounter, fFrame);
	}
#endif

	swr_free(&fResampleContext);
	free(fChunkBuffer);
	free(fDecodedData);

	av_frame_free(&fPostProcessedDecodedPicture);
	av_frame_free(&fRawDecodedPicture);
	if (fRawDecodedAudio != NULL)
		av_free(fRawDecodedAudio->opaque);
	av_frame_free(&fRawDecodedAudio);
	if (fCodecContext != NULL) {
		fCodecContext->extradata = NULL;
		avcodec_free_context(&fCodecContext);
	}
	av_frame_free(&fDecodedDataBuffer);

	av_frame_free(&fFilterFrame);
	avfilter_graph_free(&fFilterGraph);

	if (fSwsContext != NULL)
		sws_freeContext(fSwsContext);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (fReported)
		_SendVideoReport(0, 0);
	_ForgetHeldPackets(fHeldPackets.size());
	av_frame_free(&fHardwarePicture);
	HardwareVideo::PutDevice(fHardwareDevice);
	if (fHardware && fHardwarePictures > 0) {
		syslog(LOG_INFO, "video: %" B_PRId32 " pictures from the graphics "
			"card, the film is closed\n", fHardwarePictures);
	}
// SPDX-SnippetEnd

	delete[] fExtraData;

	av_packet_free(&fTempPacket);
}


void
AVCodecDecoder::GetCodecInfo(media_codec_info* mci)
{
	snprintf(mci->short_name, 32, "%s", fCodec->name);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	snprintf(mci->pretty_name, 96, "%s%s", fCodec->long_name,
		fHardware && !fHardwareSettings.testPretend ? " (graphics card)" : "");
// SPDX-SnippetEnd
	mci->id = 0;
	mci->sub_id = fCodec->id;
}


status_t
AVCodecDecoder::Setup(media_format* ioEncodedFormat, const void* infoBuffer,
	size_t infoSize)
{
	if (ioEncodedFormat->type != B_MEDIA_ENCODED_AUDIO
		&& ioEncodedFormat->type != B_MEDIA_ENCODED_VIDEO)
		return B_ERROR;

	// Frames are allocated in the constructor, which can't report errors.
	if (fPostProcessedDecodedPicture == NULL || fRawDecodedPicture == NULL
			|| fRawDecodedAudio == NULL || fDecodedDataBuffer == NULL)
	return B_NO_MEMORY;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// another track: nothing of the last one is of use
	fCodecInitDone = false;
	_ForgetHeldPackets(fHeldPackets.size());
	fHoldPackets = false;
	fWaitForKeyFrame = false;
	fLastPacketNumber = 0;
	fOutputWidth = 0;
	fOutputHeight = 0;
	free(fDecodedData);
	fDecodedData = NULL;
	fDecodedDataSizeInBytes = 0;
	fDecodedDataBufferSize = 0;
	fDecodedDataBufferOffset = 0;
	fFrame = 0;
	fNextPictureTime = 0;
	fLastPictureTime = AV_NOPTS_VALUE;
	fHDR.Unset();
// SPDX-SnippetEnd

	fIsAudio = (ioEncodedFormat->type == B_MEDIA_ENCODED_AUDIO);
	TRACE("[%c] AVCodecDecoder::Setup()\n", fIsAudio ? 'a' : 'v');

#ifdef TRACE_AV_CODEC
	char buffer[1024];
	string_for_format(*ioEncodedFormat, buffer, sizeof(buffer));
	TRACE("[%c]   input_format = %s\n", fIsAudio ? 'a' : 'v', buffer);
	TRACE("[%c]   infoSize = %ld\n", fIsAudio ? 'a' : 'v', infoSize);
	TRACE("[%c]   user_data_type = %08" B_PRIx32 "\n", fIsAudio ? 'a' : 'v',
		ioEncodedFormat->user_data_type);
	TRACE("[%c]   meta_data_size = %" B_PRId32 "\n", fIsAudio ? 'a' : 'v',
		ioEncodedFormat->MetaDataSize());
#endif

	media_format_description description;
	if (BMediaFormats().GetCodeFor(*ioEncodedFormat,
			B_MISC_FORMAT_FAMILY, &description) == B_OK) {
		if (description.u.misc.file_format != 'ffmp')
			return B_NOT_SUPPORTED;
		fCodec = avcodec_find_decoder(static_cast<CodecID>(
			description.u.misc.codec));
		if (fCodec == NULL) {
			TRACE("  unable to find the correct FFmpeg decoder (id = %" B_PRIu32 ")\n",
				description.u.misc.codec);
			return B_ERROR;
		}
		TRACE("  found decoder %s\n", fCodec->name);

		const void* extraData = infoBuffer;
		fExtraDataSize = infoSize;
		if (description.family == B_WAV_FORMAT_FAMILY
				&& infoSize >= sizeof(wave_format_ex)) {
			TRACE("  trying to use wave_format_ex\n");
			// Special case extra data in B_WAV_FORMAT_FAMILY
			const wave_format_ex* waveFormatData
				= (const wave_format_ex*)infoBuffer;

			size_t waveFormatSize = infoSize;
			if (waveFormatData != NULL && waveFormatSize > 0) {
				fBlockAlign = waveFormatData->block_align;
				TRACE("  found block align: %d\n", fBlockAlign);
				fExtraDataSize = waveFormatData->extra_size;
				// skip the wave_format_ex from the extra data.
				extraData = waveFormatData + 1;
			}
		} else {
			if (fIsAudio) {
				fBlockAlign
					= ioEncodedFormat->u.encoded_audio.output.buffer_size;
				TRACE("  using buffer_size as block align: %d\n",
					fBlockAlign);
			}
		}
		if (extraData != NULL && fExtraDataSize > 0) {
			TRACE("AVCodecDecoder: extra data size %ld\n", infoSize);
			delete[] fExtraData;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// FFmpeg may read a little past the end
			fExtraData = new(std::nothrow) char[fExtraDataSize
				+ AV_INPUT_BUFFER_PADDING_SIZE]();
// SPDX-SnippetEnd
			if (fExtraData != NULL)
				memcpy(fExtraData, infoBuffer, fExtraDataSize);
			else
				fExtraDataSize = 0;
		}

		fInputFormat = *ioEncodedFormat;
		return B_OK;
	} else {
		TRACE("AVCodecDecoder: BMediaFormats().GetCodeFor() failed.\n");
	}

	printf("AVCodecDecoder::Setup failed!\n");
	return B_ERROR;
}


status_t
AVCodecDecoder::SeekedTo(int64 frame, bigtime_t time)
{
	status_t ret = B_OK;
	// Reset the FFmpeg codec to flush buffers, so we keep the sync
	if (fCodecInitDone) {
		avcodec_flush_buffers(fCodecContext);
		_ResetTempPacket();
	}

	// Flush internal buffers as well.
	free(fChunkBuffer);
	fChunkBuffer = NULL;
	fChunkBufferSize = 0;
	fDecodedDataBufferOffset = 0;
	fDecodedDataBufferSize = 0;
	fDecodedDataSizeInBytes = 0;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	_ForgetHeldPackets(fHeldPackets.size());
	fHoldPackets = false;
	fWaitForKeyFrame = false;
	fHardwareErrors = 0;
	fHardwarePicturesSinceSeek = 0;
// SPDX-SnippetEnd

	fFrame = frame;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fNextPictureTime = time;
	fLastPictureTime = AV_NOPTS_VALUE;
// SPDX-SnippetEnd

	return ret;
}


status_t
AVCodecDecoder::NegotiateOutputFormat(media_format* inOutFormat)
{
	TRACE("AVCodecDecoder::NegotiateOutputFormat() [%c] \n",
		fIsAudio ? 'a' : 'v');

#ifdef TRACE_AV_CODEC
	char buffer[1024];
	string_for_format(*inOutFormat, buffer, sizeof(buffer));
	TRACE("  [%c]  requested format = %s\n", fIsAudio ? 'a' : 'v', buffer);
#endif

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The format does not depend on what the program asks for, except for the
	// size of a buffer. When it is known already the decoder stays as it is: a
	// new one would lose what was decoded to find the format.
	if (fCodecInitDone) {
		_RepeatOutputFormat(inOutFormat);
		return B_OK;
	}
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	status_t contextStatus = _NewCodecContext();
	if (contextStatus != B_OK)
		return contextStatus;
// SPDX-SnippetEnd

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	status_t status = fIsAudio ? _NegotiateAudioOutputFormat(inOutFormat)
		: _NegotiateVideoOutputFormat(inOutFormat);

	// Without a format there is nothing to decode into. Decode() then returns
	// B_NO_INIT.
	if (status != B_OK)
		fCodecInitDone = false;
	fOutputFormat = *inOutFormat;
	return status;
// SPDX-SnippetEnd
}


status_t
AVCodecDecoder::Decode(void* outBuffer, int64* outFrameCount,
	media_header* mediaHeader, media_decode_info* info)
{
	if (!fCodecInitDone)
		return B_NO_INIT;

	status_t ret;
	if (fIsAudio)
		ret = _DecodeAudio(outBuffer, outFrameCount, mediaHeader, info);
	else
		ret = _DecodeVideo(outBuffer, outFrameCount, mediaHeader, info);

	return ret;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
status_t
AVCodecDecoder::Perform(perform_code code, void* data)
{
	if (code != B_DECODER_READ_PICTURE)
		return Decoder::Perform(code, data);

	decoder_picture_request* request = (decoder_picture_request*)data;
	if (request == NULL || request->size < sizeof(decoder_picture_request))
		return B_BAD_VALUE;
	if (!fCodecInitDone)
		request->status = B_NO_INIT;
	else if (fIsAudio)
		request->status = B_NOT_SUPPORTED;
	else
		request->status = _ReadPicture(request);
	return request->status;
}


/*!	As Decode(), but the program gets the picture as the codec made it. */
status_t
AVCodecDecoder::_ReadPicture(decoder_picture_request* request)
{
	if (fDecodedDataSizeInBytes > 0) {
		// NegotiateOutputFormat() already decoded this one.
		fDecodedDataSizeInBytes = 0;
	} else {
		fKeepOnCard = true;
		status_t status = _ReceiveNextVideoFrame();
		fKeepOnCard = false;
		if (status != B_OK)
			return status;
		_UpdateMediaHeaderForVideoFrame();
		fFinishedPicture = _Deinterlace();
		fFrame++;
	}

	request->header = fHeader;
	// The Graphics Kit gets the colors of an HDR film as a table.
	AVBufferRef* table = NULL;
	if (fHDR.SetTo(fRawDecodedPicture)
		&& DecodedPicture::IsSupported(fFinishedPicture)) {
		table = fHDR.Table(DecodedPicture::SampleFormat(fFinishedPicture));
		if (table == NULL)
			return B_NO_MEMORY;
	}
	status_t status = DecodedPicture::Get(fFinishedPicture, fOutputAspect,
		request->picture, table);
	if (status != B_NOT_SUPPORTED)
		return status;

	// A format that the Graphics Kit cannot draw. It never is on the graphics
	// card, see _ReceivePicture().
	AVFrame* converted = av_frame_alloc();
	if (converted == NULL)
		return B_NO_MEMORY;
	converted->format = AV_PIX_FMT_BGR0;
	converted->width = fFinishedPicture->width;
	converted->height = fFinishedPicture->height;
	converted->sample_aspect_ratio = fFinishedPicture->sample_aspect_ratio;
	status = av_frame_get_buffer(converted, 0) == 0 ? B_OK : B_NO_MEMORY;
	if (status == B_OK) {
		status = _ConvertPicture(fFinishedPicture, converted->data[0],
			converted->linesize[0], converted->width, converted->height,
			AV_PIX_FMT_BGR0);
	}
	if (status == B_OK) {
		status = DecodedPicture::Get(converted, fOutputAspect,
			request->picture);
	}
	av_frame_free(&converted);
	return status;
}


/*!	The answer to a program that asks for the format again. For sound it can ask
	for another size of buffer.
*/
void
AVCodecDecoder::_RepeatOutputFormat(media_format* inOutFormat)
{
	if (fIsAudio) {
		size_t bufferSize = inOutFormat->u.raw_audio.buffer_size;
		if (bufferSize == 0)
			bufferSize = 512 * fOutputFrameSize;
		fOutputFormat.u.raw_audio.buffer_size = bufferSize;
		fOutputFrameCount = bufferSize / fOutputFrameSize;

		// _ResetRawDecodedAudio() makes one of the new size
		free(fDecodedData);
		fDecodedData = NULL;
		fDecodedDataSizeInBytes = 0;
	}
	*inOutFormat = fOutputFormat;
}
// SPDX-SnippetEnd


// #pragma mark -


void
AVCodecDecoder::_ResetTempPacket()
{
	if (fTempPacket == NULL)
		fTempPacket = av_packet_alloc();
	fTempPacket->size = 0;
	fTempPacket->data = NULL;
}


static int
get_channel_count(AVCodecContext* context)
{
	return context->ch_layout.nb_channels;
}


static void
set_channel_count(AVCodecContext* context, int count)
{
	context->ch_layout.nb_channels = count;
}


status_t
AVCodecDecoder::_NegotiateAudioOutputFormat(media_format* inOutFormat)
{
	TRACE("AVCodecDecoder::_NegotiateAudioOutputFormat()\n");

	_ApplyEssentialAudioContainerPropertiesToContext();
		// This makes audio formats play that encode the audio properties in
		// the audio container (e.g. WMA) and not in the audio frames
		// themself (e.g. MP3).
		// Note: Doing this step unconditionally is OK, because the first call
		// to _DecodeNextAudioFrameChunk() will update the essential audio
		// format properties accordingly regardless of the settings here.

	if (avcodec_open2(fCodecContext, fCodec, NULL) < 0) {
		TRACE("avcodec_open() failed to init codec!\n");
		return B_ERROR;
	}
	fCodecInitDone = true;

	free(fChunkBuffer);
	fChunkBuffer = NULL;
	fChunkBufferSize = 0;
	fAudioDecodeError = false;
	fDecodedDataBufferOffset = 0;
	fDecodedDataBufferSize = 0;

	_ResetTempPacket();

	status_t statusOfDecodingFirstFrameChunk = _DecodeNextAudioFrameChunk();
	if (statusOfDecodingFirstFrameChunk != B_OK) {
		TRACE("[a] decoding first audio frame chunk failed\n");
		return B_ERROR;
	}

	media_multi_audio_format outputAudioFormat;
	outputAudioFormat = media_raw_audio_format::wildcard;
	outputAudioFormat.byte_order = B_MEDIA_HOST_ENDIAN;
	outputAudioFormat.frame_rate = fCodecContext->sample_rate;
	outputAudioFormat.channel_count = get_channel_count(fCodecContext);
	ConvertAVSampleFormatToRawAudioFormat(fCodecContext->sample_fmt,
		outputAudioFormat.format);
	// Check that format is not still a wild card!
	if (outputAudioFormat.format == 0) {
		TRACE("  format still a wild-card, assuming B_AUDIO_SHORT.\n");
		outputAudioFormat.format = media_raw_audio_format::B_AUDIO_SHORT;
	}
	outputAudioFormat.buffer_size = inOutFormat->u.raw_audio.buffer_size;
	// Check that buffer_size has a sane value
	size_t sampleSize = outputAudioFormat.format
		& media_raw_audio_format::B_AUDIO_SIZE_MASK;
	if (outputAudioFormat.buffer_size == 0) {
		outputAudioFormat.buffer_size = 512 * sampleSize
			* outputAudioFormat.channel_count;
	}

	inOutFormat->type = B_MEDIA_RAW_AUDIO;
	inOutFormat->u.raw_audio = outputAudioFormat;
	inOutFormat->require_flags = 0;
	inOutFormat->deny_flags = B_MEDIA_MAUI_UNDEFINED_FLAGS;

	// Initialize variables needed to manage decoding as much audio frames as
	// needed to fill the buffer_size.
	fOutputFrameSize = sampleSize * outputAudioFormat.channel_count;
	fOutputFrameCount = outputAudioFormat.buffer_size / fOutputFrameSize;
	fOutputFrameRate = outputAudioFormat.frame_rate;
	if (av_sample_fmt_is_planar(fCodecContext->sample_fmt))
		fInputFrameSize = sampleSize;
	else
		fInputFrameSize = fOutputFrameSize;

	fRawDecodedAudio->opaque
		= av_realloc(fRawDecodedAudio->opaque, sizeof(avformat_codec_context));
	if (fRawDecodedAudio->opaque == NULL)
		return B_NO_MEMORY;

	// sets the passed pointer to NULL
	swr_free(&fResampleContext);
	if (av_sample_fmt_is_planar(fCodecContext->sample_fmt)) {
		swr_alloc_set_opts2(&fResampleContext,
			&fCodecContext->ch_layout,
			fCodecContext->request_sample_fmt,
			fCodecContext->sample_rate,
			&fCodecContext->ch_layout,
			fCodecContext->sample_fmt,
			fCodecContext->sample_rate,
			0, NULL);
		swr_init(fResampleContext);
	}

	TRACE("  bit_rate = %" PRId64 ", sample_rate = %d, channels = %d, "
		"output frame size: %d, count: %" B_PRId32 ", rate: %.2f\n",
		fCodecContext->bit_rate, fCodecContext->sample_rate, fCodecContext->ch_layout.nb_channels,
		fOutputFrameSize, fOutputFrameCount, fOutputFrameRate);

	return B_OK;
}


status_t
AVCodecDecoder::_NegotiateVideoOutputFormat(media_format* inOutFormat)
{
	TRACE("AVCodecDecoder::_NegotiateVideoOutputFormat()\n");

	TRACE("  requested video format 0x%x\n",
		inOutFormat->u.raw_video.display.format);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// The processor when there is no graphics card for this video.
	_TryHardware();
	if (!fHardware) {
		status_t status = _OpenVideoCodec(fCodec);
		if (status != B_OK)
			return status;
	}
// SPDX-SnippetEnd

	fOutputColorSpace = B_RGB32;

	if (fSwsContext != NULL)
		sws_freeContext(fSwsContext);
	fSwsContext = NULL;

	free(fChunkBuffer);
	fChunkBuffer = NULL;
	fChunkBufferSize = 0;

	_ResetTempPacket();

	status_t statusOfDecodingFirstFrame = _DecodeNextVideoFrame();
	if (statusOfDecodingFirstFrame != B_OK) {
		TRACE("[v] decoding first video frame failed\n");
		return B_ERROR;
	}

	inOutFormat->type = B_MEDIA_RAW_VIDEO;
	inOutFormat->require_flags = 0;
	inOutFormat->deny_flags = B_MEDIA_MAUI_UNDEFINED_FLAGS;
	inOutFormat->u.raw_video = fInputFormat.u.encoded_video.output;
	inOutFormat->u.raw_video.interlace = 1;
		// Progressive (non-interlaced) video frames are delivered
	inOutFormat->u.raw_video.first_active
		= fHeader.u.raw_video.first_active_line;
	inOutFormat->u.raw_video.last_active = fHeader.u.raw_video.line_count;
	inOutFormat->u.raw_video.pixel_width_aspect
		= fHeader.u.raw_video.pixel_width_aspect;
	inOutFormat->u.raw_video.pixel_height_aspect
		= fHeader.u.raw_video.pixel_height_aspect;
	// The framerate in fCodecContext is not always equivalent to the field rate. Instead it can
	// be some internal value of the codec, for example mpeg4 uses a framerate of 90000 and then
	// the video frames have timestamps that are several hundred values apart. This allows for
	// example mixing 50 and 60Hz video in the same stream.
	//
	// Normally in ffmepg, one would use av_guess_frame_rate to compute this, but we can't do this
	// here because we don't have direct access to the AVFormatContext nor the AVStream (in our
	// architecture these are only available in the AVFormatReader class). So we provide a similar
	// implementation here, trying to guess from the input format properties and the info for the
	// first frame which we just decoded (that updates fCodecContext inside ffmpeg).
	//
	// If we don't know, the field can also be set to 0, and we will still provide correct
	// presentation timestamps for each individual frame.
	//
	// TODO The field_rate is twice the frame rate for interlaced streams, so we need to determine
	// if we are decoding an interlaced stream, and wether ffmpeg delivers every half-frame or not
	// in that case (since we let ffmpeg do the deinterlacing).
	float fromFormat = fInputFormat.u.encoded_video.output.field_rate;
	if (fromFormat < 70)
		inOutFormat->u.raw_video.field_rate = fromFormat;
	// See if the codec knows better (adapted from av_guess_frame_rate in ffmpeg)
	AVRational codec_fr = fCodecContext->framerate;
	if (codec_fr.num > 0 && codec_fr.den > 0
		&& (fromFormat == 0 || av_q2d(codec_fr) < fromFormat * 0.7)) {
		inOutFormat->u.raw_video.field_rate = av_q2d(fCodecContext->framerate);
	}
	inOutFormat->u.raw_video.display.format = fOutputColorSpace;
	inOutFormat->u.raw_video.display.line_width
		= fHeader.u.raw_video.display_line_width;
	inOutFormat->u.raw_video.display.line_count
		= fHeader.u.raw_video.display_line_count;
	inOutFormat->u.raw_video.display.bytes_per_row
		= fHeader.u.raw_video.bytes_per_row;

#ifdef TRACE_AV_CODEC
	char buffer[1024];
	string_for_format(*inOutFormat, buffer, sizeof(buffer));
	TRACE("[v]  outFormat = %s\n", buffer);
	TRACE("  returned  video format 0x%x\n",
		inOutFormat->u.raw_video.display.format);
#endif

	return B_OK;
}


/*! \brief Fills the outBuffer with one or more already decoded audio frames.

	Besides the main duty described above, this method also fills out the other
	output parameters as documented below.

	\param outBuffer Pointer to the output buffer to copy the decoded audio
		frames to.
	\param outFrameCount Pointer to the output variable to assign the number of
		copied audio frames (usually several audio frames at once).
	\param mediaHeader Pointer to the output media header that contains the
		properties of the decoded audio frame being the first in the outBuffer.
	\param info Specifies additional decoding parameters. (Note: unused).

	\returns B_OK Decoding audio frames succeeded.
	\returns B_LAST_BUFFER_ERROR There are no more audio frames available.
	\returns Other error codes
*/
status_t
AVCodecDecoder::_DecodeAudio(void* outBuffer, int64* outFrameCount,
	media_header* mediaHeader, media_decode_info* info)
{
	TRACE_AUDIO("AVCodecDecoder::_DecodeAudio(audio start_time %.6fs)\n",
		mediaHeader->start_time / 1000000.0);

	status_t audioDecodingStatus
		= fDecodedDataSizeInBytes > 0 ? B_OK : _DecodeNextAudioFrame();

	if (audioDecodingStatus != B_OK)
		return audioDecodingStatus;

	*outFrameCount = fDecodedDataSizeInBytes / fOutputFrameSize;
	*mediaHeader = fHeader;
	memcpy(outBuffer, fDecodedData, fDecodedDataSizeInBytes);

	fDecodedDataSizeInBytes = 0;

	return B_OK;
}


/*! \brief Fills the outBuffer with an already decoded video frame.

	Besides the main duty described above, this method also fills out the other
	output parameters as documented below.

	\param outBuffer Pointer to the output buffer to copy the decoded video
		frame to.
	\param outFrameCount Pointer to the output variable to assign the number of
		copied video frames (usually one video frame).
	\param mediaHeader Pointer to the output media header that contains the
		decoded video frame properties.
	\param info Specifies additional decoding parameters. (Note: unused).

	\returns B_OK Decoding a video frame succeeded.
	\returns B_LAST_BUFFER_ERROR There are no more video frames available.
	\returns Other error codes
*/
status_t
AVCodecDecoder::_DecodeVideo(void* outBuffer, int64* outFrameCount,
	media_header* mediaHeader, media_decode_info* info)
{
	status_t videoDecodingStatus
		= fDecodedDataSizeInBytes > 0 ? B_OK : _DecodeNextVideoFrame();

	if (videoDecodingStatus != B_OK)
		return videoDecodingStatus;

	*outFrameCount = 1;
	*mediaHeader = fHeader;
	memcpy(outBuffer, fDecodedData, mediaHeader->size_used);

	fDecodedDataSizeInBytes = 0;

	return B_OK;
}


/*!	\brief Decodes next audio frame.

	We decode at least one audio frame into fDecodedData. To achieve this goal,
    we might need to request several chunks of encoded data resulting in a
    variable execution time of this function.

    The length of the decoded audio frame(s) is stored in
    fDecodedDataSizeInBytes. If this variable is greater than zero you can
    assert that all audio frames in fDecodedData are valid.

	It is assumed that the number of expected audio frames is stored in
	fOutputFrameCount. So _DecodeNextAudioFrame() must be called only after
	fOutputFrameCount has been set.

	Note: fOutputFrameCount contains the maximum number of frames a caller
	of BMediaDecoder::Decode() expects to receive. There is a direct
	relationship between fOutputFrameCount and the buffer size a caller of
	BMediaDecoder::Decode() will provide so we make sure to respect this limit
	for fDecodedDataSizeInBytes.

	On return with status code B_OK the following conditions hold true:
		1. fDecodedData contains as much audio frames as the caller of
		   BMediaDecoder::Decode() expects.
		2. fDecodedData contains lesser audio frames as the caller of
		   BMediaDecoder::Decode() expects only when one of the following
		   conditions hold true:
		       i  No more audio frames left. Consecutive calls to
		          _DecodeNextAudioFrame() will then result in the return of
		          status code B_LAST_BUFFER_ERROR.
		       ii TODO: A change in the size of the audio frames.
		3. fHeader is populated with the audio frame properties of the first
		   audio frame in fDecodedData. Especially the start_time field of
		   fHeader relates to that first audio frame. Start times of
		   consecutive audio frames in fDecodedData have to be calculated
		   manually (using the frame rate and the frame duration) if the
		   caller needs them.

	TODO: Handle change of channel_count. Such a change results in a change of
	the audio frame size and thus has different buffer requirements.
	The most sane approach for implementing this is to return the audio frames
	that were still decoded with the previous channel_count and inform the
	client of BMediaDecoder::Decode() about the change so that it can adapt to
	it. Furthermore we need to adapt our fDecodedData to the new buffer size
	requirements accordingly.

	\returns B_OK when we successfully decoded enough audio frames
	\returns B_LAST_BUFFER_ERROR when there are no more audio frames available.
	\returns Other Errors
*/
status_t
AVCodecDecoder::_DecodeNextAudioFrame()
{
	assert(fTempPacket->size >= 0);
	assert(fDecodedDataSizeInBytes == 0);
		// _DecodeNextAudioFrame needs to be called on empty fDecodedData only!
		// If this assert holds wrong we have a bug somewhere.

	status_t resetStatus = _ResetRawDecodedAudio();
	if (resetStatus != B_OK)
		return resetStatus;

	while (fRawDecodedAudio->nb_samples < fOutputFrameCount) {
		_CheckAndFixConditionsThatHintAtBrokenAudioCodeBelow();

		bool decodedDataBufferHasData = fDecodedDataBufferSize > 0;
		if (decodedDataBufferHasData) {
			_MoveAudioFramesToRawDecodedAudioAndUpdateStartTimes();
			continue;
		}

		status_t decodeAudioChunkStatus = _DecodeNextAudioFrameChunk();
		if (decodeAudioChunkStatus == B_LAST_BUFFER_ERROR
				&& fRawDecodedAudio->nb_samples > 0)
			break;
		if (decodeAudioChunkStatus != B_OK)
			return decodeAudioChunkStatus;
	}

	fFrame += fRawDecodedAudio->nb_samples;
	fDecodedDataSizeInBytes = fRawDecodedAudio->linesize[0];

	_UpdateMediaHeaderForAudioFrame();

#ifdef DEBUG
	dump_ffframe_audio(fRawDecodedAudio, "ffaudi");
#endif

	TRACE_AUDIO("  frame count: %d current: %" B_PRId64 "\n",
		fRawDecodedAudio->nb_samples, fFrame);

	return B_OK;
}


/*!	\brief Applies all essential audio input properties to fCodecContext that were
		passed to AVCodecDecoder when Setup() was called.

	Note: This function must be called before the AVCodec is opened via
	avcodec_open2(). Otherwise the behaviour of FFMPEG's audio decoding
	function avcodec_receive_frame() is undefined.

	Essential properties applied from fInputFormat.u.encoded_audio:
		- bit_rate copied to fCodecContext->bit_rate
		- frame_size copied to fCodecContext->frame_size
		- output.format converted to fCodecContext->sample_fmt
		- output.frame_rate copied to fCodecContext->sample_rate
		- output.channel_count copied to fCodecContext->channels

	Other essential properties being applied:
		- fBlockAlign to fCodecContext->block_align
		- fExtraData to fCodecContext->extradata
		- fExtraDataSize to fCodecContext->extradata_size

	TODO: Either the following documentation section should be removed or this
	TODO when it is clear whether fInputFormat.MetaData() and
	fInputFormat.MetaDataSize() have to be applied to fCodecContext. See the related
	TODO in the method implementation.
	Only applied when fInputFormat.MetaDataSize() is greater than zero:
		- fInputFormat.MetaData() to fCodecContext->extradata
		- fInputFormat.MetaDataSize() to fCodecContext->extradata_size
*/
void
AVCodecDecoder::_ApplyEssentialAudioContainerPropertiesToContext()
{
	media_encoded_audio_format containerProperties
		= fInputFormat.u.encoded_audio;

	fCodecContext->bit_rate
		= static_cast<int>(containerProperties.bit_rate);
	fCodecContext->frame_size
		= static_cast<int>(containerProperties.frame_size);
	ConvertRawAudioFormatToAVSampleFormat(
		containerProperties.output.format, fCodecContext->sample_fmt);
	ConvertRawAudioFormatToAVSampleFormat(
		containerProperties.output.format, fCodecContext->request_sample_fmt);
	fCodecContext->sample_rate
		= static_cast<int>(containerProperties.output.frame_rate);
	int channel_count = static_cast<int>(containerProperties.output.channel_count);
	// Check that channel count is not still a wild card!
	if (channel_count == 0) {
		TRACE("  channel_count still a wild-card, assuming stereo.\n");
		set_channel_count(fCodecContext, 2);
	} else
		set_channel_count(fCodecContext, channel_count);

	fCodecContext->block_align = fBlockAlign;
	fCodecContext->extradata = reinterpret_cast<uint8_t*>(fExtraData);
	fCodecContext->extradata_size = fExtraDataSize;

	// TODO: This probably needs to go away, there is some misconception
	// about extra data / info buffer and meta data. See
	// Reader::GetStreamInfo(). The AVFormatReader puts extradata and
	// extradata_size into media_format::MetaData(), but used to ignore
	// the infoBuffer passed to GetStreamInfo(). I think this may be why
	// the code below was added.
	if (fInputFormat.MetaDataSize() > 0) {
		fCodecContext->extradata = static_cast<uint8_t*>(
			const_cast<void*>(fInputFormat.MetaData()));
		fCodecContext->extradata_size = fInputFormat.MetaDataSize();
	}

	TRACE("  bit_rate %" PRId64 ", sample_rate %d, channels %d, block_align %d, "
		"extradata_size %d\n",
		fCodecContext->bit_rate,
		fCodecContext->sample_rate,
		fCodecContext->ch_layout.nb_channels,
		fCodecContext->block_align,
		fCodecContext->extradata_size);
}


/*!	\brief Resets important fields in fRawDecodedVideo to their default values.

	Note: Also initializes fDecodedData if not done already.

	\returns B_OK Resetting successfully completed.
	\returns B_NO_MEMORY No memory left for correct operation.
*/
status_t
AVCodecDecoder::_ResetRawDecodedAudio()
{
	if (fDecodedData == NULL) {
		size_t maximumSizeOfDecodedData = fOutputFrameCount * fOutputFrameSize;
		fDecodedData
			= static_cast<uint8_t*>(malloc(maximumSizeOfDecodedData));
	}
	if (fDecodedData == NULL)
		return B_NO_MEMORY;

	fRawDecodedAudio->data[0] = fDecodedData;
	fRawDecodedAudio->linesize[0] = 0;
	fRawDecodedAudio->format = AV_SAMPLE_FMT_NONE;
	fRawDecodedAudio->pkt_dts = AV_NOPTS_VALUE;
	fRawDecodedAudio->nb_samples = 0;
	memset(fRawDecodedAudio->opaque, 0, sizeof(avformat_codec_context));

	return B_OK;
}


/*!	\brief Checks fDecodedDataBufferSize and fTempPacket for invalid values,
		reports them and assigns valid values.

	Note: This method is intended to be called before any code is executed that
	deals with moving, loading or decoding any audio frames.
*/
void
AVCodecDecoder::_CheckAndFixConditionsThatHintAtBrokenAudioCodeBelow()
{
	if (fDecodedDataBufferSize < 0) {
		fprintf(stderr, "Decoding read past the end of the decoded data "
			"buffer! %" B_PRId32 "\n", fDecodedDataBufferSize);
		fDecodedDataBufferSize = 0;
	}
	if (fTempPacket->size < 0) {
		fprintf(stderr, "Decoding read past the end of the temp packet! %d\n",
			fTempPacket->size);
		fTempPacket->size = 0;
	}
}


/*!	\brief Moves audio frames from fDecodedDataBuffer to fRawDecodedAudio (and
		thus to fDecodedData) and updates the start times of fRawDecodedAudio,
		fDecodedDataBuffer and fTempPacket accordingly.

	When moving audio frames to fRawDecodedAudio this method also makes sure
	that the following important fields of fRawDecodedAudio are populated and
	updated with correct values:
		- fRawDecodedAudio->data[0]: Points to first free byte of fDecodedData
		- fRawDecodedAudio->linesize[0]: Total size of frames in fDecodedData
		- fRawDecodedAudio->format: Format of first audio frame
		- fRawDecodedAudio->pkt_dts: Start time of first audio frame
		- fRawDecodedAudio->nb_samples: Number of audio frames
		- fRawDecodedAudio->opaque: Contains the following fields for the first
		  audio frame:
		      - channels: Channel count of first audio frame
		      - sample_rate: Frame rate of first audio frame

	This function assumes to be called only when the following assumptions
	hold true:
		1. There are decoded audio frames available in fDecodedDataBuffer
		   meaning that fDecodedDataBufferSize is greater than zero.
		2. There is space left in fRawDecodedAudio to move some audio frames
		   in. This means that fRawDecodedAudio has lesser audio frames than
		   the maximum allowed (specified by fOutputFrameCount).
		3. The audio frame rate is known so that we can calculate the time
		   range (covered by the moved audio frames) to update the start times
		   accordingly.
		4. The field fRawDecodedAudio->opaque points to a memory block
		   representing a structure of type avformat_codec_context.

	After this function returns the caller can safely make the following
	assumptions:
		1. The number of decoded audio frames in fDecodedDataBuffer is
		   decreased though it may still be greater then zero.
		2. The number of frames in fRawDecodedAudio has increased and all
		   important fields are updated (see listing above).
		3. Start times of fDecodedDataBuffer and fTempPacket were increased
		   with the time range covered by the moved audio frames.

	Note: This function raises an exception (by calling the debugger), when
	fDecodedDataBufferSize is not a multiple of fOutputFrameSize.
*/
void
AVCodecDecoder::_MoveAudioFramesToRawDecodedAudioAndUpdateStartTimes()
{
	assert(fDecodedDataBufferSize > 0);
	assert(fRawDecodedAudio->nb_samples < fOutputFrameCount);
	assert(fOutputFrameRate > 0);

	int32 outFrames = fOutputFrameCount - fRawDecodedAudio->nb_samples;
	int32 inFrames = fDecodedDataBufferSize;

	int32 frames = min_c(outFrames, inFrames);
	if (frames == 0)
		debugger("fDecodedDataBufferSize not multiple of frame size!");

	// Some decoders do not support format conversion on themselves, or use
	// "planar" audio (each channel separated instead of interleaved samples).
	// In that case, we use swresample to convert the data
	if (av_sample_fmt_is_planar(fCodecContext->sample_fmt)) {
#if 0
		const uint8_t* ptr[8];
		for (int i = 0; i < 8; i++) {
			if (fDecodedDataBuffer->data[i] == NULL)
				ptr[i] = NULL;
			else
				ptr[i] = fDecodedDataBuffer->data[i] + fDecodedDataBufferOffset;
		}

		// When there are more input frames than space in the output buffer,
		// we could feed everything to swr and it would buffer the extra data.
		// However, there is no easy way to flush that data without feeding more
		// input, and it makes our timestamp computations fail.
		// So, we feed only as much frames as we can get out, and handle the
		// buffering ourselves.
		// TODO Ideally, we should try to size our output buffer so that it can
		// always hold all the output (swr provides helper functions for this)
		inFrames = frames;
		frames = swr_convert(fResampleContext, fRawDecodedAudio->data,
			outFrames, ptr, inFrames);

		if (frames < 0)
			debugger("resampling failed");
#else
		// interleave planar audio with same format
		uintptr_t out = (uintptr_t)fRawDecodedAudio->data[0];
		int32 offset = fDecodedDataBufferOffset;
		for (int i = 0; i < frames; i++) {
			for (int j = 0; j < get_channel_count(fCodecContext); j++) {
				memcpy((void*)out, fDecodedDataBuffer->data[j]
					+ offset, fInputFrameSize);
				out += fInputFrameSize;
			}
			offset += fInputFrameSize;
		}
		outFrames = frames;
		inFrames = frames;
#endif
	} else {
		memcpy(fRawDecodedAudio->data[0], fDecodedDataBuffer->data[0]
				+ fDecodedDataBufferOffset, frames * fOutputFrameSize);
		outFrames = frames;
		inFrames = frames;
	}

	size_t remainingSize = inFrames * fInputFrameSize;
	size_t decodedSize = outFrames * fOutputFrameSize;
	fDecodedDataBufferSize -= inFrames;

	bool firstAudioFramesCopiedToRawDecodedAudio
		= fRawDecodedAudio->data[0] != fDecodedData;
	if (!firstAudioFramesCopiedToRawDecodedAudio) {
		fRawDecodedAudio->format = fDecodedDataBuffer->format;
		fRawDecodedAudio->pkt_dts = fDecodedDataBuffer->pkt_dts;

		avformat_codec_context* codecContext
			= static_cast<avformat_codec_context*>(fRawDecodedAudio->opaque);
		codecContext->channels = get_channel_count(fCodecContext);
		codecContext->sample_rate = fCodecContext->sample_rate;
	}

	fRawDecodedAudio->data[0] += decodedSize;
	fRawDecodedAudio->linesize[0] += decodedSize;
	fRawDecodedAudio->nb_samples += outFrames;

	fDecodedDataBufferOffset += remainingSize;

	// Update start times accordingly
	bigtime_t framesTimeInterval = static_cast<bigtime_t>(
		(1000000LL * frames) / fOutputFrameRate);
	fDecodedDataBuffer->pkt_dts += framesTimeInterval;
	// Start time of buffer is updated in case that it contains
	// more audio frames to move.
	fTempPacket->dts += framesTimeInterval;
	// Start time of fTempPacket is updated in case the fTempPacket
	// contains more audio frames to decode.
}


/*!	\brief Decodes next chunk of audio frames.

	This method handles all the details of loading the input buffer
	(fChunkBuffer) at the right time and of calling FFMPEG often engouh until
	some audio frames have been decoded.

	FFMPEG decides how much audio frames belong to a chunk. Because of that
	it is very likely that _DecodeNextAudioFrameChunk has to be called several
	times to decode enough audio frames to please the caller of
	BMediaDecoder::Decode().

	This function assumes to be called only when the following assumptions
	hold true:
		1. fDecodedDataBufferSize equals zero.

	After this function returns successfully the caller can safely make the
	following assumptions:
		1. fDecodedDataBufferSize is greater than zero.
		2. fDecodedDataBufferOffset is set to zero.
		3. fDecodedDataBuffer contains audio frames.


	\returns B_OK on successfully decoding one audio frame chunk.
	\returns B_LAST_BUFFER_ERROR No more audio frame chunks available. From
		this point on further calls will return this same error.
	\returns B_ERROR Decoding failed
*/
status_t
AVCodecDecoder::_DecodeNextAudioFrameChunk()
{
	assert(fDecodedDataBufferSize == 0);

	while (fDecodedDataBufferSize == 0) {
		status_t loadingChunkStatus
			= _LoadNextChunkIfNeededAndAssignStartTime();
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (loadingChunkStatus == B_LAST_BUFFER_ERROR)
			return _FlushOneAudioFrameFromDecoderBuffer();
// SPDX-SnippetEnd
		if (loadingChunkStatus != B_OK)
			return loadingChunkStatus;

		status_t decodingStatus
			= _DecodeSomeAudioFramesIntoEmptyDecodedDataBuffer();
		if (decodingStatus != B_OK) {
			// Assume the audio decoded until now is broken so replace it with
			// some silence.
			memset(fDecodedData, 0, fRawDecodedAudio->linesize[0]);

			if (!fAudioDecodeError) {
				// Report failure if not done already
				int32 chunkBufferOffset = fTempPacket->data - fChunkBuffer;
				printf("########### audio decode error, "
					"fTempPacket->size %d, fChunkBuffer data offset %" B_PRId32
					"\n", fTempPacket->size, chunkBufferOffset);
				fAudioDecodeError = true;
			}

			// Assume that next audio chunk can be decoded so keep decoding.
			continue;
		}

		fAudioDecodeError = false;
	}

	return B_OK;
}


/*!	\brief Tries to decode at least one audio frame and store it in the
		fDecodedDataBuffer.

	This function assumes to be called only when the following assumptions
	hold true:
		1. fDecodedDataBufferSize equals zero.
		2. fTempPacket->size is greater than zero.

	After this function returns successfully the caller can safely make the
	following assumptions:
		1. fDecodedDataBufferSize is greater than zero in the common case.
		   Also see "Note" below.
		2. fTempPacket was updated to exclude the data chunk that was consumed
		   by avcodec_send_packet().
		3. fDecodedDataBufferOffset is set to zero.

	When this function failed to decode at least one audio frame due to a
	decoding error the caller can safely make the following assumptions:
		1. fDecodedDataBufferSize equals zero.
		2. fTempPacket->size equals zero.

	Note: It is possible that there wasn't any audio frame decoded into
	fDecodedDataBuffer after calling this function. This is normal and can
	happen when there was either a decoding error or there is some decoding
	delay in FFMPEGs audio decoder. Another call to this method is totally
	safe and is even expected as long as the calling assumptions hold true.

	\returns B_OK Decoding successful. fDecodedDataBuffer contains decoded
		audio frames only when fDecodedDataBufferSize is greater than zero.
		fDecodedDataBuffer is empty, when avcodec_receive_frame() didn't return
		audio frames due to delayed decoding or incomplete audio frames.
	\returns B_ERROR Decoding failed thus fDecodedDataBuffer contains no audio
		frames.
*/
status_t
AVCodecDecoder::_DecodeSomeAudioFramesIntoEmptyDecodedDataBuffer()
{
	assert(fDecodedDataBufferSize == 0);

	av_frame_unref(fDecodedDataBuffer);
	fDecodedDataBufferOffset = 0;

	int error = avcodec_receive_frame(fCodecContext, fDecodedDataBuffer);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (error == AVERROR_EOF) {
		// There is a chunk after the end after all: BMediaBufferDecoder gives
		// them one by one.
		avcodec_flush_buffers(fCodecContext);
		error = AVERROR(EAGAIN);
	}
// SPDX-SnippetEnd

	if (error == AVERROR(EAGAIN)) {
		// We need to feed more data into the decoder
		avcodec_send_packet(fCodecContext, fTempPacket);

		// All the data is always consumed by avcodec_send_packet
		fTempPacket->size = 0;

		// Try again to see if we can get some decoded audio out now
		error = avcodec_receive_frame(fCodecContext, fDecodedDataBuffer);
	}

	fDecodedDataBufferSize = fDecodedDataBuffer->nb_samples;
	if (fDecodedDataBufferSize < 0)
		fDecodedDataBufferSize = 0;

	// Don't return an error for EAGAIN (just like we do above)
	// The caller will loop and feed the next chunk
	if (error == 0 || error == AVERROR(EAGAIN))
		return B_OK;
	else
		return B_ERROR;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	A codec that holds nothing back is not told that this is the end. It would
	then have to start anew when another chunk comes, and AAC and MP3 need what
	was before that chunk.
*/
bool
AVCodecDecoder::_HoldsFramesBack() const
{
	return (fCodecContext->active_thread_type & FF_THREAD_FRAME) != 0
		|| (fCodec->capabilities & AV_CODEC_CAP_DELAY) != 0;
}


/*!	Gives the next frame that the codec still holds after the last chunk of the
	track. With more than one thread it holds as many back as it has threads.
	A frame that cannot be decoded is passed over, as in the rest of the track.

	\returns false when there are no more.
*/
bool
AVCodecDecoder::_ReceiveHeldFrame(AVFrame* frame)
{
	if (_HoldsFramesBack())
		avcodec_send_packet(fCodecContext, NULL);

	int error;
	do {
		error = avcodec_receive_frame(fCodecContext, frame);
	} while (error != 0 && error != AVERROR_EOF && error != AVERROR(EAGAIN));
	return error == 0;
}


/*!	Gives the sound that the codec still holds after the last chunk. The samples
	are in fDecodedDataBuffer when this returns B_OK.
*/
status_t
AVCodecDecoder::_FlushOneAudioFrameFromDecoderBuffer()
{
	fDecodedDataBufferOffset = 0;
	do {
		av_frame_unref(fDecodedDataBuffer);
		if (!_ReceiveHeldFrame(fDecodedDataBuffer))
			return B_LAST_BUFFER_ERROR;
	} while (fDecodedDataBuffer->nb_samples <= 0);

	fDecodedDataBufferSize = fDecodedDataBuffer->nb_samples;
	if (fDecodedDataBuffer->pkt_dts == AV_NOPTS_VALUE)
		fDecodedDataBuffer->pkt_dts = fTempPacket->dts;
	return B_OK;
}
// SPDX-SnippetEnd


/*! \brief Updates relevant fields of the class member fHeader with the
		properties of the most recently decoded audio frame.

	The following fields of fHeader are updated:
		- fHeader.type
		- fHeader.file_pos
		- fHeader.orig_size
		- fHeader.start_time
		- fHeader.size_used
		- fHeader.u.raw_audio.frame_rate
		- fHeader.u.raw_audio.channel_count

	It is assumed that this function is called only	when the following asserts
	hold true:
		1. We actually got a new audio frame decoded by the audio decoder.
		2. fHeader wasn't updated for the new audio frame yet. You MUST call
		   this method only once per decoded audio frame.
		3. fRawDecodedAudio's fields relate to the first audio frame contained
		   in fDecodedData. Especially the following fields are of importance:
		       - fRawDecodedAudio->pkt_dts: Start time of first audio frame
		       - fRawDecodedAudio->opaque: Contains the following fields for
		         the first audio frame:
			         - channels: Channel count of first audio frame
			         - sample_rate: Frame rate of first audio frame
*/
void
AVCodecDecoder::_UpdateMediaHeaderForAudioFrame()
{
	fHeader.type = B_MEDIA_RAW_AUDIO;
	fHeader.file_pos = 0;
	fHeader.orig_size = 0;
	fHeader.start_time = fRawDecodedAudio->pkt_dts;
	fHeader.size_used = fRawDecodedAudio->linesize[0];

	avformat_codec_context* codecContext
		= static_cast<avformat_codec_context*>(fRawDecodedAudio->opaque);
	fHeader.u.raw_audio.channel_count = codecContext->channels;
	fHeader.u.raw_audio.frame_rate = codecContext->sample_rate;
}


/*! \brief Decodes next video frame.

    We decode exactly one video frame into fDecodedData. To achieve this goal,
    we might need to request several chunks of encoded data resulting in a
    variable execution time of this function.

    The length of the decoded video frame is stored in
    fDecodedDataSizeInBytes. If this variable is greater than zero, you can
    assert that there is a valid video frame available in fDecodedData.

    The decoded video frame in fDecodedData has color space conversion and
    deinterlacing already applied.

    To every decoded video frame there is a media_header populated in
    fHeader, containing the corresponding video frame properties.

	Normally every decoded video frame has a start_time field populated in the
	associated fHeader, that determines the presentation time of the frame.
	This relationship will only hold true, when each data chunk that is
	provided via GetNextChunk() contains data for exactly one encoded video
	frame (one complete frame) - not more and not less.

	We can decode data chunks that contain partial video frame data, too. In
	that case, you cannot trust the value of the start_time field in fHeader.
	We simply have no logic in place to establish a meaningful relationship
	between an incomplete frame and the start time it should be presented.
	Though this	might change in the future.

	We can decode data chunks that contain more than one video frame, too. In
	that case, you cannot trust the value of the start_time field in fHeader.
	We simply have no logic in place to track the start_time across multiple
	video frames. So a meaningful relationship between the 2nd, 3rd, ... frame
	and the start time it should be presented isn't established at the moment.
	Though this	might change in the future.

	On first call the member variable fSwsContext is initialized.

	\returns B_OK when we successfully decoded one video frame
	\returns B_LAST_BUFFER_ERROR when there are no more video frames available.
	\returns B_NO_MEMORY when we have no memory left for correct operation.
	\returns Other Errors
*/
status_t
AVCodecDecoder::_DecodeNextVideoFrame()
{
#if DO_PROFILING
	bigtime_t startTime = system_time();
#endif

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	status_t error = _ReceiveNextVideoFrame();
	if (error != B_OK)
		return error;
// SPDX-SnippetEnd

#if DO_PROFILING
	bigtime_t formatConversionStart = system_time();
#endif

	status_t handleStatus = _HandleNewVideoFrameAndUpdateSystemState();
	if (handleStatus != B_OK)
		return handleStatus;

#if DO_PROFILING
	bigtime_t doneTime = system_time();
	decodingTime += formatConversionStart - startTime;
	conversionTime += doneTime - formatConversionStart;
	profileCounter++;
	if (!(fFrame % 5)) {
		printf("[v] profile: d1 = %lld, d2 = %lld (%lld)\n",
			decodingTime / profileCounter, conversionTime / profileCounter,
			fFrame);
		decodingTime = 0;
		conversionTime = 0;
		profileCounter = 0;
	}
#endif
	return error;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Makes a context for the track in place of the last one. It is not open yet.
*/
status_t
AVCodecDecoder::_NewCodecContext()
{
	// close any previous instance
	if (fCodecContext != NULL) {
		fCodecContext->extradata = NULL;
		avcodec_free_context(&fCodecContext);
	}

	fCodecInitDone = false;
	fCodecContext = avcodec_alloc_context3(NULL);
	if (fCodecContext == NULL)
		return B_NO_MEMORY;

	// The AVFormatReader hands over pts/dts/duration in microseconds
	fCodecContext->pkt_timebase = av_make_q(1, 1000000);

	system_info info;
	get_system_info(&info);

	fCodecContext->err_recognition = AV_EF_CAREFUL;
	fCodecContext->error_concealment = 3;
	fCodecContext->thread_count = info.cpu_count;
	return B_OK;
}


/*!	Opens the video codec with what the container says about the video, which
	makes formats play that have it only there (e.g. WMV). The first picture
	sets it again.
*/
status_t
AVCodecDecoder::_OpenVideoCodec(const AVCodec* codec)
{
	_ApplyEssentialVideoContainerPropertiesToContext();

	// The picture gets the number of the packet that it was in.
	fCodecContext->flags |= AV_CODEC_FLAG_COPY_OPAQUE;

	if (avcodec_open2(fCodecContext, codec, NULL) < 0) {
		TRACE("avcodec_open() failed to init codec!\n");
		return B_ERROR;
	}
	fCodecInitDone = true;
	return B_OK;
}


/*!	Decodes until there is a picture in fRawDecodedPicture. */
status_t
AVCodecDecoder::_ReceiveNextVideoFrame()
{
	int error;
	while ((error = _ReceivePicture()) != 0) {
		status_t status = B_OK;
		if (error == AVERROR_EOF) {
			// as in _DecodeSomeAudioFramesIntoEmptyDecodedDataBuffer()
			status = _LoadNextChunkIfNeededAndAssignStartTime();
			if (status == B_OK)
				avcodec_flush_buffers(fCodecContext);
		} else if (error == AVERROR(EAGAIN))
			status = _SendNextVideoPacket();
		else if (fHardware)
			status = _HardwareFailed(error);
		// Otherwise a picture that cannot be decoded: it is passed over.
		if (status != B_OK)
			return status;
	}
	return B_OK;
}


/*!	Opens the codec on the graphics card. fHardware says whether it worked. The
	driver is asked at the first picture, because only then the size and the
	kind of video are known.
*/
void
AVCodecDecoder::_TryHardware()
{
	fHardware = false;
	fHardwareRefused = false;
	fHardwareFailedCheck = false;
	fHardwarePictures = 0;
	fHardwareErrors = 0;
	fHardwarePicturesSinceSeek = 0;

	HardwareVideo::GetSettings(fHardwareSettings);
	if (!fHardwareSettings.enabled)
		return;

	const AVCodec* codec = fCodec;
	if (!fHardwareSettings.testPretend) {
		codec = HardwareVideo::FindDecoder(fCodec->id, fHardwareSettings);
		if (codec == NULL)
			return;
		if (!fHardwareSettings.testAnyCodec && !HardwareVideo::HasEngine())
			return;
		if (fHardwareDevice == NULL)
			fHardwareDevice = HardwareVideo::GetDevice(fHardwareSettings);
		if (fHardwareDevice == NULL)
			return;
		if (fHardwarePicture == NULL)
			fHardwarePicture = av_frame_alloc();
		if (fHardwarePicture == NULL)
			return;
		fCodecContext->hw_device_ctx = av_buffer_ref(fHardwareDevice);
		if (fCodecContext->hw_device_ctx == NULL)
			return;
		fCodecContext->get_format = &_ChooseHardwareFormat;
		fCodecContext->opaque = this;
	}

	// More threads do not help the graphics card, and each one keeps pictures.
	fCodecContext->thread_count = 1;
	// Without this FFmpeg hides some errors of the graphics card.
	fCodecContext->err_recognition |= AV_EF_EXPLODE;

	if (_OpenVideoCodec(codec) == B_OK)
		fHardware = true;
	else if (_NewCodecContext() != B_OK)
		return;
}


/*!	Called by FFmpeg with the formats that it can give. The last one is always
	one of the processor. FFmpeg calls it again without Vulkan when the driver
	does not have the format or the size.

	The first time that a card is used for a format it has to decode a short
	film of R5 right.
*/
AVPixelFormat
AVCodecDecoder::_ChooseHardwareFormat(AVCodecContext* context,
	const AVPixelFormat* formats)
{
	AVCodecDecoder* self = static_cast<AVCodecDecoder*>(context->opaque);
	bool offered = false;
	AVPixelFormat ofProcessor = AV_PIX_FMT_NONE;
	for (int i = 0; formats[i] != AV_PIX_FMT_NONE; i++) {
		offered |= formats[i] == AV_PIX_FMT_VULKAN;
		ofProcessor = formats[i];
	}
	if (offered) {
		video_check_answer answer = VideoCheck::Ask(self->fHardwareDevice,
			context->codec_id, ofProcessor, self->fHardwareFault);
		if (answer == VIDEO_CHECK_GOOD || (answer == VIDEO_CHECK_NO_FILM
				&& self->fHardwareSettings.testAnyCodec)) {
			return AV_PIX_FMT_VULKAN;
		}
		self->fHardwareFailedCheck = answer == VIDEO_CHECK_FAILED;
	}
	self->fHardwareRefused = true;
	return AV_PIX_FMT_NONE;
}


/*!	The graphics card gave an error instead of a picture. Most of the time the
	processor goes on from here.
*/
status_t
AVCodecDecoder::_HardwareFailed(int error)
{
	if (error == AVERROR_INVALIDDATA && !fHardwareRefused
		&& fHardwarePicturesSinceSeek == 0
		&& ++fHardwareErrors <= kMaxErrorsBeforePicture) {
		return B_OK;
	}

	// A damaged file, or a kind of video that FFmpeg does not know, says nothing
	// about the next file. This is the error of FFmpeg's Vulkan calls.
	if (error == AVERROR_EXTERNAL && !fHardwareRefused
		&& !fHardwareSettings.testPretend
		&& fHardwareSettings.testFailPicture == 0) {
		HardwareVideo::SetBroken();
	}
	return _SwitchToProcessor(error);
}


/*!	Opens the codec on the processor. It gets the packets since the last key
	frame again, and the pictures that the program already has are left out.
*/
status_t
AVCodecDecoder::_SwitchToProcessor(int error)
{
	if (fHardwareFailedCheck) {
		syslog(LOG_INFO, "video: the graphics card fails R5's check, so the "
			"processor decodes (%s)\n", fHardwareFault.String());
	} else {
		syslog(LOG_INFO, "video: %s, the processor goes on after %" B_PRId32
			" pictures (%s, error %d)\n",
			fHardwareRefused ? "not a format of the graphics card"
				: "the graphics card failed",
			fHardwarePictures, fCodec->name, error);
	}

	fHardware = false;
	if (fReported)
		fNextReportTime = 0;
	av_frame_unref(fRawDecodedPicture);
	av_frame_free(&fHardwarePicture);

	status_t status = _NewCodecContext();
	if (status == B_OK)
		status = _OpenVideoCodec(fCodec);
	HardwareVideo::PutDevice(fHardwareDevice);

	// Without the packets since the key frame the last picture stays until the
	// next key frame.
	fNextHeldPacket = 0;
	fWaitForKeyFrame = fHeldPackets.empty();
	return status;
}


/*!	Gives the next picture that the program does not have yet in
	fRawDecodedPicture, in memory of the processor.

	\returns 0, AVERROR(EAGAIN) when the codec needs another packet,
		AVERROR_EOF after the last picture, or another error for a picture that
		could not be decoded.
*/
int
AVCodecDecoder::_ReceivePicture()
{
	while (true) {
		int error = avcodec_receive_frame(fCodecContext, fRawDecodedPicture);
		if (error != 0)
			return error;

		if (fHardware) {
			fHardwarePictures++;
			if (fHardwarePictures == fHardwareSettings.testFailPicture) {
				// nothing is wrong, but the program should not notice
				return AVERROR_EXTERNAL;
			}
			// The deinterlace filter works on the processor.
			if (fRawDecodedPicture->format == AV_PIX_FMT_VULKAN
				&& (!fKeepOnCard || HardwareVideo::NeedsCopy(fHardwareDevice)
					|| (fRawDecodedPicture->flags & AV_FRAME_FLAG_INTERLACED)
						!= 0
					|| !DecodedPicture::IsSupported(fRawDecodedPicture))) {
				error = _CopyFromHardware();
				if (error != 0)
					return error;
			}
			fHardwarePicturesSinceSeek++;
			if (fHardwarePictures == 1) {
				syslog(LOG_INFO, "video: the graphics card decodes this film "
					"(%s, %dx%d)\n", fCodec->name, fCodecContext->width,
					fCodecContext->height);
			}
		}

		if (_IsNewPicture((int64)(addr_t)fRawDecodedPicture->opaque)) {
			_ReportVideo();
			return 0;
		}
	}
}


/*!	Tells the media server now and then that this film is decoded, and by what.
	Other programs ask it with r5_media_get_video_decoders().
*/
void
AVCodecDecoder::_ReportVideo()
{
	bigtime_t now = system_time();
	if (fPicturesToReport > 0) {
		if (fPicturesToReport-- == kPicturesBeforeReport)
			fNextReportTime = now + kTimeBeforeReport;
		return;
	}
	if (now < fNextReportTime)
		return;
	fNextReportTime = now + kVideoDecoderReportInterval;
	_SendVideoReport(fCodecContext->width, fCodecContext->height);
}


/*!	Without a size the media server forgets this film. */
void
AVCodecDecoder::_SendVideoReport(int32 width, int32 height)
{
	port_id port = find_port(MEDIA_SERVER_PORT_NAME);
	if (port < 0)
		return;

	server_video_decoder_command report;
	memset(report.format, 0, sizeof(report.format));
	strlcpy(report.format, short_format_name(fCodec).String(),
		sizeof(report.format));
	report.decoder = fReportNumber;
	report.width = width;
	report.height = height;
	report.hardware = fHardware && !fHardwareSettings.testPretend;

	// The film does not wait for the server: a full port only costs a report.
	if (write_port_etc(port, SERVER_REPORT_VIDEO_DECODER, &report,
			sizeof(report), B_RELATIVE_TIMEOUT, 0) == B_OK) {
		fReported = true;
	}
}


int
AVCodecDecoder::_CopyFromHardware()
{
	// This waits for the graphics card.
	av_frame_unref(fHardwarePicture);
	int error = av_hwframe_transfer_data(fHardwarePicture, fRawDecodedPicture,
		0);
	if (error == 0)
		error = av_frame_copy_props(fHardwarePicture, fRawDecodedPicture);
	if (error == 0) {
		// FFmpeg cuts off only the right and the bottom on the graphics card.
		error = av_frame_apply_cropping(fHardwarePicture,
			AV_FRAME_CROP_UNALIGNED);
	}
	if (error != 0)
		return error == AVERROR_INVALIDDATA ? AVERROR_EXTERNAL : error;

	av_frame_unref(fRawDecodedPicture);
	av_frame_move_ref(fRawDecodedPicture, fHardwarePicture);
	return 0;
}


/*!	Gives the codec its next packet: one from before the switch to the
	processor, or the next chunk of the track. After the last one it asks for
	the pictures that the codec still holds.
*/
status_t
AVCodecDecoder::_SendNextVideoPacket()
{
	AVPacket* packet = fTempPacket;
	if (fNextHeldPacket < fHeldPackets.size())
		packet = fHeldPackets[fNextHeldPacket++].packet;
	else {
		status_t status = _LoadNextChunkIfNeededAndAssignStartTime();
		if (status == B_LAST_BUFFER_ERROR && _HoldsFramesBack())
			packet = NULL;
		else if (status != B_OK) {
			TRACE("[v] AVCodecDecoder::_SendNextVideoPacket(): error from "
				"GetNextChunk(): %s\n", strerror(status));
			return status;
		} else {
			if (fWaitForKeyFrame
				&& (fTempPacket->flags & AV_PKT_FLAG_KEY) == 0) {
				fTempPacket->size = 0;
				return B_OK;
			}
			fWaitForKeyFrame = false;
			fTempPacket->opaque = (void*)(addr_t)++fLastPacketNumber;
			if (fHardware)
				packet = _HoldPacket();
		}
	}

	int error = avcodec_send_packet(fCodecContext, packet);

	// Packet is consumed, clear it
	fTempPacket->data = NULL;
	fTempPacket->size = 0;

	if (fHardware && fHardwareRefused)
		return _SwitchToProcessor(error);
	if (error < 0 && error != AVERROR(EAGAIN) && error != AVERROR_EOF) {
		if (fHardware)
			return _HardwareFailed(error);
		TRACE("[v] AVCodecDecoder: ignoring error in decoding frame %" B_PRId64
			": %d\n", fFrame, error);
	}
	return B_OK;
}


/*!	Keeps fTempPacket for the processor.

	\returns the packet for the graphics card: the kept one, or fTempPacket when
		it is not kept.
*/
AVPacket*
AVCodecDecoder::_HoldPacket()
{
	const bool key = (fTempPacket->flags & AV_PKT_FLAG_KEY) != 0;
	if (fHeldSize + fTempPacket->size > kMaxHeldSize
		|| fHeldPackets.size() >= kMaxHeldPackets) {
		// Too much. When the card fails now, the video goes on at the next
		// key frame.
		_ForgetHeldPackets(fHeldPackets.size());
		fHoldPackets = false;
	}
	// Without the key frame the rest is of no use. The very first packet is
	// kept as it is, because not every file marks its key frames.
	if (key || fLastPacketNumber == 1)
		fHoldPackets = true;
	if (!fHoldPackets)
		return fTempPacket;

	AVPacket* packet = av_packet_alloc();
	if (packet == NULL || av_new_packet(packet, fTempPacket->size) < 0
		|| av_packet_copy_props(packet, fTempPacket) < 0) {
		av_packet_free(&packet);
		_ForgetHeldPackets(fHeldPackets.size());
		fHoldPackets = false;
		return fTempPacket;
	}
	memcpy(packet->data, fTempPacket->data, fTempPacket->size);

	held_packet held = {packet, fLastPacketNumber, key, false};
	fHeldPackets.push_back(held);
	fHeldSize += packet->size;
	fNextHeldPacket = fHeldPackets.size();
	return packet;
}


void
AVCodecDecoder::_ForgetHeldPackets(size_t count)
{
	for (size_t i = 0; i < count; i++) {
		held_packet& held = fHeldPackets.front();
		fHeldSize -= held.packet->size;
		av_packet_free(&held.packet);
		fHeldPackets.pop_front();
	}
	fNextHeldPacket -= min_c(fNextHeldPacket, count);
}


/*!	Finds the packet of a picture in the list.

	\returns false when the program already got this picture from the graphics
		card.
*/
bool
AVCodecDecoder::_IsNewPicture(int64 number)
{
	if (fHeldPackets.empty())
		return true;

	const int64 first = fHeldPackets.front().number;
	if (number >= first
		&& number < first + (int64)fHeldPackets.size()) {
		held_packet& held = fHeldPackets[number - first];
		if (held.shown)
			return false;
		held.shown = true;

		// All pictures before a key frame come out before it, so their
		// packets are not needed any more.
		if (held.key)
			_ForgetHeldPackets(number - first);
	} else if (!fHardware && number >= first) {
		// The processor is past the packets of the graphics card.
		_ForgetHeldPackets(fHeldPackets.size());
	}
	return true;
}
// SPDX-SnippetEnd


/*!	\brief Applies all essential video input properties to fCodecContext that were
		passed to AVCodecDecoder when Setup() was called.

	Note: This function must be called before the AVCodec is opened via
	avcodec_open2(). Otherwise the behaviour of FFMPEG's video decoding
	function avcodec_decode_video2() is undefined.

	Essential properties applied from fInputFormat.u.encoded_video.output:
		- display.line_width copied to fCodecContext->width
		- display.line_count copied to fCodecContext->height
		- pixel_width_aspect and pixel_height_aspect converted to
		  fCodecContext->sample_aspect_ratio
		- field_rate converted to fCodecContext->time_base and
		  fCodecContext->ticks_per_frame

	Other essential properties being applied:
		- fExtraData to fCodecContext->extradata
		- fExtraDataSize to fCodecContext->extradata_size
*/
void
AVCodecDecoder::_ApplyEssentialVideoContainerPropertiesToContext()
{
	media_raw_video_format containerProperties
		= fInputFormat.u.encoded_video.output;

	fCodecContext->width = containerProperties.display.line_width;
	fCodecContext->height = containerProperties.display.line_count;

	if (containerProperties.pixel_width_aspect > 0
		&& containerProperties.pixel_height_aspect > 0) {
		ConvertVideoAspectWidthAndHeightToAVCodecContext(
			containerProperties.pixel_width_aspect,
			containerProperties.pixel_height_aspect, *fCodecContext);
	}

	if (containerProperties.field_rate > 0.0) {
		ConvertVideoFrameRateToAVCodecContext(containerProperties.field_rate,
			*fCodecContext);
	}

	fCodecContext->extradata = reinterpret_cast<uint8_t*>(fExtraData);
	fCodecContext->extradata_size = fExtraDataSize;
}


/*! \brief Loads the next  chunk into fChunkBuffer and assigns it (including
		the start time) to fTempPacket but only if fTempPacket is empty.

	\returns B_OK
		1. meaning: Next chunk is loaded.
		2. meaning: No need to load and assign anything. Proceed as usual.
	\returns B_LAST_BUFFER_ERROR No more chunks available. fChunkBuffer	and
		fTempPacket are left untouched.
	\returns Other errors Caller should bail out because fChunkBuffer and
		fTempPacket are in unknown states. Normal operation cannot be
		guaranteed.
*/
status_t
AVCodecDecoder::_LoadNextChunkIfNeededAndAssignStartTime()
{
	if (fTempPacket->size > 0)
		return B_OK;

	const void* chunkBuffer = NULL;
	size_t chunkBufferSize = 0;
		// In the case that GetNextChunk() returns an error fChunkBufferSize
		// should be left untouched.
	media_header chunkMediaHeader;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// BMediaBufferDecoder leaves it as it is
	memset(&chunkMediaHeader, 0, sizeof(chunkMediaHeader));
// SPDX-SnippetEnd

	status_t getNextChunkStatus = GetNextChunk(&chunkBuffer, &chunkBufferSize,
		&chunkMediaHeader);
	if (getNextChunkStatus != B_OK)
		return getNextChunkStatus;

	status_t chunkBufferPaddingStatus
		= _CopyChunkToChunkBufferAndAddPadding(chunkBuffer, chunkBufferSize);
	if (chunkBufferPaddingStatus != B_OK)
		return chunkBufferPaddingStatus;

	fTempPacket->data = fChunkBuffer;
	fTempPacket->size = fChunkBufferSize;

	fTempPacket->dts = chunkMediaHeader.start_time;
		// Let FFMPEG handle the correct relationship between start_time and
		// decoded a/v frame. By doing so we are simply copying the way how it
		// is implemented in ffplay.c for video frames (for audio frames it
		// works, too, but isn't used by ffplay.c).
		// \see http://git.videolan.org/?p=ffmpeg.git;a=blob;f=ffplay.c;h=09623db374e5289ed20b7cc28c262c4375a8b2e4;hb=9153b33a742c4e2a85ff6230aea0e75f5a8b26c2#l1502

	if (chunkMediaHeader.user_data_type == AVPACKET_USER_DATA_TYPE) {
		avpacket_user_data* data = (avpacket_user_data*)&chunkMediaHeader.user_data;
		fTempPacket->pts = data->pts;
		fTempPacket->dts = data->dts;
		fTempPacket->stream_index = data->stream_index;
		fTempPacket->flags = data->flags;
		fTempPacket->duration = data->duration;
		fTempPacket->pos = data->pos;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
		if (!fIsAudio)
			fHDR.SetFileColors(*colors_of_packet(&chunkMediaHeader));
// SPDX-SnippetEnd
	}

#ifdef LOG_STREAM_TO_FILE
	BFile* logFile = fIsAudio ? &sAudioStreamLogFile : &sVideoStreamLogFile;
	if (sDumpedPackets < 100) {
		logFile->Write(chunkBuffer, fChunkBufferSize);
		printf("wrote %ld bytes\n", fChunkBufferSize);
		sDumpedPackets++;
	} else if (sDumpedPackets == 100)
		logFile->Unset();
#endif

	return B_OK;
}


/*! \brief Copies a chunk into fChunkBuffer and adds a "safety net" of
		additional memory as required by FFMPEG for input buffers to video
		decoders.

	This is needed so that some decoders can read safely a predefined number of
	bytes at a time for performance optimization purposes.

	The additional memory has a size of AV_INPUT_BUFFER_PADDING_SIZE as defined
	in avcodec.h.

	Ownership of fChunkBuffer memory is with the class so it needs to be freed
	at the right times (on destruction, on seeking).

	Also update fChunkBufferSize to reflect the size of the contained data
	(leaving out the padding).

	\param chunk The chunk to copy.
	\param chunkSize Size of the chunk in bytes

	\returns B_OK Padding was successful. You are responsible for releasing the
		allocated memory. fChunkBufferSize is set to chunkSize.
	\returns B_NO_MEMORY Padding failed.
		fChunkBuffer is set to NULL making it safe to call free() on it.
		fChunkBufferSize is set to 0 to reflect the size of fChunkBuffer.
*/
status_t
AVCodecDecoder::_CopyChunkToChunkBufferAndAddPadding(const void* chunk,
	size_t chunkSize)
{
	uint8_t* tmpBuffer = static_cast<uint8_t*>(realloc(fChunkBuffer,
		chunkSize + AV_INPUT_BUFFER_PADDING_SIZE));
	if (tmpBuffer == NULL) {
		free(fChunkBuffer);
		fChunkBuffer = NULL;
		fChunkBufferSize = 0;
		return B_NO_MEMORY;
	} else {
		fChunkBuffer = tmpBuffer;
	}

	memcpy(fChunkBuffer, chunk, chunkSize);
	memset(fChunkBuffer + chunkSize, 0, AV_INPUT_BUFFER_PADDING_SIZE);
		// Establish safety net, by zero'ing the padding area.

	fChunkBufferSize = chunkSize;

	return B_OK;
}


/*! \brief Executes all steps needed for a freshly decoded video frame.

	\see _UpdateMediaHeaderForVideoFrame() and
	\see _DeinterlaceAndColorConvertVideoFrame() for when you are allowed to
	call this method.

	\returns B_OK when video frame was handled successfully
	\returnb B_NO_MEMORY when no memory is left for correct operation.
*/
status_t
AVCodecDecoder::_HandleNewVideoFrameAndUpdateSystemState()
{
	_UpdateMediaHeaderForVideoFrame();
	status_t postProcessStatus = _DeinterlaceAndColorConvertVideoFrame();
	if (postProcessStatus != B_OK)
		return postProcessStatus;

#ifdef DEBUG
	dump_ffframe_video(fRawDecodedPicture, "ffpict");
#endif

	fFrame++;

	return B_OK;
}


/*! \brief Updates relevant fields of the class member fHeader with the
		properties of the most recently decoded video frame.

	It is assumed that this function is called only	when the following asserts
	hold true:
		1. We actually got a new picture decoded by the video decoder.
		2. fHeader wasn't updated for the new picture yet. You MUST call this
		   method only once per decoded video frame.
		3. This function MUST be called after
		   _DeinterlaceAndColorConvertVideoFrame() as it relys on an updated
		    fDecodedDataSizeInBytes.
		4. There will be at maximumn only one decoded video frame in our cache
		   at any single point in time. Otherwise you couldn't tell to which
		   cached decoded video frame the properties in fHeader relate to.
		5. AVCodecContext is still valid for this video frame (This is the case
		   when this function is called after avcodec_decode_video2() and
		   before the next call to avcodec_decode_video2().
*/
void
AVCodecDecoder::_UpdateMediaHeaderForVideoFrame()
{
	fHeader.type = B_MEDIA_RAW_VIDEO;
	fHeader.file_pos = 0;
	fHeader.orig_size = 0;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fHeader.start_time = fRawDecodedPicture->best_effort_timestamp;
	// In an MPEG-1 or MPEG-2 file, a packet with a few pictures has the time of
	// one of them. FFmpeg writes the wrong one when the sequence header of a
	// picture is still in the packet before. That picture and those after it
	// are too early then, up to the next packet. No picture comes before the
	// last one, so that shows it. A time that goes back further is from a film
	// that was put after another one.
	const bool isMPEG = fCodecContext->codec_id == AV_CODEC_ID_MPEG1VIDEO
		|| fCodecContext->codec_id == AV_CODEC_ID_MPEG2VIDEO;
	const bool goesBack = isMPEG && fHeader.start_time != AV_NOPTS_VALUE
		&& fLastPictureTime != AV_NOPTS_VALUE
		&& fHeader.start_time <= fLastPictureTime
		&& fHeader.start_time > fLastPictureTime - 1000000;
	// The last picture of an MPEG file often has no time of its own.
	if (fHeader.start_time == AV_NOPTS_VALUE || goesBack)
		fHeader.start_time = fNextPictureTime;
	fLastPictureTime = fHeader.start_time;

	// The slower one of the two rates is right, as in
	// _NegotiateVideoOutputFormat().
	double rate = fInputFormat.u.encoded_video.output.field_rate;
	const AVRational codecRate = fCodecContext->framerate;
	if (codecRate.num > 0 && codecRate.den > 0
		&& (rate <= 0 || av_q2d(codecRate) < rate)) {
		rate = av_q2d(codecRate);
	}
	fNextPictureTime = fHeader.start_time;
	if (rate > 0)
		fNextPictureTime += (bigtime_t)(1000000 / rate);

	// The program made its bitmap for the first picture. A later one of
	// another size is made to fit (#6307).
	if (fOutputWidth == 0) {
		fOutputWidth = fRawDecodedPicture->width;
		fOutputHeight = fRawDecodedPicture->height;
		fOutputAspect = display_aspect(fRawDecodedPicture);
		ConvertAVCodecContextToVideoAspectWidthAndHeight(*fCodecContext,
			fHeader.u.raw_video.pixel_width_aspect,
			fHeader.u.raw_video.pixel_height_aspect);
	}
	fHeader.size_used = av_image_get_buffer_size(
		colorspace_to_pixfmt(fOutputColorSpace), fOutputWidth, fOutputHeight,
		1);
	fHeader.u.raw_video.display_line_width = fOutputWidth;
	fHeader.u.raw_video.display_line_count = fOutputHeight;
	fHeader.u.raw_video.bytes_per_row
		= CalculateBytesPerRowWithColorSpaceAndVideoWidth(fOutputColorSpace,
			fOutputWidth);
	fHeader.u.raw_video.line_count = fOutputHeight;
// SPDX-SnippetEnd
	fHeader.u.raw_video.field_gamma = 1.0;
	fHeader.u.raw_video.field_sequence = fFrame;
	fHeader.u.raw_video.field_number = 0;
	fHeader.u.raw_video.pulldown_number = 0;
	fHeader.u.raw_video.first_active_line = 1;

	char timestamp[AV_TS_MAX_STRING_SIZE];
	av_ts_make_time_string(timestamp,
		fRawDecodedPicture->best_effort_timestamp, &fCodecContext->time_base);

	TRACE("[v] start_time=%s field_sequence=%" B_PRIu32 "\n",
		timestamp, fHeader.u.raw_video.field_sequence);
}


/*! \brief This function applies deinterlacing (only if needed) and color
	conversion to the video frame in fRawDecodedPicture.

	It is assumed that fRawDecodedPicture wasn't deinterlaced and color
	converted yet (otherwise this function behaves in unknown manners).

	This function MUST be called after _UpdateMediaHeaderForVideoFrame() as it
	relys on the fHeader.size_used and fHeader.u.raw_video.bytes_per_row fields
	for correct operation

	You should only call this function when you	got a new picture decoded by
	the video decoder.

	When this function finishes the postprocessed video frame will be available
	in fPostProcessedDecodedPicture and fDecodedData (fDecodedDataSizeInBytes
	will be set accordingly).

	\returns B_OK video frame successfully deinterlaced and color converted.
	\returns B_NO_MEMORY Not enough memory available for correct operation.
*/
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
AVCodecDecoder::_DeinterlaceAndColorConvertVideoFrame()
{
	fFinishedPicture = _Deinterlace();

	if (fDecodedData == NULL) {
		const size_t kOptimalAlignmentForColorConversion = 64;
		void* data;
		if (posix_memalign(&data, kOptimalAlignmentForColorConversion,
				fHeader.size_used + 63) != 0) {
			return B_NO_MEMORY;
		}
		fDecodedData = (uint8_t*)data;
	}

	// The whole buffer, or a part of it with black at two sides when the video
	// got another shape halfway.
	int width = fOutputWidth;
	int height = fOutputHeight;
	const double shape = display_aspect(fRawDecodedPicture) / fOutputAspect;
	if (shape > 1.01)
		height = max_c(1, (int)(height / shape));
	else if (shape < 0.99)
		width = max_c(1, (int)(width * shape));
	const uint32 bytesPerRow = fHeader.u.raw_video.bytes_per_row;
	uint8_t* target = fDecodedData;
	if (width != fOutputWidth || height != fOutputHeight) {
		memset(fDecodedData, 0, fHeader.size_used);
		target += (fOutputHeight - height) / 2 * bytesPerRow
			+ (fOutputWidth - width) / 2 * (bytesPerRow / fOutputWidth);
	}

	status_t status = _ConvertPicture(fFinishedPicture, target, bytesPerRow,
		width, height, colorspace_to_pixfmt(fOutputColorSpace));
	if (status != B_OK)
		return status;

	fDecodedDataSizeInBytes = fHeader.size_used;
	return B_OK;
}


/*!	fRawDecodedPicture, or what the deinterlace filter made of it. */
const AVFrame*
AVCodecDecoder::_Deinterlace()
{
	// deinterlace implemented using avfilter
	if ((fRawDecodedPicture->flags & AV_FRAME_FLAG_INTERLACED) != 0
		&& _ProcessFilterGraph(fRawDecodedPicture) == B_OK) {
		return fFilterFrame;
	}
	return fRawDecodedPicture;
}


status_t
AVCodecDecoder::_ConvertPicture(const AVFrame* picture, uint8_t* target,
	int bytesPerRow, int width, int height, AVPixelFormat format)
{
	if (fHDR.SetTo(fRawDecodedPicture)) {
		return _ConvertHDRPicture(picture, target, bytesPerRow, width, height,
			format);
	}

	// A new one when the size or the format of the picture is not the last one
	fSwsContext = sws_getCachedContext(fSwsContext, picture->width,
		picture->height, (AVPixelFormat)picture->format, width, height,
		format, SWS_FAST_BILINEAR, NULL, NULL, NULL);
	if (fSwsContext == NULL)
		return B_NOT_SUPPORTED;

	// For each picture: the context can be a new one, and the same colors as
	// before cost nothing.
	set_video_colors(fSwsContext, video_color_matrix(
			fRawDecodedPicture->colorspace, fRawDecodedPicture->width,
			fRawDecodedPicture->height),
		video_color_range(fRawDecodedPicture->color_range,
			(AVPixelFormat)fRawDecodedPicture->format));

	fPostProcessedDecodedPicture->data[0] = target;
	fPostProcessedDecodedPicture->linesize[0] = bytesPerRow;
	sws_scale(fSwsContext, picture->data, picture->linesize, 0,
		picture->height, fPostProcessedDecodedPicture->data,
		fPostProcessedDecodedPicture->linesize);
	return B_OK;
}


/*!	An HDR film for an ordinary screen. libswscale has no fast way for it. */
status_t
AVCodecDecoder::_ConvertHDRPicture(const AVFrame* picture, uint8_t* target,
	int bytesPerRow, int width, int height, AVPixelFormat format)
{
	if (width == picture->width && height == picture->height
		&& format == AV_PIX_FMT_BGR0) {
		return fHDR.Convert(picture, target, bytesPerRow);
	}

	// Another size or color space comes after it.
	AVFrame* converted = av_frame_alloc();
	if (converted == NULL)
		return B_NO_MEMORY;
	converted->format = AV_PIX_FMT_BGR0;
	converted->width = picture->width;
	converted->height = picture->height;
	status_t status = av_frame_get_buffer(converted, 0) == 0
		? fHDR.Convert(picture, converted->data[0], converted->linesize[0])
		: B_NO_MEMORY;
	if (status == B_OK) {
		fSwsContext = sws_getCachedContext(fSwsContext, converted->width,
			converted->height, AV_PIX_FMT_BGR0, width, height, format,
			SWS_FAST_BILINEAR, NULL, NULL, NULL);
		if (fSwsContext != NULL) {
			uint8_t* const targets[4] = {target};
			const int targetBytes[4] = {bytesPerRow};
			sws_scale(fSwsContext, converted->data, converted->linesize, 0,
				converted->height, targets, targetBytes);
		} else
			status = B_NOT_SUPPORTED;
	}
	av_frame_free(&converted);
	return status;
}
// SPDX-SnippetEnd


/*! \brief Init the deinterlace filter graph.

	\returns B_OK the filter graph could be built.
	\returns B_BAD_VALUE something was wrong with building the graph.
*/
status_t
AVCodecDecoder::_InitFilterGraph(enum AVPixelFormat pixfmt, int32 width,
	int32 height)
{
	if (fFilterGraph != NULL) {
		av_frame_free(&fFilterFrame);
		avfilter_graph_free(&fFilterGraph);
	}

	fFilterGraph = avfilter_graph_alloc();

	BString arguments;
	arguments.SetToFormat("buffer=video_size=%" B_PRId32 "x%" B_PRId32
		":pix_fmt=%d:time_base=1/1:pixel_aspect=0/1[in];[in]yadif[out];"
		"[out]buffersink", width, height,
		pixfmt);
	AVFilterInOut* inputs = NULL;
	AVFilterInOut* outputs = NULL;
	TRACE("[v] _InitFilterGraph(): %s\n", arguments.String());
	int ret = avfilter_graph_parse2(fFilterGraph, arguments.String(), &inputs,
		&outputs);
	if (ret < 0) {
		fprintf(stderr, "avfilter_graph_parse2() failed\n");
		return B_BAD_VALUE;
	}

	ret = avfilter_graph_config(fFilterGraph, NULL);
	if (ret < 0) {
		fprintf(stderr, "avfilter_graph_config() failed\n");
		return B_BAD_VALUE;
	}

	fBufferSourceContext = avfilter_graph_get_filter(fFilterGraph,
		"Parsed_buffer_0");
	fBufferSinkContext = avfilter_graph_get_filter(fFilterGraph,
		"Parsed_buffersink_2");
	if (fBufferSourceContext == NULL || fBufferSinkContext == NULL) {
		fprintf(stderr, "avfilter_graph_get_filter() failed\n");
		return B_BAD_VALUE;
	}
	fFilterFrame = av_frame_alloc();
	fLastWidth = width;
	fLastHeight = height;
	fLastPixfmt = pixfmt;

	return B_OK;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
/*!	Takes the lines of two moments in one picture apart. The result is in
	fFilterFrame until the next call.

	\returns B_OK the picture was deinterlaced.
	\returns B_BAD_DATA no picture came out, as for the first one: the filter
		looks at the next one, too.
	\returns Other errors
*/
status_t
AVCodecDecoder::_ProcessFilterGraph(const AVFrame* picture)
{
	const AVPixelFormat format = (AVPixelFormat)picture->format;
	if (fFilterGraph == NULL || picture->width != fLastWidth
		|| picture->height != fLastHeight || format != fLastPixfmt) {
		status_t status = _InitFilterGraph(format, picture->width,
			picture->height);
		if (status != B_OK)
			return status;
	}

	av_frame_unref(fFilterFrame);
	if (av_buffersrc_add_frame_flags(fBufferSourceContext, (AVFrame*)picture,
			AV_BUFFERSRC_FLAG_KEEP_REF) < 0) {
		return B_NO_MEMORY;
	}
	if (av_buffersink_get_frame(fBufferSinkContext, fFilterFrame) < 0)
		return B_BAD_DATA;
	return B_OK;
}
// SPDX-SnippetEnd
