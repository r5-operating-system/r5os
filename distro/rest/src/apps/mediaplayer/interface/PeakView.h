/*
 * Copyright (C) 1998-1999 Be Incorporated. All rights reseved.
 * Distributed under the terms of the Be Sample Code license.
 *
 * Copyright (C) 2001-2008 Stephan Aßmus. All rights reserved.
 * Distributed under the terms of the MIT license.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */

/*----------------------------------------------------------
PURPOSE:
gui class for displaying stereo audio peak level info

FEATURES:
- uses a bitmap, but not a view accepting one, to redraw
without flickering.
- can be configured to use it's own message runner instead
of the windows current pulse (in case you have text views in
the window as well, which use a slow pulse for cursor blinking)
- if used with own message runner, refresh delay is configurable
- can be used in a dynamic liblayout gui

USAGE:
To display the peak level of your streaming audio, just
calculate the local maximum of both channels within your
audio buffer and call SetMax() once for every buffer. The
PeakView will take care of the rest.
min = 0.0
max = 1.0
----------------------------------------------------------*/
#ifndef PEAK_VIEW_H
#define PEAK_VIEW_H


#include <View.h>

class BMessageRunner;

class PeakView : public BView {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
								PeakView(const char* name,
									bool useGlobalPulse = true);
	virtual						~PeakView();

			void				SetScale(float scale);
// SPDX-SnippetEnd

	// BView interface
	virtual	void				MessageReceived(BMessage* message);
	virtual	void				AttachedToWindow();
	virtual	void				DetachedFromWindow();
	virtual	void				MouseDown(BPoint where);
	virtual	void				Draw(BRect area);
	virtual	void				Pulse();
	virtual	BSize				MinSize();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	BSize				MaxSize();
	virtual	BSize				PreferredSize();
// SPDX-SnippetEnd

	// PeakView
			bool				IsValid() const;
			void				SetPeakRefreshDelay(bigtime_t delay);
			void				SetPeakNotificationWhat(uint32 what);

			void				SetChannelCount(uint32 count);
			void				SetMax(float max, uint32 channel);

private:
			bool				fUseGlobalPulse;
			bool				fPeakLocked;

			bigtime_t			fRefreshDelay;
			BMessageRunner*		fPulse;

			struct ChannelInfo {
				float			current_max;
				float			last_max;
				bigtime_t		last_overshot_time;
			};

			ChannelInfo*		fChannelInfos;
			uint32				fChannelCount;
			bool				fGotData;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			float				fScale;
// SPDX-SnippetEnd

			uint32				fPeakNotificationWhat;
};

#endif // PEAK_VIEW_H
