/*
 * Copyright 2006-2009 Stephan Aßmus <superstippi@gmx.de>
 * All rights reserved. Distributed under the terms of the MIT License.
 */
#ifndef SEEK_SLIDER_H
#define SEEK_SLIDER_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ThinSlider.h>
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class SeekSlider : public BAppearanceKit::BThinSlider {
public:
								SeekSlider(const char* name, BMessage* message,
									BMessage* hoverMessage, int32 minValue, int32 maxValue);

	virtual						~SeekSlider();

	// BSlider interface
	virtual	status_t			Invoke(BMessage* message);
	virtual	void				MouseDown(BPoint where);
	virtual	void				MouseUp(BPoint where);
	virtual	void				MouseMoved(BPoint point, uint32 transit,
									const BMessage* dragMessage);
	// SeekSlider
			bool				IsTracking() const;

private:
			BMessage*			fHoverMessage;

			bool				fTracking;
			bigtime_t			fLastTrackTime;
};
// SPDX-SnippetEnd


#endif	//SEEK_SLIDER_H
