/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DecodedPicture.h"

#include <string.h>

#include "HDRPicture.h"
#include "VideoColors.h"

extern "C" {
	#include "hwcontext.h"
	#include "pixdesc.h"
#if LIBAVUTIL_VERSION_MAJOR >= 60
	#include "hwcontext_vulkan.h"
#endif
}


using namespace BPrivate::media;


/*!	Fills in the planes: one for grey, two when the colors are together, or
	three.

	\returns false for what is none of these.
*/
static bool
describe_planes(AVPixelFormat format, decoder_picture& picture)
{
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	const uint64_t strange = AV_PIX_FMT_FLAG_BE | AV_PIX_FMT_FLAG_PAL
		| AV_PIX_FMT_FLAG_BITSTREAM | AV_PIX_FMT_FLAG_HWACCEL
		| AV_PIX_FMT_FLAG_RGB | AV_PIX_FMT_FLAG_BAYER | AV_PIX_FMT_FLAG_FLOAT;
	if (info == NULL || (info->flags & strange) != 0
		|| info->nb_components == 2) {
		return false;
	}

	const int bytes = info->comp[0].depth > 8 ? 2 : 1;
	const int colors = info->nb_components > 1 ? 2 : 0;
	if (info->comp[0].plane != 0 || info->comp[0].step != bytes
		|| info->comp[0].offset != 0 || info->comp[0].depth > 16) {
		return false;
	}
	for (int i = 1; i <= colors; i++) {
		if (info->comp[i].depth != info->comp[0].depth
			|| info->comp[i].shift != info->comp[0].shift) {
			return false;
		}
	}

	picture.plane_count = 1;
	picture.planes[0].channels = 1;
	if (colors > 0 && info->comp[1].plane == 1 && info->comp[2].plane == 2
		&& info->comp[1].step == bytes && info->comp[2].step == bytes) {
		picture.plane_count = 3;
		picture.planes[1].channels = picture.planes[2].channels = 1;
	} else if (colors > 0 && info->comp[1].plane == 1
		&& info->comp[2].plane == 1 && info->comp[1].step == 2 * bytes
		&& info->comp[1].offset + info->comp[2].offset == bytes) {
		picture.plane_count = 2;
		picture.planes[1].channels = 2;
	} else if (colors > 0)
		return false;
	for (uint32 i = 0; i < picture.plane_count; i++)
		picture.planes[i].bytes_per_channel = bytes;
	return true;
}


/*!	The same rule and the same numbers as the conversion by libswscale has
	(set_video_colors(), and yuv2rgb.c of FFmpeg).
*/
static void
set_matrix(const AVFrame* frame, AVPixelFormat format,
	decoder_picture& picture)
{
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	const bool full = video_color_range(frame->color_range, format)
		== AVCOL_RANGE_JPEG;
	const int* table = sws_getCoefficients(video_color_matrix(
		frame->colorspace, frame->width, frame->height));

	// from the 0 to 1 of a texture to the number of 8 bits
	const int depth = info->comp[0].depth;
	const double steps = depth > 8 ? 65535.0 : 255.0;
	const double scale = (full ? 255.0 / ((1 << depth) - 1)
		: 1.0 / (1 << (depth - 8))) / (1 << info->comp[0].shift);
	const double middle = (1 << (depth - 1)) * scale
		* (1 << info->comp[0].shift);

	const double luma = full ? 1 : 255.0 / 219;
	const double black = full ? 0 : 16;
	const double color = (full ? 224.0 / 255 : 1) / 65536;
	const double colors[3][2] = {
		{0, table[0] * color},
		{-table[2] * color, -table[3] * color},
		{table[1] * color, 0}
	};

	// NV21 has the red one first.
	const int first = info->nb_components > 1
		&& info->comp[1].plane == info->comp[2].plane
		&& info->comp[1].offset > info->comp[2].offset ? 1 : 0;
	for (int i = 0; i < 3; i++) {
		float* row = picture.matrix[i];
		row[0] = luma * scale * steps / 255;
		row[3] = -luma * black / 255;
		if (picture.plane_count == 1) {
			row[1] = row[2] = 0;
			continue;
		}
		row[1] = colors[i][first] * scale * steps / 255;
		row[2] = colors[i][1 - first] * scale * steps / 255;
		row[3] -= (colors[i][0] + colors[i][1]) * middle / 255;
	}
}


