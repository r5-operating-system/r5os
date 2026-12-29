/*
 * Copyright 2008 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT licensce.
 */
#ifndef PROXY_VIDEO_SUPPLIER_H
#define PROXY_VIDEO_SUPPLIER_H

#include <Locker.h>

#include "VideoSupplier.h"


class VideoTrackSupplier;


class ProxyVideoSupplier : public VideoSupplier {
public:
								ProxyVideoSupplier();
	virtual						~ProxyVideoSupplier();

	virtual	const media_format&	Format() const;
	virtual	status_t			FillBuffer(int64 startFrame, void* buffer,
									const media_raw_video_format& format,
									bool forceGeneration, bool& wasCached);

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
	virtual	status_t			FillPicture(int64 startFrame,
									BGraphicsKit::BVideoPicture& picture,
									bool forceGeneration, bool& wasCached);
			// SPDX-SnippetEnd

	virtual	void				DeleteCaches();

			void				SetSupplier(VideoTrackSupplier* supplier);

private:
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			status_t			_Fill(int64 startFrame, void* buffer,
									const media_raw_video_format* format,
									BGraphicsKit::BVideoPicture* picture,
									bool forceGeneration, bool& wasCached);
			status_t			_Read(void* buffer,
									const media_raw_video_format* format,
									BGraphicsKit::BVideoPicture* picture,
									bool& wasCached);
			// SPDX-SnippetEnd

			BLocker				fSupplierLock;

			VideoTrackSupplier*	fSupplier;
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			bool				fHasPictures;
			bool				fHasLastFrame;
									// the view does, see DeleteCaches()
			// SPDX-SnippetEnd
};

#endif	// PROXY_VIDEO_SUPPLIER_H
