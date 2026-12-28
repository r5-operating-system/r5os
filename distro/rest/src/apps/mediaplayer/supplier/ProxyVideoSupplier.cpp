/*
 * Copyright 2008-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT licensce.
 */


#include "ProxyVideoSupplier.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <Autolock.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <VideoPicture.h>
// SPDX-SnippetEnd

#include "VideoTrackSupplier.h"


ProxyVideoSupplier::ProxyVideoSupplier()
	:
	fSupplierLock("video supplier lock"),
	fSupplier(NULL)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHasPictures = true;
	fHasLastFrame = false;
	// SPDX-SnippetEnd
}


ProxyVideoSupplier::~ProxyVideoSupplier()
{
}


const media_format&
ProxyVideoSupplier::Format() const
{
	return fSupplier->Format();
}


status_t
ProxyVideoSupplier::FillBuffer(int64 startFrame, void* buffer,
	const media_raw_video_format& format, bool forceGeneration,
	bool& wasCached)
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	return _Fill(startFrame, buffer, &format, NULL, forceGeneration,
		wasCached);
	// SPDX-SnippetEnd
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
ProxyVideoSupplier::FillPicture(int64 startFrame,
	BGraphicsKit::BVideoPicture& picture, bool forceGeneration,
	bool& wasCached)
{
	return _Fill(startFrame, NULL, NULL, &picture, forceGeneration, wasCached);
}
// SPDX-SnippetEnd


/*!	What FillBuffer() did before R5 added pictures. Either into \a buffer or as
	\a picture, the other one is \c NULL.
*/
status_t
ProxyVideoSupplier::_Fill(int64 startFrame, void* buffer,
	const media_raw_video_format* format, BGraphicsKit::BVideoPicture* picture,
	bool forceGeneration, bool& wasCached)
{
	bigtime_t now = system_time();

	BAutolock _(fSupplierLock);
//printf("ProxyVideoSupplier::FillBuffer(%lld)\n", startFrame);
	if (fSupplier == NULL)
		return B_NO_INIT;

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (picture != NULL && !fHasPictures)
		return B_NOT_SUPPORTED;
	// SPDX-SnippetEnd
	if (fHasLastFrame && fSupplier->CurrentFrame() == startFrame + 1) {
		wasCached = true;
		return B_OK;
	}

	wasCached = false;
	status_t ret = B_OK;
	if (fSupplier->CurrentFrame() != startFrame) {
		int64 frame = startFrame;
		ret = fSupplier->SeekToFrame(&frame);
		if (ret != B_OK)
			return ret;
		// Read frames until we reach the frame before the one we want to read.
		// But don't do it for more than 5 frames, or we will take too much
		// time. Doing it this way will still catch up to the next keyframe
		// eventually (we may return the wrong frames until the next keyframe).
		if (!forceGeneration && startFrame - frame > 5)
			return B_TIMED_OUT;
		while (frame < startFrame) {
			ret = _Read(buffer, format, picture, wasCached);
			if (ret != B_OK)
				return ret;
			frame++;
		}
	}

	ret = _Read(buffer, format, picture, wasCached);

	fProcessingLatency = system_time() - now;

	return ret;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
ProxyVideoSupplier::_Read(void* buffer, const media_raw_video_format* format,
	BGraphicsKit::BVideoPicture* picture, bool& wasCached)
{
	bigtime_t performanceTime = 0;
	status_t status;
	if (picture != NULL) {
		status = fSupplier->ReadPicture(*picture, &performanceTime);
		if (status == B_NOT_SUPPORTED)
			fHasPictures = false;
	} else {
		status = fSupplier->ReadFrame(buffer, &performanceTime, *format,
			wasCached);
	}
	if (status == B_OK)
		fHasLastFrame = true;
	return status;
}
// SPDX-SnippetEnd


void
ProxyVideoSupplier::DeleteCaches()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The view lost the last frame. Reading it once more is all there is to do.
	BAutolock _(fSupplierLock);
	fHasLastFrame = false;
	// SPDX-SnippetEnd
}


void
ProxyVideoSupplier::SetSupplier(VideoTrackSupplier* supplier)
{
	BAutolock _(fSupplierLock);

	fSupplier = supplier;
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	fHasPictures = true;
	fHasLastFrame = false;
	// SPDX-SnippetEnd
}

