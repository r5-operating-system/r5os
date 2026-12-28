/*
 * Copyright 2026, R5 Operating System Contributors.
 * Distributed under the terms of the MIT License.
 *
 * SPDX-License-Identifier: MIT
 */
#ifndef VIDEO_COLORS_H
#define VIDEO_COLORS_H


extern "C" {
#include "libavcodec/avcodec.h"
#include "libavutil/pixdesc.h"
#include "libswscale/swscale.h"
}


/*!	The matrix between YCbCr and RGB of a video. Many files do not name it.
	SD video is BT.601, and what is larger than PAL and NTSC is BT.709 (#6312).
*/
static inline AVColorSpace
video_color_matrix(AVColorSpace matrix, int width, int height)
{
	if (matrix != AVCOL_SPC_UNSPECIFIED && matrix != AVCOL_SPC_RESERVED)
		return matrix;
	return width >= 1280 || height > 576 ? AVCOL_SPC_BT709
		: AVCOL_SPC_SMPTE170M;
}


/*!	The range of a video that does not name it: the full one only for the
	pixel formats that mean that, as in libswscale, and else the limited one.
*/
static inline AVColorRange
video_color_range(AVColorRange range, AVPixelFormat format)
{
	if (range != AVCOL_RANGE_UNSPECIFIED)
		return range;
	switch (format) {
		case AV_PIX_FMT_YUVJ411P:
		case AV_PIX_FMT_YUVJ420P:
		case AV_PIX_FMT_YUVJ422P:
		case AV_PIX_FMT_YUVJ440P:
		case AV_PIX_FMT_YUVJ444P:
			return AVCOL_RANGE_JPEG;
		default:
		{
			// grey, with or without alpha
			const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
			return info != NULL && info->nb_components <= 2
				? AVCOL_RANGE_JPEG : AVCOL_RANGE_MPEG;
		}
	}
}


/*!	Tells libswscale the matrix, and the range of the source when it is known.
	Without this it takes every video for BT.601. The range that belongs to a
	pixel format stays.
*/
static inline void
set_video_colors(SwsContext* context, AVColorSpace matrix, AVColorRange range)
{
	int* sourceTable;
	int* targetTable;
	int sourceRange;
	int targetRange;
	int brightness;
	int contrast;
	int saturation;
	if (sws_getColorspaceDetails(context, &sourceTable, &sourceRange,
			&targetTable, &targetRange, &brightness, &contrast,
			&saturation) < 0) {
		return;
	}

	if (range != AVCOL_RANGE_UNSPECIFIED)
		sourceRange = range == AVCOL_RANGE_JPEG;

	// AVColorSpace and the numbers of libswscale are the same.
	const int* table = sws_getCoefficients(matrix);
	sws_setColorspaceDetails(context, table, sourceRange, table, targetRange,
		brightness, contrast, saturation);
}


#endif	// VIDEO_COLORS_H
