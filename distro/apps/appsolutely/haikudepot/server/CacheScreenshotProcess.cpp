/*
 * Copyright 2023-2026, Andrew Lindesay <apl@lindesay.co.nz>.
 * All rights reserved. Distributed under the terms of the MIT License.
 */


#include "CacheScreenshotProcess.h"

#include <Catalog.h>

#include "Logger.h"
#include "Model.h"
#include "ServerHelper.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "CacheScreenshotProcess"


CacheScreenshotProcess::CacheScreenshotProcess(Model* model,
	const ScreenshotCoordinate& screenshotCoordinate)
	:
	fModel(model),
	fScreenshotCoordinate(screenshotCoordinate)
{
}


CacheScreenshotProcess::~CacheScreenshotProcess()
{
}


const char*
CacheScreenshotProcess::Name() const
{
	return "CacheScreenshotProcess";
}


const BString
CacheScreenshotProcess::Description()
{
	return B_TRANSLATE("Fetching screenshot");
}


status_t
CacheScreenshotProcess::RunInternal()
{
// SPDX-SnippetBegin
// SPDX-License-Identifier: MIT
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// one already on disk is reported without the network
	bool present = false;
	if (fModel->GetPackageScreenshotRepository()->HasCachedScreenshot(fScreenshotCoordinate,
			&present) == B_OK
		&& present) {
		return fModel->GetPackageScreenshotRepository()->CacheScreenshot(fScreenshotCoordinate);
	}
// SPDX-SnippetEnd

	if (!ServerHelper::IsNetworkAvailable()) {
		HDINFO("no network so will not cache screenshot");
		return B_OK;
	}

	return fModel->GetPackageScreenshotRepository()->CacheScreenshot(fScreenshotCoordinate);
}
