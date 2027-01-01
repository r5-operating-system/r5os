/*
 * Copyright 2006-2010 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */


#include "SeekSlider.h"


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
SeekSlider::SeekSlider(const char* name, BMessage* message, BMessage* hoverMessage,
		int32 minValue, int32 maxValue)
	:
	BAppearanceKit::BThinSlider(name, NULL, minValue, maxValue),
	fHoverMessage(hoverMessage),
	fTracking(false),
	fLastTrackTime(0)
{
	SetModificationMessage(message);
}


SeekSlider::~SeekSlider()
{
	delete fHoverMessage;
}
// SPDX-SnippetEnd


status_t
SeekSlider::Invoke(BMessage* message)
{
	fLastTrackTime = system_time();
	return BSlider::Invoke(message);
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SeekSlider::MouseDown(BPoint where)
{
	if (IsEnabled())
		fTracking = true;
	BThinSlider::MouseDown(where);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SeekSlider::MouseUp(BPoint where)
{
	fTracking = false;
	BThinSlider::MouseUp(where);
}
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
SeekSlider::MouseMoved(BPoint point, uint32 transit, const BMessage* dragMessage)
{
	// No time tooltip while files are dragged over the window: it is about
	// the file playing now, not the ones being dropped
	// (Haiku ticket 20309, R5 #3945).
	if (dragMessage != NULL)
		HideToolTip();
	else if (fHoverMessage != NULL) {
		fHoverMessage->SetInt32("value", ValueForPoint(point));
		BControl::Invoke(fHoverMessage);
	}
	BThinSlider::MouseMoved(point, transit, dragMessage);
}
// SPDX-SnippetEnd


bool
SeekSlider::IsTracking() const
{
	if (fTracking)
		return true;
	return system_time() - fLastTrackTime < 250000;
}