/*!	The colors come from the table of HDRPicture. The matrix makes the place in
	it, as hdr_convert() does.
*/
static void
set_table(AVPixelFormat format, const AVBufferRef* buffer,
	decoder_picture& picture)
{
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	const int depth = info->comp[0].depth;
	const float scale = (depth > 8 ? 65535.0 : 255.0)
		/ (1 << (depth + info->comp[0].shift));
	picture.matrix[0][0] = scale;
	if (picture.plane_count == 1)
		picture.matrix[1][3] = picture.matrix[2][3] = 0.5;
	else {
		const int first = info->comp[1].plane == info->comp[2].plane
			&& info->comp[1].offset > info->comp[2].offset ? 1 : 0;
		picture.matrix[1][1 + first] = scale;
		picture.matrix[2][2 - first] = scale;
	}

	const hdr_table* table = (const hdr_table*)buffer->data;
	picture.table = table->places;
	picture.table_number = table->number;
	picture.table_size = kHDRTableSize;
	picture.table_one = kHDRTableOne;
}


static void
set_chroma_place(const AVFrame* frame, AVPixelFormat format,
	decoder_picture& picture)
{
	const AVPixFmtDescriptor* info = av_pix_fmt_desc_get(format);
	picture.chroma_step[0] = 1 << info->log2_chroma_w;
	picture.chroma_step[1] = 1 << info->log2_chroma_h;
	float& x = picture.chroma_offset[0];
	float& y = picture.chroma_offset[1];
	x = (picture.chroma_step[0] - 1) / 2;
	y = (picture.chroma_step[1] - 1) / 2;
	switch (frame->chroma_location) {
		case AVCHROMA_LOC_CENTER:
			break;
		case AVCHROMA_LOC_TOPLEFT:
			x = 0;
			// falls through
		case AVCHROMA_LOC_TOP:
			y = 0;
			break;
		case AVCHROMA_LOC_BOTTOMLEFT:
			x = 0;
			// falls through
		case AVCHROMA_LOC_BOTTOM:
			y = picture.chroma_step[1] - 1;
			break;
		default:
			x = 0;
	}
}


static void
release_frame(void* cookie)
{
	AVFrame* frame = (AVFrame*)cookie;
	av_frame_free(&frame);
}


#if LIBAVUTIL_VERSION_MAJOR >= 60


static void
lock_images(void* cookie, picture_image* images)
{
	const AVFrame* frame = (const AVFrame*)cookie;
	AVHWFramesContext* frames
		= (AVHWFramesContext*)frame->hw_frames_ctx->data;
	AVVkFrame* vulkan = (AVVkFrame*)frame->data[0];
	((AVVulkanFramesContext*)frames->hwctx)->lock_frame(frames, vulkan);
	for (int i = 0; i < kMaxPicturePlanes && vulkan->img[i] != NULL; i++) {
		images[i].image = (uint64)vulkan->img[i];
		images[i].semaphore = (uint64)vulkan->sem[i];
		images[i].value = vulkan->sem_value[i];
		images[i].layout = vulkan->layout[i];
		images[i].access = vulkan->access[i];
		images[i].queue_family = vulkan->queue_family[i];
	}
}


static void
unlock_images(void* cookie, const picture_image* images)
{
	const AVFrame* frame = (const AVFrame*)cookie;
	AVHWFramesContext* frames
		= (AVHWFramesContext*)frame->hw_frames_ctx->data;
	AVVkFrame* vulkan = (AVVkFrame*)frame->data[0];
	for (int i = 0; images != NULL && i < kMaxPicturePlanes
			&& vulkan->img[i] != NULL; i++) {
		vulkan->sem_value[i] = images[i].value;
		vulkan->layout[i] = (VkImageLayout)images[i].layout;
		vulkan->access[i] = (VkAccessFlagBits)images[i].access;
		vulkan->queue_family[i] = images[i].queue_family;
	}
	((AVVulkanFramesContext*)frames->hwctx)->unlock_frame(frames, vulkan);
}


