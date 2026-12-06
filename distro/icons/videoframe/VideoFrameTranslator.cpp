/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One frame of a video as a picture (B_TRANSLATOR_BITMAP), through the
 * Media Kit: a little way in (10 %, at most 30 seconds), so a fade from
 * black does not give a black thumbnail. Tracker's thumbnails use it, and so
 * can ShowImage (docs/design/TRACKER-2027.md, section 4).
 */


#include <Bitmap.h>
#include <BitmapStream.h>
#include <MediaFile.h>
#include <MediaTrack.h>
#include <TranslatorAddOn.h>
#include <TranslatorFormats.h>
#include <Translator.h>

#include <algorithm>
#include <new>
#include <stdlib.h>
#include <string.h>


#define VIDEO_FRAME_TRANSLATOR_VERSION	B_TRANSLATION_MAKE_VERSION(1, 0, 0)
#define VIDEO_FORMAT					'Vfrm'

static const bigtime_t kLatestFrame = 30000000LL;
// No frame larger than this is decoded.
static const int32 kMaxSide = 8192;


static const translation_format sInputFormats[] = {
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/mp4", "MPEG-4 video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/quicktime",
		"QuickTime video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/x-matroska",
		"Matroska video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/webm", "WebM video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/x-msvideo",
		"AVI video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/ogg", "Ogg video" },
	{ VIDEO_FORMAT, B_TRANSLATOR_BITMAP, 0.2, 0.4, "video/mpeg", "MPEG video" }
};

static const translation_format sOutputFormats[] = {
	{ B_TRANSLATOR_BITMAP, B_TRANSLATOR_BITMAP, 0.4, 0.4, "image/x-be-bitmap",
		"Be Bitmap Format" }
};


// The first bytes of the containers the Media Kit reads. Only these are
// passed to the Media Kit, so Identify stays cheap for every other file.
static bool
looks_like_video(const uint8* head, ssize_t size)
{
	if (size < 12)
		return false;
	if (memcmp(head + 4, "ftyp", 4) == 0 || memcmp(head + 4, "moov", 4) == 0)
		return true;
	if (head[0] == 0x1A && head[1] == 0x45 && head[2] == 0xDF
		&& head[3] == 0xA3) {
		return true;
	}
	if (memcmp(head, "RIFF", 4) == 0 && memcmp(head + 8, "AVI ", 4) == 0)
		return true;
	if (memcmp(head, "OggS", 4) == 0)
		return true;
	if (head[0] == 0 && head[1] == 0 && head[2] == 1 && head[3] == 0xBA)
		return true;
	return false;
}


static status_t
write_bitmap(BBitmap* bitmap, BPositionIO* target)
{
	BBitmapStream stream(bitmap);
	off_t size = stream.Size();
	stream.Seek(0, SEEK_SET);
	status_t status = B_OK;
	char buffer[16384];
	for (off_t done = 0; done < size && status == B_OK;) {
		ssize_t bytes = stream.Read(buffer, sizeof(buffer));
		if (bytes <= 0) {
			status = bytes < 0 ? (status_t)bytes : B_IO_ERROR;
			break;
		}
		if (target->Write(buffer, bytes) != bytes)
			status = B_IO_ERROR;
		done += bytes;
	}
	BBitmap* detached = NULL;
	stream.DetachBitmap(&detached);
	return status;
}


static BBitmap*
read_frame(BMediaTrack* track)
{
	media_format format;
	format.type = B_MEDIA_RAW_VIDEO;
	format.u.raw_video = media_raw_video_format::wildcard;
	format.u.raw_video.display.format = B_RGB32;
	if (track->DecodedFormat(&format) != B_OK
		|| format.u.raw_video.display.format != B_RGB32) {
		return NULL;
	}

	int32 width = format.u.raw_video.display.line_width;
	int32 height = format.u.raw_video.display.line_count;
	int32 bytesPerRow = format.u.raw_video.display.bytes_per_row;
	if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide)
		return NULL;
	if (bytesPerRow < width * 4)
		bytesPerRow = width * 4;

	bigtime_t when = std::min(track->Duration() / 10, kLatestFrame);
	if (when > 0)
		track->SeekToTime(&when, B_MEDIA_SEEK_CLOSEST_BACKWARD);

	uint8* buffer = (uint8*)malloc((size_t)bytesPerRow * height);
	if (buffer == NULL)
		return NULL;
	int64 frames = 1;
	media_header header;
	status_t status = track->ReadFrames(buffer, &frames, &header);
	if (status != B_OK || frames < 1) {
		free(buffer);
		return NULL;
	}

	BBitmap* bitmap = new(std::nothrow) BBitmap(BRect(0, 0, width - 1,
		height - 1), B_RGBA32);
	if (bitmap == NULL || bitmap->InitCheck() != B_OK) {
		delete bitmap;
		free(buffer);
		return NULL;
	}
	// B_RGB32 leaves the alpha byte undefined; a frame is opaque.
	uint8* bits = (uint8*)bitmap->Bits();
	for (int32 y = 0; y < height; y++) {
		uint8* to = bits + y * bitmap->BytesPerRow();
		memcpy(to, buffer + (size_t)y * bytesPerRow, width * 4);
		for (int32 x = 0; x < width; x++)
			to[x * 4 + 3] = 255;
	}
	free(buffer);
	return bitmap;
}


