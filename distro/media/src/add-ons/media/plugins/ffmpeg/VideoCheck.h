/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Whether the graphics card decodes a format right (docs/design/VIDEO-DECODE.md,
 * section 9, "One code for all chips"). Nobody can test every card, so the
 * first time a card is used for a format it decodes a very short film, of which
 * the checksum of each picture is known.
 */
#ifndef VIDEO_CHECK_H
#define VIDEO_CHECK_H


#include <String.h>

extern "C" {
	#include "avcodec.h"
	#include "hwcontext.h"
}


// The films are in VideoCheckFilms.h, which scripts/make-video-check.sh writes.
struct video_check_film {
	AVCodecID		codec;
	int				bits;
	const char*		extension;
		// of Vulkan, without which the card does not have the format; NULL for
		// a format that needs none
	int				width;
	int				height;
	const uint8*	header;
		// what the container would say (extradata), or NULL
	int				headerSize;
	const uint8*	packets;
		// one after the other
	const int32*	packetSizes;
	int32			packetCount;
	const uint8		(*checksums)[16];
		// MD5 of the samples of a picture, see VideoCheck::Checksum()
	int32			pictureCount;
};

enum video_check_answer {
	VIDEO_CHECK_GOOD,
	VIDEO_CHECK_FAILED,
	VIDEO_CHECK_NOT_OFFERED,
		// the driver does not have the format
	VIDEO_CHECK_NO_FILM
		// R5 has no film of this format, so nobody knows
};


class VideoCheck {
public:
			// The answer for the format that the processor would decode to
			// "pixels". It decodes the film only when this card, with this
			// driver and firmware, has no answer yet. _fault says what went
			// wrong with VIDEO_CHECK_FAILED.
	static	video_check_answer	Ask(AVBufferRef* device, AVCodecID codec,
									AVPixelFormat pixels, BString& _fault);

			// The samples of all planes from the first line, Y, U and V, 10
			// bits as two bytes, the low one first. The way a picture is kept
			// in memory makes no difference. False without memory.
	static	bool				Checksum(const AVFrame* picture,
									uint8 _sum[16]);

private:
	static	const video_check_film* sFilms;
	static	int32				sFilmCount;
		// the test has others
};


#endif	// VIDEO_CHECK_H
