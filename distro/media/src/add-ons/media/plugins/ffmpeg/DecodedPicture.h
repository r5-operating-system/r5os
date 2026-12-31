/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A picture of FFmpeg for BGraphicsKit::BVideoPicture, without a copy
 * (docs/design/VIDEO-DECODE.md, section 7).
 */
#ifndef DECODED_PICTURE_H
#define DECODED_PICTURE_H


#include "DecoderPicture.h"

extern "C" {
	#include "avcodec.h"
}


using BPrivate::media::decoder_picture;


class DecodedPicture {
public:
			// Whether the kit can draw this one as it is. Otherwise it has to
			// be converted to AV_PIX_FMT_BGR0, which it can.
	static	bool				IsSupported(const AVFrame* frame);

			// The format of the samples, also when they are on the graphics
			// card.
	static	AVPixelFormat		SampleFormat(const AVFrame* frame);

			// Takes a reference to the frame, which release() of the picture
			// gives back. "table" is the one of HDRPicture for an HDR film.
	static	status_t			Get(const AVFrame* frame, double firstAspect,
									decoder_picture& picture,
									AVBufferRef* table = NULL);
};


#endif	// DECODED_PICTURE_H