class VideoFrameTranslator : public BTranslator {
public:
								VideoFrameTranslator() {}

	virtual	const char*			TranslatorName() const
									{ return "Video frames"; }
	virtual	const char*			TranslatorInfo() const
									{ return "One frame of a video as a picture"; }
	virtual	int32				TranslatorVersion() const
									{ return VIDEO_FRAME_TRANSLATOR_VERSION; }

	virtual	const translation_format* InputFormats(int32* _count) const;
	virtual	const translation_format* OutputFormats(int32* _count) const;

	virtual	status_t			Identify(BPositionIO* source,
									const translation_format* format,
									BMessage* extension, translator_info* info,
									uint32 outType);
	virtual	status_t			Translate(BPositionIO* source,
									const translator_info* info,
									BMessage* extension, uint32 outType,
									BPositionIO* target);

protected:
	virtual						~VideoFrameTranslator() {}
};


const translation_format*
VideoFrameTranslator::InputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sInputFormats) / sizeof(sInputFormats[0]);
	return sInputFormats;
}


const translation_format*
VideoFrameTranslator::OutputFormats(int32* _count) const
{
	if (_count == NULL)
		return NULL;
	*_count = sizeof(sOutputFormats) / sizeof(sOutputFormats[0]);
	return sOutputFormats;
}


status_t
VideoFrameTranslator::Identify(BPositionIO* source,
	const translation_format* format, BMessage* extension,
	translator_info* info, uint32 outType)
{
	if (source == NULL || info == NULL)
		return B_BAD_VALUE;
	if (outType != 0 && outType != B_TRANSLATOR_BITMAP)
		return B_NO_TRANSLATOR;

	uint8 head[16];
	source->Seek(0, SEEK_SET);
	ssize_t read = source->Read(head, sizeof(head));
	source->Seek(0, SEEK_SET);
	if (!looks_like_video(head, read))
		return B_NO_TRANSLATOR;

	info->type = VIDEO_FORMAT;
	info->group = B_TRANSLATOR_BITMAP;
	info->quality = 0.2;
	info->capability = 0.4;
	strlcpy(info->name, "Video", sizeof(info->name));
	strlcpy(info->MIME, "video/mp4", sizeof(info->MIME));
	return B_OK;
}


status_t
VideoFrameTranslator::Translate(BPositionIO* source,
	const translator_info* info, BMessage* extension, uint32 outType,
	BPositionIO* target)
{
	if (source == NULL || target == NULL)
		return B_BAD_VALUE;
	if (outType != 0 && outType != B_TRANSLATOR_BITMAP)
		return B_NO_TRANSLATOR;

	source->Seek(0, SEEK_SET);
	BMediaFile file(source);
	if (file.InitCheck() != B_OK)
		return B_NO_TRANSLATOR;

	BBitmap* bitmap = NULL;
	for (int32 i = 0; i < file.CountTracks() && bitmap == NULL; i++) {
		BMediaTrack* track = file.TrackAt(i);
		if (track == NULL)
			continue;
		media_format encoded;
		if (track->EncodedFormat(&encoded) == B_OK && encoded.IsVideo())
			bitmap = read_frame(track);
		file.ReleaseTrack(track);
	}
	if (bitmap == NULL)
		return B_NO_TRANSLATOR;

	status_t status = write_bitmap(bitmap, target);
	delete bitmap;
	return status;
}


BTranslator*
make_nth_translator(int32 n, image_id you, uint32 flags, ...)
{
	if (n != 0)
		return NULL;
	return new(std::nothrow) VideoFrameTranslator();
}
