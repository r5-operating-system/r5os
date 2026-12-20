/*
 * Copyright 2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "ScreenshotCoordinate.h"

#include "Logger.h"


static const char* const kKeyCode = "code";
static const char* const kKeyWidth = "width";
static const char* const kKeyHeight = "height";
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
static const char* const kKeyDataServer = "dataServer";
// SPDX-SnippetEnd


ScreenshotCoordinate::ScreenshotCoordinate()
	:
	fCode(""),
	fWidth(0),
	fHeight(0)
{
}


ScreenshotCoordinate::ScreenshotCoordinate(const ScreenshotCoordinate& other)
	:
	fCode(other.fCode),
	fWidth(other.fWidth),
	fHeight(other.fHeight)
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fDataServer = other.fDataServer;
// SPDX-SnippetEnd
}


ScreenshotCoordinate::ScreenshotCoordinate(const BMessage* from)
{
	if (from->FindString(kKeyCode, &fCode) != B_OK)
		HDERROR("expected key [%s] in the message data", kKeyCode);
	if (from->FindUInt32(kKeyWidth, &fWidth) != B_OK)
		HDERROR("expected key [%s] in the message data", kKeyWidth);
	if (from->FindUInt32(kKeyHeight, &fHeight) != B_OK)
		HDERROR("expected key [%s] in the message data", kKeyHeight);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// Optional: a coordinate without it is on Haiku's server.
	if (from->FindString(kKeyDataServer, &fDataServer) != B_OK)
		fDataServer.Truncate(0);
// SPDX-SnippetEnd
}


ScreenshotCoordinate::ScreenshotCoordinate(BString code, uint32 width, uint32 height)
	:
	fCode(code),
	fWidth(width),
	fHeight(height)
{
}


ScreenshotCoordinate::~ScreenshotCoordinate()
{
}


const BString
ScreenshotCoordinate::Code() const
{
	return fCode;
}


uint32
ScreenshotCoordinate::Width() const
{
	return fWidth;
}


uint32
ScreenshotCoordinate::Height() const
{
	return fHeight;
}


// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
const BString
ScreenshotCoordinate::DataServer() const
{
	return fDataServer;
}


void
ScreenshotCoordinate::SetDataServer(const BString& value)
{
	fDataServer = value;
}
// SPDX-SnippetEnd


bool
ScreenshotCoordinate::IsValid() const
{
	return !fCode.IsEmpty() && fWidth > 0 && fHeight > 0;
}


ScreenshotCoordinate&
ScreenshotCoordinate::operator=(const ScreenshotCoordinate& other)
{
	fCode = other.fCode;
	fHeight = other.fHeight;
	fWidth = other.fWidth;
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	fDataServer = other.fDataServer;
// SPDX-SnippetEnd
	return *this;
}


bool
ScreenshotCoordinate::operator==(const ScreenshotCoordinate& other) const
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	return fCode == other.fCode && fHeight == other.fHeight && fWidth == other.fWidth
		&& fDataServer == other.fDataServer;
// SPDX-SnippetEnd
}


bool
ScreenshotCoordinate::operator!=(const ScreenshotCoordinate& other) const
{
	return !(*this == other);
}


const BString
ScreenshotCoordinate::Key() const
{
	BString result;
	result.SetToFormat("%s_%" B_PRIu32 "x%" B_PRIu32, fCode.String(), fWidth, fHeight);
	return result;
}


const BString
ScreenshotCoordinate::CacheFilename() const
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (!fDataServer.IsEmpty())
		return BString() << fDataServer << "_" << Key() << ".png";
// SPDX-SnippetEnd
	return BString() << Key() << ".png";
}


status_t
ScreenshotCoordinate::Archive(BMessage* into, bool deep) const
{
	status_t result = B_OK;
	if (result == B_OK)
		result = into->AddString(kKeyCode, fCode);
	if (result == B_OK)
		result = into->AddUInt32(kKeyWidth, fWidth);
	if (result == B_OK)
		result = into->AddUInt32(kKeyHeight, fHeight);
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	if (result == B_OK && !fDataServer.IsEmpty())
		result = into->AddString(kKeyDataServer, fDataServer);
// SPDX-SnippetEnd
	return result;
}
