/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "HDRPicture.h"

#include <string.h>

#include <OS.h>

#include "DecodedPicture.h"
#include "VideoColors.h"

extern "C" {
	#include "csp.h"
	#include "imgutils.h"
	#include "mastering_display_metadata.h"
	#include "pixdesc.h"
}


// A picture is cut in parts of at least this many pixels, for one thread each.
static const int kPixelsForThread = 200000;
static const int kMaxThreads = 8;


struct HDRPicture::job {
	const int16*	table;
	hdr_planes		planes;
	int				width;
	int				first;
	int				end;
	uint8*			target;
	int				bytesPerRow;
};


/*!	A number for each table, that no other one of this computer had. */
static int64
new_table_number()
{
	static int64 sLast = 0;
	while (true) {
		const int64 last = atomic_get64(&sLast);
		const int64 number = max_c((int64)system_time(), last + 1);
		if (atomic_test_and_set64(&sLast, number, last) == last)
			return number;
	}
}


HDRPicture::HDRPicture()
	:
	fTable(NULL),
	fScaler(NULL),
	fPlanes(NULL)
{
	Unset();
}


HDRPicture::~HDRPicture()
{
	Unset();
}


void
HDRPicture::Unset()
{
	fFileColors = packet_colors();
	fMatrix = AVCOL_SPC_UNSPECIFIED;
	fRange = AVCOL_RANGE_UNSPECIFIED;
	fScreenPeak = 0;
	fBrightestPixel = 0;
	fSource = hdr_source();
	fTableSource = hdr_source();
	av_buffer_unref(&fTable);
	sws_freeContext(fScaler);
	fScaler = NULL;
	av_frame_free(&fPlanes);
}


bool
HDRPicture::SetTo(const AVFrame* decoded)
{
	AVColorTransferCharacteristic transfer = decoded->color_trc;
	if (transfer == AVCOL_TRC_UNSPECIFIED && fFileColors.transfer != 0) {
		transfer = (AVColorTransferCharacteristic)(fFileColors.transfer - 1);
	}
	if (transfer != AVCOL_TRC_SMPTE2084 && transfer != AVCOL_TRC_ARIB_STD_B67)
		return false;

	fMatrix = decoded->colorspace;
	if (fMatrix == AVCOL_SPC_UNSPECIFIED && fFileColors.matrix != 0)
		fMatrix = (AVColorSpace)(fFileColors.matrix - 1);
	switch (fMatrix) {
		case AVCOL_SPC_BT709:
		case AVCOL_SPC_BT2020_NCL:
		case AVCOL_SPC_BT2020_CL:
			break;
		case AVCOL_SPC_RGB:
		case AVCOL_SPC_UNSPECIFIED:
		case AVCOL_SPC_RESERVED:
			fMatrix = AVCOL_SPC_BT2020_NCL;
			break;
		default:
			// Such as ICtCp: the numbers are no Y, Cb and Cr.
			return false;
	}

	fRange = decoded->color_range;
	if (fRange == AVCOL_RANGE_UNSPECIFIED && fFileColors.range != 0)
		fRange = (AVColorRange)(fFileColors.range - 1);

	AVColorPrimaries primaries = decoded->color_primaries;
	if (primaries == AVCOL_PRI_UNSPECIFIED && fFileColors.primaries != 0)
		primaries = (AVColorPrimaries)(fFileColors.primaries - 1);
	const AVColorPrimariesDesc* colors
		= av_csp_primaries_desc_from_id(primaries);
	if (colors == NULL)
		colors = av_csp_primaries_desc_from_id(AVCOL_PRI_BT2020);
	const AVCIExy* const places[4] = {&colors->prim.r, &colors->prim.g,
		&colors->prim.b, &colors->wp};
	for (int i = 0; i < 4; i++) {
		fSource.primaries[i][0] = av_q2d(places[i]->x);
		fSource.primaries[i][1] = av_q2d(places[i]->y);
	}

	// Not every picture has to say it. What was said last is still right.
	const AVFrameSideData* data = av_frame_get_side_data(decoded,
		AV_FRAME_DATA_MASTERING_DISPLAY_METADATA);
	if (data != NULL) {
		const AVMasteringDisplayMetadata* screen
			= (const AVMasteringDisplayMetadata*)data->data;
		if (screen->has_luminance && screen->max_luminance.den != 0)
			fScreenPeak = av_q2d(screen->max_luminance);
	} else if (fScreenPeak == 0)
		fScreenPeak = fFileColors.screen_peak;
	data = av_frame_get_side_data(decoded,
		AV_FRAME_DATA_CONTENT_LIGHT_LEVEL);
	if (data != NULL)
		fBrightestPixel = ((const AVContentLightMetadata*)data->data)->MaxCLL;
	else if (fBrightestPixel == 0)
		fBrightestPixel = fFileColors.brightest_pixel;

	fSource.hlg = transfer == AVCOL_TRC_ARIB_STD_B67;
	fSource.peak = fSource.hlg ? 0 : hdr_peak(fScreenPeak, fBrightestPixel);
	return true;
}


