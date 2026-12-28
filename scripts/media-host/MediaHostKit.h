/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The few Media Kit types that AVCodecEncoder.cpp needs, for its host test
 * (scripts/test-media-encoder.cpp).
 */
#ifndef _MEDIA_HOST_KIT_H
#define _MEDIA_HOST_KIT_H

#include <inttypes.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

typedef int32_t int32;
typedef int64_t int64;
typedef uint8_t uint8;
typedef uint32_t uint32;
typedef int32 status_t;
typedef int64 bigtime_t;
typedef uint32 color_space;

#define B_PRId32	PRId32
#define B_PRIu32	PRIu32
#define B_PRId64	PRId64

#define min_c(a, b)	((a) > (b) ? (b) : (a))
#define max_c(a, b)	((a) > (b) ? (a) : (b))

enum {
	B_OK = 0,
	B_ERROR = -1,
	B_NO_MEMORY = -2,
	B_BAD_VALUE = -3,
	B_NO_INIT = -4,
	B_NOT_SUPPORTED = -5,
	B_BAD_DATA = -6,
	B_MEDIA_BAD_FORMAT = -7
};

enum media_type {
	B_MEDIA_RAW_AUDIO = 1,
	B_MEDIA_RAW_VIDEO
};

enum {
	B_MEDIA_LITTLE_ENDIAN = 2,
	B_MEDIA_KEY_FRAME = 1
};

struct media_raw_audio_format {
	enum {
		B_AUDIO_CHAR = 0x1,
		B_AUDIO_SHORT = 0x2,
		B_AUDIO_INT = 0x4,
		B_AUDIO_UCHAR = 0x11,
		B_AUDIO_FLOAT = 0x24,
		B_AUDIO_DOUBLE = 0x28,
		B_AUDIO_SIZE_MASK = 0xf
	};

	float	frame_rate;
	uint32	channel_count;
	uint32	format;
	uint32	byte_order;
	size_t	buffer_size;
	uint32	channel_mask;
};

struct media_raw_video_format {
	float	field_rate;
	int		pixel_width_aspect;
	int		pixel_height_aspect;
	struct {
		color_space	format;
		uint32		line_width;
		uint32		line_count;
		uint32		bytes_per_row;
	} display;
};

struct media_format {
	media_type	type;
	struct {
		media_raw_audio_format	raw_audio;
		media_raw_video_format	raw_video;
	} u;
};

struct media_encode_info {
	uint32		flags;
	bigtime_t	start_time;
};

struct encode_parameters {
	float	quality;
	int32	avg_field_size;
	int32	max_field_size;
};


// The base class of the plugin. The test fills in WriteChunk().
class Encoder {
public:
	virtual						~Encoder() {}

	virtual	status_t			AcceptedFormat(const media_format* proposed,
									media_format* _accepted) = 0;
	virtual	status_t			SetUp(const media_format* format) = 0;
	virtual	status_t			GetEncodeParameters(
									encode_parameters* parameters) const = 0;
	virtual	status_t			SetEncodeParameters(
									encode_parameters* parameters) = 0;
	virtual	status_t			Encode(const void* buffer, int64 frameCount,
									media_encode_info* info) = 0;

			status_t			WriteChunk(const void* chunk, size_t size,
									media_encode_info* info);
};

#endif
