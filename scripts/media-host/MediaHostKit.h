/*
 * SPDX-License-Identifier: MIT
 * Copyright 2026 R5 Operating System Contributors
 *
 * The few Media Kit types that the encoder, the writer and the decoder of the
 * FFmpeg add-on need, for their host tests (scripts/test-media-encoder.sh).
 */
#ifndef _MEDIA_HOST_KIT_H
#define _MEDIA_HOST_KIT_H

#include <inttypes.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>

#include <map>
#include <string>

extern "C" {
	#include "avcodec.h"
}

#include "GraphicsHostKit.h"

// as in the private headers of the Media Kit
namespace BPrivate { namespace media {} }
using namespace BPrivate::media;

typedef int16_t int16;
typedef uint16_t uint16;
typedef uintptr_t addr_t;

#define B_PRId32		PRId32
#define B_PRIu32		PRIu32
#define B_PRIx32		PRIx32
#define B_PRId64		PRId64
#define B_PRIdBIGTIME	PRId64

#define _PACKED			__attribute__((packed))

#define min_c(a, b)		((a) > (b) ? (b) : (a))
#define max_c(a, b)		((a) > (b) ? (a) : (b))

enum {
	B_BAD_DATA = -6,
	B_MEDIA_BAD_FORMAT = -7,
	B_LAST_BUFFER_ERROR = -9
};

enum media_type {
	B_MEDIA_RAW_AUDIO = 1,
	B_MEDIA_RAW_VIDEO,
	B_MEDIA_ENCODED_AUDIO,
	B_MEDIA_ENCODED_VIDEO
};

enum { B_MISC_FORMAT_FAMILY, B_WAV_FORMAT_FAMILY };

enum {
	B_MEDIA_LITTLE_ENDIAN = 2,
	B_MEDIA_HOST_ENDIAN = 2,
	B_MEDIA_KEY_FRAME = 1,
	B_MEDIA_MAUI_UNDEFINED_FLAGS = 0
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

	static const media_raw_audio_format wildcard;
};

inline const media_raw_audio_format media_raw_audio_format::wildcard = {};

typedef media_raw_audio_format media_multi_audio_format;

struct media_raw_video_format {
	float	field_rate;
	uint32	interlace;
	uint32	first_active;
	uint32	last_active;
	uint16	pixel_width_aspect;
	uint16	pixel_height_aspect;
	struct {
		color_space	format;
		uint32		line_width;
		uint32		line_count;
		uint32		bytes_per_row;
	} display;
};

struct media_encoded_audio_format {
	media_raw_audio_format	output;
	float					bit_rate;
	size_t					frame_size;
};

struct media_encoded_video_format {
	media_raw_video_format	output;
};

struct media_format {
	media_type	type;
	uint32		require_flags;
	uint32		deny_flags;
	AVCodecID	codec;
	struct {
		media_raw_audio_format		raw_audio;
		media_raw_video_format		raw_video;
		media_encoded_audio_format	encoded_audio;
		media_encoded_video_format	encoded_video;
	} u;

	const void*	MetaData() const { return NULL; }
	int32		MetaDataSize() const { return 0; }
};

struct media_codec_info {
	char	pretty_name[96];
	char	short_name[32];
	int32	id;
	int32	sub_id;
};

struct media_file_format {
	char	mime_type[64];
	char	short_name[32];
	char	file_extension[8];
};

struct media_encode_info {
	uint32		flags = 0;
	bigtime_t	start_time = 0;
	void*		file_format_data = NULL;
	size_t		file_format_data_size = 0;
};

struct media_decode_info;

struct media_header {
	uint32		type;
	int64		file_pos;
	int64		orig_size;
	size_t		size_used;
	bigtime_t	start_time;
	uint32		user_data_type;
	union {
		uint8	user_data[64];
		int64	align;
	};
	struct {
		struct {
			float	frame_rate;
			uint32	channel_count;
		} raw_audio;
		struct {
			uint32	display_line_width;
			uint32	display_line_count;
			uint32	bytes_per_row;
			uint16	pixel_width_aspect;
			uint16	pixel_height_aspect;
			float	field_gamma;
			uint32	field_sequence;
			uint32	field_number;
			uint32	pulldown_number;
			uint32	first_active_line;
			uint32	line_count;
		} raw_video;
	} u;
};

struct encode_parameters {
	float	quality;
	int32	avg_field_size;
	int32	max_field_size;
};


// The formats of the decoder: the test puts the codec in media_format.
struct media_format_description {
	int	family;
	struct {
		struct {
			uint32	file_format;
			uint32	codec;
		} misc;
	} u;
};

struct BMediaFormats {
	status_t GetCodeFor(const media_format& format, int, media_format_description* _code)
	{
		_code->family = B_MISC_FORMAT_FAMILY;
		_code->u.misc.file_format = 'ffmp';
		_code->u.misc.codec = format.codec;
		return B_OK;
	}
};


struct system_info {
	int32	cpu_count;
};

extern int32 gHostThreads;

inline void
get_system_info(system_info* info)
{
	info->cpu_count = gHostThreads;
}


inline status_t
get_pixel_size_for(color_space, size_t* _chunk, size_t* _alignment, size_t* _pixels)
{
	*_chunk = *_alignment = 4;
	*_pixels = 1;
	return B_OK;
}


struct BString : std::string {
	BString(const char* text = "") : std::string(text) {}

	int32 FindFirst(const char* text) const
	{
		const size_t at = find(text);
		return at == npos ? B_ERROR : (int32)at;
	}