AVBufferRef*
HDRPicture::Table(AVPixelFormat format)
{
	const int depth = av_pix_fmt_desc_get(format)->comp[0].depth;
	const bool full = video_color_range(fRange, format) == AVCOL_RANGE_JPEG;

	// In numbers of 8 bits, as set_matrix() of DecodedPicture.cpp has them.
	const int* table = sws_getCoefficients(fMatrix);
	const double scale = full ? 255.0 * (1 << depth) / ((1 << depth) - 1)
		: 256;
	const double middle = scale / 2;
	const double luma = full ? 1 : 255.0 / 219;
	const double black = full ? 0 : 16;
	const double color = (full ? 224.0 / 255 : 1) / 65536;
	const double colors[3][2] = {
		{0, table[0] * color},
		{-table[2] * color, -table[3] * color},
		{table[1] * color, 0}
	};
	hdr_source source = fSource;
	for (int i = 0; i < 3; i++) {
		float* row = source.toColors[i];
		row[0] = luma * scale / 255;
		row[1] = colors[i][0] * scale / 255;
		row[2] = colors[i][1] * scale / 255;
		row[3] = -(luma * black + (colors[i][0] + colors[i][1]) * middle)
			/ 255;
	}

	if (fTable != NULL && source.hlg == fTableSource.hlg
		&& source.peak == fTableSource.peak
		&& memcmp(source.toColors, fTableSource.toColors,
			sizeof(source.toColors)) == 0
		&& memcmp(source.primaries, fTableSource.primaries,
			sizeof(source.primaries)) == 0) {
		return fTable;
	}

	// Pictures of before can still use the last one.
	av_buffer_unref(&fTable);
	fTable = av_buffer_alloc(sizeof(hdr_table));
	if (fTable == NULL)
		return NULL;
	hdr_table* made = (hdr_table*)fTable->data;
	made->number = new_table_number();
	hdr_make_table(source, made->places);
	fTableSource = source;
	return fTable;
}


/*static*/ status_t
HDRPicture::_ConvertRows(void* data)
{
	const job* work = (const job*)data;
	hdr_convert(work->table, work->planes, work->width, work->first,
		work->end, work->target, work->bytesPerRow);
	return B_OK;
}


