/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <VideoPicture.h>

#include <MediaTrack.h>

#include <new>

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
	return *this;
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