static bool
set_images(const AVFrame* frame, decoder_picture& picture)
{
	const AVHWFramesContext* frames
		= (const AVHWFramesContext*)frame->hw_frames_ctx->data;
	const AVVulkanDeviceContext* device
		= (const AVVulkanDeviceContext*)frames->device_ctx->hwctx;
	const AVVkFrame* vulkan = (const AVVkFrame*)frame->data[0];

	picture.image_count = 0;
	while (picture.image_count < kMaxPicturePlanes
		&& vulkan->img[picture.image_count] != NULL) {
		picture.image_count++;
	}
	static const VkImageAspectFlagBits kAspects[] = {
		VK_IMAGE_ASPECT_PLANE_0_BIT, VK_IMAGE_ASPECT_PLANE_1_BIT,
		VK_IMAGE_ASPECT_PLANE_2_BIT
	};
	for (uint32 i = 0; i < picture.plane_count; i++) {
		// One image for each plane, or all planes in one.
		const bool together = picture.image_count == 1
			&& picture.plane_count > 1;
		if (!together && i >= picture.image_count)
			return false;
		picture.planes[i].image = together ? 0 : i;
		picture.planes[i].aspect = together ? kAspects[i]
			: VK_IMAGE_ASPECT_COLOR_BIT;
	}
	picture.device = device->act_dev;
	picture.lock_images = &lock_images;
	picture.unlock_images = &unlock_images;
	return true;
}


#endif	// LIBAVUTIL_VERSION_MAJOR >= 60


// #pragma mark -


/*static*/ AVPixelFormat
DecodedPicture::SampleFormat(const AVFrame* frame)
{
	if (frame->format != AV_PIX_FMT_VULKAN)
		return (AVPixelFormat)frame->format;
	if (frame->hw_frames_ctx == NULL)
		return AV_PIX_FMT_NONE;
	return ((AVHWFramesContext*)frame->hw_frames_ctx->data)->sw_format;
}


/*static*/ bool
DecodedPicture::IsSupported(const AVFrame* frame)
{
	decoder_picture picture;
	return describe_planes(SampleFormat(frame), picture);
}


/*static*/ status_t
DecodedPicture::Get(const AVFrame* frame, double firstAspect,
	decoder_picture& picture, AVBufferRef* table)
{
	memset(&picture, 0, sizeof(picture));

	const AVPixelFormat format = SampleFormat(frame);
	if (format == AV_PIX_FMT_BGR0) {
		picture.plane_count = 1;
		picture.planes[0].channels = 4;
		picture.planes[0].bytes_per_channel = 1;
		for (int i = 0; i < 3; i++)
			picture.matrix[i][i] = 1;
		picture.chroma_step[0] = picture.chroma_step[1] = 1;
	} else if (describe_planes(format, picture)) {
		if (table != NULL)
			set_table(format, table, picture);
		else
			set_matrix(frame, format, picture);
		set_chroma_place(frame, format, picture);
	} else
		return B_NOT_SUPPORTED;

	// FFmpeg cuts off only the right and the bottom on the graphics card.
	picture.left = frame->crop_left;
	picture.top = frame->crop_top;
	picture.width = frame->width - picture.left;
	picture.height = frame->height - picture.top;
	picture.aspect = (float)picture.width / picture.height;
	if (frame->sample_aspect_ratio.num > 0
		&& frame->sample_aspect_ratio.den > 0) {
		picture.aspect *= av_q2d(frame->sample_aspect_ratio);
	}
	picture.shape = firstAspect > 0 ? picture.aspect / firstAspect : 1;

	uint32 width = frame->width;
	uint32 height = frame->height;
	if (frame->format == AV_PIX_FMT_VULKAN) {
#if LIBAVUTIL_VERSION_MAJOR >= 60
		const AVHWFramesContext* frames
			= (const AVHWFramesContext*)frame->hw_frames_ctx->data;
		width = frames->width;
		height = frames->height;
		if (!set_images(frame, picture))
			return B_NOT_SUPPORTED;
#else
		return B_NOT_SUPPORTED;
#endif
	}
	for (uint32 i = 0; i < picture.plane_count; i++) {
		picture_plane& plane = picture.planes[i];
		const uint32 stepX = i > 0 ? (uint32)picture.chroma_step[0] : 1;
		const uint32 stepY = i > 0 ? (uint32)picture.chroma_step[1] : 1;
		plane.width = (width + stepX - 1) / stepX;
		plane.height = (height + stepY - 1) / stepY;
		if (picture.device == NULL) {
			// A picture that is upside down is rare; it is converted.
			if (frame->linesize[i] <= 0)
				return B_NOT_SUPPORTED;
			plane.data = frame->data[i];
			plane.bytes_per_row = frame->linesize[i];
		}
	}

	AVFrame* reference = av_frame_clone(frame);
	if (reference == NULL)
		return B_NO_MEMORY;
	if (table != NULL) {
		av_buffer_unref(&reference->opaque_ref);
		reference->opaque_ref = av_buffer_ref(table);
		if (reference->opaque_ref == NULL) {
			av_frame_free(&reference);
			return B_NO_MEMORY;
		}
	}
	picture.release = &release_frame;
	picture.cookie = reference;
	return B_OK;
}
