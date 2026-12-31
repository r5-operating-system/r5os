/*
 * Copyright 2006-2010, Haiku.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		Stephan Aßmus <superstippi@gmx.de>
 */
#ifndef VOLUME_SLIDER_H
#define VOLUME_SLIDER_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <ThinSlider.h>
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class VolumeSlider : public BAppearanceKit::BThinSlider {
// SPDX-SnippetEnd
public:
								VolumeSlider(const char* name,
									int32 minValue, int32 maxValue,
									int32 snapValue, BMessage* message = NULL);

	virtual						~VolumeSlider();

	// BSlider interface
	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);

	// VolumeSlider
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
			bool				IsTracking() const
									{ return BSlider::IsTracking(); }
	// SPDX-SnippetEnd
			void				SetMuted(bool mute);
			bool				IsMuted() const
									{ return fMuted; }

private:
			float				_PointForValue(int32 value) const;

private:
			bool				fMuted;

			int32				fSnapValue;
			bool				fSnapping;
			float				fMinSnap;
			float				fMaxSnap;
};

#endif	// VOLUME_SLIDER_H
