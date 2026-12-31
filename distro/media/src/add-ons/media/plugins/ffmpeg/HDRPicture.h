/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Pictures of an HDR film for an ordinary screen (docs/FFMPEG.md, "HDR films").
 * The decoder asks this for each picture whether it is one.
 */
#ifndef HDR_PICTURE_H
#define HDR_PICTURE_H


#include "HDRColors.h"
#include "PacketColors.h"

extern "C" {
	#include "avcodec.h"
	#include "swscale.h"
}


class HDRPicture {
public:
								HDRPicture();
								~HDRPicture();

			// For another film.
			void				Unset();

			// What the file says, for what the video does not say.
			void				SetFileColors(const packet_colors& colors)
									{ fFileColors = colors; }

			// Looks at a picture as it came out of the decoder. The other
			// calls are for what is made of this one.
			// \returns whether it is an HDR one, with PQ or HLG.
			bool				SetTo(const AVFrame* decoded);

			// The table for the samples of this format, with its number in
			// AVBufferRef::data (hdr_table), or NULL without memory.
			AVBufferRef*		Table(AVPixelFormat format);

			// To B_RGB32, in the size of the picture.
			status_t			Convert(const AVFrame* picture,
									uint8* target, int bytesPerRow);

private:
			struct job;

	static	status_t			_ConvertRows(void* data);
			status_t			_ConvertPlanes(const AVFrame* picture,
									uint8* target, int bytesPerRow);

			packet_colors		fFileColors;
			AVColorSpace		fMatrix;
			AVColorRange		fRange;
			float				fScreenPeak;
			float				fBrightestPixel;
			hdr_source			fSource;
									// without toColors

			AVBufferRef*		fTable;
			hdr_source			fTableSource;
			SwsContext*			fScaler;
			AVFrame*			fPlanes;
};


struct hdr_table {
	int64	number;
		// each table has another one, also when the add-on is loaded again
	int16	places[kHDRTableCount];
};


#endif	// HDR_PICTURE_H