	BString& Truncate(int32 length)
	{
		resize(std::min(size(), (size_t)length));
		return *this;
	}

	const char*	String() const { return c_str(); }

	void SetToFormat(const char* format, ...)
	{
		char buffer[1024];
		va_list arguments;
		va_start(arguments, format);
		vsnprintf(buffer, sizeof(buffer), format, arguments);
		va_end(arguments);
		assign(buffer);
	}
};


// The settings file of the video decoder. The test fills this in.
extern std::map<std::string, std::string> gHostSettings;

// The folder that all others are in. A test that needs none leaves it empty.
inline std::string gHostFolder;

enum directory_which {
	B_USER_SETTINGS_DIRECTORY,
	B_USER_CACHE_DIRECTORY,
	B_SYSTEM_DATA_DIRECTORY,
	B_SYSTEM_NONPACKAGED_DATA_DIRECTORY
};

const int B_PATH_NAME_LENGTH = 1024;

struct BPath {
	std::string path;

	const char* Path() const { return path.c_str(); }

	status_t Append(const char* leaf)
	{
		path = path + "/" + leaf;
		return B_OK;
	}
};

inline status_t
find_directory(directory_which which, BPath* path, bool = false)
{
	static const char* const kNames[] = {"settings", "cache", "data", "own"};
	path->path = gHostFolder + "/" + kNames[which];
	return B_OK;
}

inline void*
load_driver_settings(const char*)
{
	return gHostSettings.empty() ? NULL : &gHostSettings;
}

inline status_t
unload_driver_settings(void*)
{
	return B_OK;
}

inline const char*
get_driver_parameter(void*, const char* name, const char* unknown, const char*)
{
	auto found = gHostSettings.find(name);
	return found == gHostSettings.end() ? unknown : found->second.c_str();
}

inline bool
get_driver_boolean_parameter(void*, const char* name, bool unknown, bool)
{
	auto found = gHostSettings.find(name);
	return found == gHostSettings.end() ? unknown : found->second == "true";
}


class BDataIO {
public:
	virtual						~BDataIO() {}
	virtual	ssize_t				Write(const void* buffer, size_t size) = 0;
};

class BPositionIO : public BDataIO {
public:
	virtual	off_t				Seek(off_t position, int whence) = 0;
	virtual	status_t			GetSize(off_t* _size) const = 0;
};


// The base classes of the add-on. The test fills in WriteChunk() of the encoder
// and GetNextChunk() of the decoder.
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
	virtual	status_t			Flush() = 0;

			status_t			WriteChunk(const void* chunk, size_t size,
									media_encode_info* info);
};

class Decoder {
public:
	virtual						~Decoder() {}

	virtual	void				GetCodecInfo(media_codec_info* info) = 0;
	virtual	status_t			Setup(media_format* format, const void* info,
									size_t infoSize) = 0;
	virtual	status_t			NegotiateOutputFormat(media_format* format) = 0;
	virtual	status_t			SeekedTo(int64 frame, bigtime_t time) = 0;
	virtual	status_t			Decode(void* buffer, int64* _frameCount,
									media_header* header,
									media_decode_info* info) = 0;
	virtual	status_t			Perform(perform_code, void*) { return B_OK; }

			status_t			GetNextChunk(const void** _chunk, size_t* _size,
									media_header* header);
};

// What BVideoPicture calls.
class BMediaTrack {
public:
	virtual						~BMediaTrack() {}
	virtual	status_t			Perform(int32 selector, void* data) = 0;
};

class Writer {
public:
	virtual						~Writer() {}

	virtual	status_t			Init(const media_file_format* format) = 0;
	virtual	status_t			SetCopyright(const char* copyright) = 0;
	virtual	status_t			CommitHeader() = 0;
	virtual	status_t			Flush() = 0;
	virtual	status_t			Close() = 0;
	virtual	status_t			AllocateCookie(void** _cookie, media_format* format,
									const media_codec_info* codecInfo) = 0;
	virtual	status_t			FreeCookie(void* cookie) = 0;
	virtual	status_t			SetCopyright(void* cookie, const char* copyright) = 0;
	virtual	status_t			AddTrackInfo(void* cookie, uint32 code,
									const void* data, size_t size, uint32 flags) = 0;
	virtual	status_t			WriteChunk(void* cookie, const void* chunk,
									size_t size, media_encode_info* info) = 0;

			BDataIO*			fTarget;
};


// From the other files of the add-on
struct EncoderDescription {
	media_codec_info	codec_info;
	int					bit_rate_scale;
};

extern const EncoderDescription gEncoderTable[];
extern const size_t gEncoderCount;

typedef void (*gfx_convert_func)(AVFrame*, AVFrame*, int, int);

// From MediaMisc.h and ServerInterface.h. There is no media server here that
// wants to know which film plays.
#define MEDIA_SERVER_PORT_NAME "media server"

typedef int32 port_id;

enum {
	SERVER_REPORT_VIDEO_DECODER	= 1,
	B_RELATIVE_TIMEOUT			= 0x8
};

const bigtime_t kVideoDecoderReportInterval = 2000000;

struct server_video_decoder_command {
	int32	decoder;
	int32	width;
	int32	height;
	bool	hardware;
	char	format[32];
};

inline port_id
find_port(const char*)
{
	return B_NAME_NOT_FOUND;
}

inline status_t
write_port_etc(port_id, int32, const void*, size_t, uint32, bigtime_t)
{
	return B_BAD_VALUE;
}

AVPixelFormat colorspace_to_pixfmt(color_space space);
AVCodecID raw_audio_codec_id_for(const media_format& format);

#endif