/*!	The picture is one that DecodedPicture::IsSupported(). */
status_t
HDRPicture::_ConvertPlanes(const AVFrame* picture, uint8* target,
	int bytesPerRow)
{
	const AVPixelFormat format = (AVPixelFormat)picture->format;
	const AVBufferRef* table = Table(format);
	if (table == NULL)
		return B_NO_MEMORY;

	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	job whole = {};
	whole.table = ((const hdr_table*)table->data)->places;
	whole.width = picture->width;
	whole.target = target;
	whole.bytesPerRow = bytesPerRow;
	hdr_planes& planes = whole.planes;
	planes.depth = info->comp[0].depth;
	planes.shift = info->comp[0].shift;
	planes.chromaStep = 1;
	const int count = info->nb_components >= 3 ? 3 : 1;
	for (int i = 0; i < count; i++) {
		const AVComponentDescriptor& part = info->comp[i];
		planes.data[i] = picture->data[part.plane] + part.offset;
		planes.bytesPerRow[i] = picture->linesize[part.plane];
		if (i > 0)
			planes.chromaStep = part.step / (planes.depth > 8 ? 2 : 1);
	}
	planes.chromaShiftX = info->log2_chroma_w;
	planes.chromaShiftY = info->log2_chroma_h;

	system_info system;
	get_system_info(&system);
	const int64 pixels = (int64)picture->width * picture->height;
	const int parts = max_c(1, (int)min_c(pixels / kPixelsForThread,
		min_c((int64)system.cpu_count, (int64)kMaxThreads)));
	job jobs[kMaxThreads];
	thread_id threads[kMaxThreads];
	for (int i = 0; i < parts; i++) {
		jobs[i] = whole;
		jobs[i].first = (int64)picture->height * i / parts;
		jobs[i].end = (int64)picture->height * (i + 1) / parts;
		threads[i] = -1;
		// The last part is for this thread.
		if (i < parts - 1) {
			threads[i] = spawn_thread(&_ConvertRows, "HDR colors",
				B_NORMAL_PRIORITY, &jobs[i]);
		}
		if (threads[i] < 0 || resume_thread(threads[i]) != B_OK) {
			if (threads[i] >= 0)
				kill_thread(threads[i]);
			threads[i] = -1;
			_ConvertRows(&jobs[i]);
		}
	}
	for (int i = 0; i < parts; i++) {
		status_t result;
		if (threads[i] >= 0)
			wait_for_thread(threads[i], &result);
	}
	return B_OK;
}


status_t
HDRPicture::Convert(const AVFrame* picture, uint8* target, int bytesPerRow)
{
	if (DecodedPicture::IsSupported(picture))
		return _ConvertPlanes(picture, target, bytesPerRow);

	// A rare format, such as one with red, green and blue: first to one that
	// the table knows.
	const AVPixelFormat format = AV_PIX_FMT_YUV444P10;
	if (fPlanes == NULL || fPlanes->width != picture->width
		|| fPlanes->height != picture->height) {
		av_frame_free(&fPlanes);
		fPlanes = av_frame_alloc();
		if (fPlanes == NULL)
			return B_NO_MEMORY;
		fPlanes->format = format;
		fPlanes->width = picture->width;
		fPlanes->height = picture->height;
		if (av_frame_get_buffer(fPlanes, 0) != 0) {
			av_frame_free(&fPlanes);
			return B_NO_MEMORY;
		}
	}
	const AVPixelFormat from = (AVPixelFormat)picture->format;
	fScaler = sws_getCachedContext(fScaler, picture->width, picture->height,
		from, picture->width, picture->height, format,
		SWS_POINT | SWS_ACCURATE_RND, NULL, NULL, NULL);
	if (fScaler == NULL)
		return B_NOT_SUPPORTED;
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(from);
	set_video_colors(fScaler, fMatrix,
		(info->flags & AV_PIX_FMT_FLAG_RGB) != 0 ? AVCOL_RANGE_JPEG
			: video_color_range(fRange, from));
	sws_scale(fScaler, picture->data, picture->linesize, 0, picture->height,
		fPlanes->data, fPlanes->linesize);

	// It has the limited range now.
	const AVColorRange range = fRange;
	fRange = AVCOL_RANGE_MPEG;
	const status_t status = _ConvertPlanes(fPlanes, target, bytesPerRow);
	fRange = range;
	return status;
}
