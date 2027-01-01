/*
 * Copyright (C) 2001 Carlos Hasan.
 * Copyright (C) 2001 François Revol.
 * Copyright (C) 2001 Axel Dörfler.
 * Copyright (C) 2004 Marcus Overhagen.
 * Copyright (C) 2009 Stephan Aßmus <superstippi@gmx.de>.
 * Copyright (C) 2015 Adrien Destugues <pulkomandy@pulkomandy.tk>.
 *
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef AVCODEC_DECODER_H
#define AVCODEC_DECODER_H

//! libavcodec based decoder for Haiku


#include <MediaFormats.h>


extern "C" {
	#include "avcodec.h"
	#include "avfilter.h"
	#include "buffersink.h"
	#include "buffersrc.h"
	#include "imgutils.h"
	#include "swresample.h"
	#include "swscale.h"
	#include "timestamp.h"
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <deque>
// SPDX-SnippetEnd

#include "DecoderPlugin.h"
#include "ReaderPlugin.h"

#include "CodecTable.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include "DecoderPicture.h"
// SPDX-SnippetEnd
#include "gfx_util.h"
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <String.h>

#include "HDRPicture.h"
#include "HardwareVideo.h"
// SPDX-SnippetEnd


class AVCodecDecoder : public Decoder {
public:
						AVCodecDecoder();

	virtual				~AVCodecDecoder();

	virtual	void		GetCodecInfo(media_codec_info* mci);

	virtual	status_t	Setup(media_format* ioEncodedFormat,
							const void* infoBuffer, size_t infoSize);

	virtual	status_t	NegotiateOutputFormat(media_format* inOutFormat);

	virtual	status_t	Decode(void* outBuffer, int64* outFrameCount,
							media_header* mediaHeader,
							media_decode_info* info);

	virtual	status_t	SeekedTo(int64 trame, bigtime_t time);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	virtual	status_t	Perform(perform_code code, void* data);
// SPDX-SnippetEnd


private:
			void		_ResetTempPacket();

			status_t	_NegotiateAudioOutputFormat(media_format* inOutFormat);

			status_t	_NegotiateVideoOutputFormat(media_format* inOutFormat);

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			void		_RepeatOutputFormat(media_format* inOutFormat);
			bool		_HoldsFramesBack() const;
			bool		_ReceiveHeldFrame(AVFrame* frame);
			status_t	_FlushOneAudioFrameFromDecoderBuffer();

			// the graphics card, and the way back to the processor
			status_t	_NewCodecContext();
			status_t	_OpenVideoCodec(const AVCodec* codec);
			void		_TryHardware();
	static	AVPixelFormat _ChooseHardwareFormat(AVCodecContext* context,
							const AVPixelFormat* formats);
			status_t	_HardwareFailed(int error);
			status_t	_SwitchToProcessor(int error);
			int			_ReceivePicture();
			int			_CopyFromHardware();
			void		_ReportVideo();
			void		_SendVideoReport(int32 width, int32 height);
			status_t	_SendNextVideoPacket();
			AVPacket*	_HoldPacket();
			void		_ForgetHeldPackets(size_t count);
			bool		_IsNewPicture(int64 number);

			// pictures for BGraphicsKit::BVideoPicture
			status_t	_ReceiveNextVideoFrame();
			const AVFrame* _Deinterlace();
			status_t	_ConvertPicture(const AVFrame* picture,
							uint8_t* target, int bytesPerRow, int width,
							int height, AVPixelFormat format);
			status_t	_ConvertHDRPicture(const AVFrame* picture,
							uint8_t* target, int bytesPerRow, int width,
							int height, AVPixelFormat format);
			status_t	_ReadPicture(decoder_picture_request* request);
// SPDX-SnippetEnd

			status_t	_DecodeAudio(void* outBuffer, int64* outFrameCount,
							media_header* mediaHeader,
							media_decode_info* info);

			status_t	_DecodeVideo(void* outBuffer, int64* outFrameCount,
							media_header* mediaHeader,
							media_decode_info* info);

			status_t	_DecodeNextAudioFrame();
			void		_ApplyEssentialAudioContainerPropertiesToContext();
			status_t	_ResetRawDecodedAudio();
			void		_CheckAndFixConditionsThatHintAtBrokenAudioCodeBelow();
			void		_MoveAudioFramesToRawDecodedAudioAndUpdateStartTimes();
			status_t	_DecodeNextAudioFrameChunk();
			status_t	_DecodeSomeAudioFramesIntoEmptyDecodedDataBuffer();
			void		_UpdateMediaHeaderForAudioFrame();

			status_t	_DecodeNextVideoFrame();
			void		_ApplyEssentialVideoContainerPropertiesToContext();
			status_t	_LoadNextChunkIfNeededAndAssignStartTime();
			status_t	_CopyChunkToChunkBufferAndAddPadding(const void* chunk,
							size_t chunkSize);
			status_t	_HandleNewVideoFrameAndUpdateSystemState();
			void		_UpdateMediaHeaderForVideoFrame();
			status_t	_DeinterlaceAndColorConvertVideoFrame();

			// video deinterlace filter graph
			status_t	_InitFilterGraph(enum AVPixelFormat pixfmt,
							int32 width, int32 height);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			status_t	_ProcessFilterGraph(const AVFrame* picture);
// SPDX-SnippetEnd

			media_header		fHeader;
									// Contains the properties of the current
									// decoded audio / video frame

			media_format		fInputFormat;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			media_format		fOutputFormat;
									// what the program was told
			int32				fOutputWidth;
			int32				fOutputHeight;
			double				fOutputAspect;
									// of the first picture; the others are
									// made to fit
			bigtime_t			fNextPictureTime;
									// for a picture without a time of its own
			bigtime_t			fLastPictureTime;
// SPDX-SnippetEnd

			int64				fFrame;
			bool				fIsAudio;

			// FFmpeg related members
			const AVCodec*		fCodec;
			AVCodecContext*		fCodecContext;
			SwrContext*			fResampleContext;
			uint8_t*			fDecodedData;
			size_t				fDecodedDataSizeInBytes;
			AVFrame*			fPostProcessedDecodedPicture;
			AVFrame*			fRawDecodedPicture;
			AVFrame*			fRawDecodedAudio;

			bool 				fCodecInitDone;

			SwsContext*			fSwsContext;

			char*				fExtraData;
			int					fExtraDataSize;
			int					fBlockAlign;

			color_space			fOutputColorSpace;
			int32				fOutputFrameCount;
			float				fOutputFrameRate;
									// only for audio streams
			int					fOutputFrameSize;
									// sample size * channel count
			int					fInputFrameSize;
									// sample size * channel count
									// or just sample size for planar formats

			uint8_t*			fChunkBuffer;
			size_t				fChunkBufferSize;
			bool				fAudioDecodeError;

			AVFrame*			fDecodedDataBuffer;
			int32				fDecodedDataBufferOffset;
			int32				fDecodedDataBufferSize;

			AVPacket*			fTempPacket;

			// video deinterlace feature
			AVFilterContext*	fBufferSinkContext;
			AVFilterContext*	fBufferSourceContext;
			AVFilterGraph*		fFilterGraph;
			AVFrame*			fFilterFrame;
			int32				fLastWidth;
			int32				fLastHeight;
			enum AVPixelFormat	fLastPixfmt;

// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// A chunk that the graphics card got, for the processor when the
			// card fails. "number" also comes back with the picture.
			struct held_packet {
				AVPacket*	packet;
				int64		number;
				bool		key;
				bool		shown;
			};

			HDRPicture			fHDR;

			hardware_video_settings	fHardwareSettings;
			AVBufferRef*		fHardwareDevice;
			AVFrame*			fHardwarePicture;
			bool				fHardware;
									// fCodecContext is on the graphics card
			bool				fKeepOnCard;
									// the program can use a picture of the
									// graphics card as it is
			const AVFrame*		fFinishedPicture;
									// the last one, before its conversion
			bool				fHardwareRefused;
									// it cannot do this kind of video
			bool				fHardwareFailedCheck;
									// that is why, see VideoCheck
			BString				fHardwareFault;
			int32				fHardwarePictures;
			int32				fHardwareErrors;
									// since the start or the last seek
			int32				fHardwarePicturesSinceSeek;

			// what the media server tells other programs about this film
			int32				fReportNumber;
			int32				fPicturesToReport;
									// before the first report
			bigtime_t			fNextReportTime;
			bool				fReported;

			std::deque<held_packet>	fHeldPackets;
			size_t				fHeldSize;
			size_t				fNextHeldPacket;
									// the next one to send; all of them were
									// sent when it is the size of the list
			bool				fHoldPackets;
			bool				fWaitForKeyFrame;
			int64				fLastPacketNumber;
// SPDX-SnippetEnd
};

#endif // AVCODEC_DECODER_H
