/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <VideoPicture.h>

#include <Bitmap.h>
#include <MediaTrack.h>

#include <new>

#include <string.h>

#include "VideoPicturePrivate.h"


using namespace BPrivate::media;


namespace BGraphicsKit {


static int64 sLastNumber = 0;


BVideoPicture::BVideoPicture()
	:
	fPrivate(NULL)
{
}


BVideoPicture::BVideoPicture(const BVideoPicture& other)
	:
	fPrivate(other.fPrivate)
{
	if (fPrivate != NULL)
		atomic_add(&fPrivate->references, 1);
}


BVideoPicture::~BVideoPicture()
{
	Unset();
}


BVideoPicture&
BVideoPicture::operator=(const BVideoPicture& other)
{
	if (other.fPrivate != fPrivate) {
		Unset();
		fPrivate = other.fPrivate;
		if (fPrivate != NULL)
			atomic_add(&fPrivate->references, 1);
	}
	return (*this);
}


status_t
BVideoPicture::InitCheck() const
{
	return fPrivate != NULL ? B_OK : B_NO_INIT;
}


/*!	BMediaTrack::Perform() is virtual, so this library does not need
	libmedia.so.
*/
status_t
BVideoPicture::ReadFrom(BMediaTrack* track, media_header* header)
{
	Unset();
	if (track == NULL)
		return B_BAD_VALUE;

	Private* made = new(std::nothrow) Private;
	if (made == NULL)
		return B_NO_MEMORY;

	decoder_picture_request request = {};
	request.size = sizeof(request);
	request.status = B_NOT_SUPPORTED;
	status_t status = track->Perform(B_DECODER_READ_PICTURE, &request);
	if (status == B_OK)
		status = request.status;
	if (status != B_OK) {
		delete made;
		return status;
	}

	made->references = 1;
	made->number = atomic_add64(&sLastNumber, 1) + 1;
	made->picture = request.picture;
	fPrivate = made;
	if (header != NULL)
		*header = request.header;
	return B_OK;
}


static void
delete_pixels(void* cookie)
{
	delete[] (uint8*)cookie;
}


status_t
BVideoPicture::SetTo(const BBitmap* bitmap)
{
	Unset();
	if (bitmap == NULL || !bitmap->IsValid())
		return B_BAD_VALUE;

	const color_space space = bitmap->ColorSpace();
	if (space != B_RGB32 && space != B_RGBA32) {
		BBitmap converted(bitmap->Bounds(), B_RGB32);
		status_t status = converted.InitCheck();
		if (status == B_OK)
			status = converted.ImportBits(bitmap);
		return status == B_OK ? SetTo(&converted) : status;
	}

	const uint32 width = bitmap->Bounds().IntegerWidth() + 1;
	const uint32 height = bitmap->Bounds().IntegerHeight() + 1;
	const size_t bytesPerRow = (size_t)width * 4;
	Private* made = new(std::nothrow) Private;
	uint8* pixels = new(std::nothrow) uint8[bytesPerRow * height];
	if (made == NULL || pixels == NULL) {
		delete made;
		delete[] pixels;
		return B_NO_MEMORY;
	}
	for (uint32 y = 0; y < height; y++) {
		memcpy(pixels + y * bytesPerRow, (const uint8*)bitmap->Bits()
			+ (size_t)y * bitmap->BytesPerRow(), bytesPerRow);
	}

	decoder_picture& picture = made->picture;
	picture = decoder_picture();
	picture.width = width;
	picture.height = height;
	picture.aspect = (float)width / height;
	picture.shape = 1;
	picture.plane_count = 1;
	picture.planes[0].width = width;
	picture.planes[0].height = height;
	picture.planes[0].channels = 4;
	picture.planes[0].bytes_per_channel = 1;
	picture.planes[0].data = pixels;
	picture.planes[0].bytes_per_row = bytesPerRow;
	for (int i = 0; i < 3; i++)
		picture.matrix[i][i] = 1;
	picture.chroma_step[0] = picture.chroma_step[1] = 1;
	picture.release = &delete_pixels;
	picture.cookie = pixels;

	made->references = 1;
	made->number = atomic_add64(&sLastNumber, 1) + 1;
	fPrivate = made;
	return B_OK;
}


void
BVideoPicture::Unset()
{
	if (fPrivate != NULL && atomic_add(&fPrivate->references, -1) == 1) {
		const decoder_picture& picture = fPrivate->picture;
		picture.release(picture.cookie);
		// After this the code of release() can be gone.
		if (picture.put_add_on != NULL)
			picture.put_add_on(picture.add_on);
		delete fPrivate;
	}
	fPrivate = NULL;
}


uint32
BVideoPicture::Width() const
{
	return fPrivate != NULL ? fPrivate->picture.width : 0;
}


uint32
BVideoPicture::Height() const
{
	return fPrivate != NULL ? fPrivate->picture.height : 0;
}


float
BVideoPicture::Aspect() const
{
	return fPrivate != NULL ? fPrivate->picture.aspect : 0;
}


bool
BVideoPicture::IsOnGPU() const
{
	return fPrivate != NULL && fPrivate->picture.device != NULL;
}


} // namespace BGraphicsKit
