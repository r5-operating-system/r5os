/*
 * Copyright 2001-2008 Ingo Weinhold <ingo_weinhold@gmx.de>
 * Copyright 2001-2008 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT licensce.
 */
#include "VideoSupplier.h"


VideoSupplier::VideoSupplier()
	: fProcessingLatency(1000)
{
}


VideoSupplier::~VideoSupplier()
{
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
status_t
VideoSupplier::FillPicture(int64 startFrame,
	BGraphicsKit::BVideoPicture& picture, bool forceGeneration,
	bool& wasCached)
{
	return B_NOT_SUPPORTED;
}
// SPDX-SnippetEnd


void
VideoSupplier::DeleteCaches()
{
}
