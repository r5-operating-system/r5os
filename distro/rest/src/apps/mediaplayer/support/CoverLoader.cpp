/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include "CoverLoader.h"

#include <Bitmap.h>
#include <MediaFile.h>
#include <MediaTrack.h>
#include <Message.h>
#include <OS.h>
#include <R5Icons.h>
#include <TranslationUtils.h>

#include <algorithm>
#include <new>
#include <stdlib.h>
#include <string.h>

#include "Controller.h"


// The largest place a cover is shown in, sharp on a desktop at 200 %.
static const float kSide = 256;
static const int32 kMaxSide = 8192;


struct CoverRequest {
	entry_ref	song;
	entry_ref	image;
	bool		hasImage;
	BMessenger	target;
};


/*!	The one frame of the track, as the thumbnail translator reads a film
	(distro/icons/videoframe).
*/
static BBitmap*
read_picture(BMediaTrack* track)
{
	media_format format;
	format.type = B_MEDIA_RAW_VIDEO;
	format.u.raw_video = media_raw_video_format::wildcard;
	format.u.raw_video.display.format = B_RGB32;
	if (track->DecodedFormat(&format) != B_OK
		|| format.u.raw_video.display.format != B_RGB32) {
		return NULL;
	}
	const int32 width = format.u.raw_video.display.line_width;
	const int32 height = format.u.raw_video.display.line_count;
	if (width <= 0 || height <= 0 || width > kMaxSide || height > kMaxSide)
		return NULL;
	const int32 bytesPerRow = std::max(width * 4,
		(int32)format.u.raw_video.display.bytes_per_row);

	uint8* buffer = (uint8*)malloc((size_t)bytesPerRow * height);
	if (buffer == NULL)
		return NULL;
	int64 frames = 1;
	media_header header;
	BBitmap* bitmap = NULL;
	if (track->ReadFrames(buffer, &frames, &header) == B_OK && frames > 0) {
		bitmap = new(std::nothrow) BBitmap(
			BRect(0, 0, width - 1, height - 1), B_RGBA32);
		if (bitmap != NULL && bitmap->InitCheck() != B_OK) {
			delete bitmap;
			bitmap = NULL;
		}
	}
	if (bitmap != NULL) {
		// B_RGB32 leaves the alpha byte undefined; a picture is opaque.
		for (int32 y = 0; y < height; y++) {
			uint8* to = (uint8*)bitmap->Bits() + y * bitmap->BytesPerRow();
			memcpy(to, buffer + (size_t)y * bytesPerRow, width * 4);
			for (int32 x = 0; x < width; x++)
				to[x * 4 + 3] = 255;
		}
	}
	free(buffer);
	return bitmap;
}


static BBitmap*
read_cover_in_file(const entry_ref& song)
{
	BMediaFile file(&song);
	if (file.InitCheck() != B_OK)
		return NULL;
	BBitmap* bitmap = NULL;
	for (int32 i = 0; i < file.CountTracks() && bitmap == NULL; i++) {
		BMediaTrack* track = file.TrackAt(i);
		if (track == NULL)
			continue;
		BMessage metaData;
		if (track->GetMetaData(&metaData) == B_OK
			&& metaData.GetBool("cover", false)) {
			bitmap = read_picture(track);
		}
		file.ReleaseTrack(track);
	}
	return bitmap;
}


static status_t
load_cover_thread(void* data)
{
	CoverRequest* request = (CoverRequest*)data;
	BBitmap* bitmap = read_cover_in_file(request->song);
	if (bitmap == NULL && request->hasImage)
		bitmap = BTranslationUtils::GetBitmap(&request->image);
	if (bitmap != NULL) {
		BBitmap* small = r5_bitmap_icon_scaled(bitmap, kSide);
		BMessage message(MSG_COVER_LOADED);
		BMessage archive;
		if (small != NULL && small->Archive(&archive) == B_OK
			&& message.AddRef("ref", &request->song) == B_OK
			&& message.AddMessage("cover", &archive) == B_OK) {
			request->target.SendMessage(&message);
		}
		delete small;
		delete bitmap;
	}
	delete request;
	return B_OK;
}


status_t
load_cover(const entry_ref& song, const entry_ref* image,
	const BMessenger& target)
{
	CoverRequest* request = new(std::nothrow) CoverRequest;
	if (request == NULL)
		return B_NO_MEMORY;
	request->song = song;
	request->hasImage = image != NULL && image->name != NULL;
	if (request->hasImage)
		request->image = *image;
	request->target = target;
	thread_id thread = spawn_thread(load_cover_thread, "cover",
		B_LOW_PRIORITY, request);
	if (thread < 0) {
		delete request;
		return thread;
	}
	return resume_thread(thread);
}


bool
has_film(Controller* controller)
{
	const int32 count = controller->VideoTrackCount();
	if (controller->AudioTrackCount() == 0)
		return count != 0;
	for (int32 i = 0; i < count; i++) {
		BMessage metaData;
		// B_BAD_INDEX: a picture beside the file (MediaFileTrackSupplier).
		if (controller->GetVideoMetaData(i, &metaData) != B_BAD_INDEX
			&& !metaData.GetBool("cover", false)) {
			return true;
		}
	}
	return false;
}
