/*
 * Copyright 2013-2014, Stephan Aßmus <superstippi@gmx.de>.
 * Copyright 2016-2023, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef SCREENSHOT_INFO_H
#define SCREENSHOT_INFO_H


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
#include <Rect.h>
// SPDX-SnippetEnd
#include <Referenceable.h>
#include <String.h>


class ScreenshotInfo : public BReferenceable
{
public:
								ScreenshotInfo();
								ScreenshotInfo(const BString& code,
									int32 width, int32 height, int32 dataSize);
								ScreenshotInfo(const ScreenshotInfo& other);

			ScreenshotInfo&		operator=(const ScreenshotInfo& other);
			bool				operator==(const ScreenshotInfo& other) const;
			bool				operator!=(const ScreenshotInfo& other) const;

			const BString&		Code() const
									{ return fCode; }
			int32				Width() const
									{ return fWidth; }
			int32				Height() const
									{ return fHeight; }
			int32				DataSize() const
									{ return fDataSize; }
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// The data server (ServerSettings) that has the picture.
			const BString&		DataServer() const
									{ return fDataServer; }
			void				SetDataServer(const BString& value)
									{ fDataServer = value; }
			// The piece of the picture that a card shows, in its pixels;
			// not valid when the server names none. Whole: all of the
			// piece, otherwise it fills the place from its top.
			BRect				Part() const
									{ return fPart; }
			bool				PartWhole() const
									{ return fPartWhole; }
			void				SetPart(BRect part, bool whole)
									{ fPart = part; fPartWhole = whole; }
// SPDX-SnippetEnd

private:
			BString				fCode;
			int32				fWidth;
			int32				fHeight;
			int32				fDataSize;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			BString				fDataServer;
			BRect				fPart;
			bool				fPartWhole;
// SPDX-SnippetEnd
};


typedef BReference<ScreenshotInfo> ScreenshotInfoRef;


#endif // SCREENSHOT_INFO_H
