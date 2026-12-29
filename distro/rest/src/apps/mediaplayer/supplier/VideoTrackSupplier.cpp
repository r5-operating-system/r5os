/*
 * Copyright 2007, Haiku. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus <superstippi@gmx.de>
 */
#include "VideoTrackSupplier.h"


VideoTrackSupplier::VideoTrackSupplier()
{
}


VideoTrackSupplier::~VideoTrackSupplier()
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
VideoTrackSupplier::ReadPicture(BGraphicsKit::BVideoPicture& picture,
	bigtime_t* performanceTime)
{
	return B_NOT_SUPPORTED;
}
// SPDX-SnippetEnd
