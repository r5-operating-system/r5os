/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Copyright 2008-2009, Pier Luigi Fiorini. All Rights Reserved.
 * Copyright 2004-2008, Michael Davidson. All Rights Reserved.
 * Copyright 2004-2007, Mikael Eiman. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _NOTIFICATION_VIEW_H
#define _NOTIFICATION_VIEW_H

#include <list>

#include <String.h>
#include <View.h>


class AppGroupView;
class BBitmap;
class BMessageRunner;
class BNotification;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class BStatusBar;
// SPDX-SnippetEnd

const uint32 kRemoveView = 'ReVi';
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
// The R5 look's animation step of a row (fade in, fade out, close up).
const uint32 kNotificationAnimate = 'r5na';
// SPDX-SnippetEnd


class NotificationView : public BView {
public:
								NotificationView(BNotification* notification, bigtime_t timeout,
									bool disableTimeout = false);
	virtual						~NotificationView();

	virtual	void 				AttachedToWindow();
	virtual	void 				MessageReceived(BMessage* message);
	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint point);

/*
	virtual	BSize				MinSize();
	virtual	BSize				MaxSize();
	virtual	BSize 				PreferredSize();
*/

	virtual	BHandler*			ResolveSpecifier(BMessage* msg, int32 index,
									BMessage* specifier, int32 form,
									const char* property);
	virtual	status_t			GetSupportedSuites(BMessage* msg);

			void 				SetText(float newMaxWidth = -1);
			void				SetPreviewModeOn(bool enabled);

			const char*			MessageID() const;
			int					ProgressPercent();

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	virtual	void				FrameResized(float width, float height);

			const char*			SourceSignature() const;
			bigtime_t			Timeout() const { return fTimeout; }
			// Gives the notification to the caller (an in-place update).
			BNotification*		DetachNotification();
			// A notification with the same MessageID: the new text, icon,
			// progress and timeout, in place, without an animation.
			void				Update(BNotification* notification,
									bigtime_t timeout);
			// The style changed (Classic or R5, the theme, the effects).
			void				ApplyStyle();
			// R5 with animations: fades in (a window already on screen).
			void				StartFadeIn();
			// R5 with animations: fades out, then closes up; then the
			// group removes it. False: remove it now.
			bool				StartRemove();
			bool				IsRemoving() const
									{ return fPhase == kPhaseFadeOut
										|| fPhase == kPhaseClose; }
			// The group's own fade (its × with other groups left).
			void				SetGroupAlpha(float alpha);
			// Every 30 seconds: the time on the title line.
			void				TimeChanged();
// SPDX-SnippetEnd

private:
			void				_CalculateSize();
			void				_DrawCloseButton(const BRect& updateRect);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			void				_SetIcon(const BBitmap* icon);
			void				_SetProgressBar();
			void				_SetTextR5(float width);
			void				_DrawR5(BRect updateRect);
			BRect				_CloseRectR5() const;
			BString				_TimeText() const;
			BString				_PercentText() const;
			void				_Animate();
			void				_StartRunner();
			float				_Alpha() const;

			enum {
				kPhaseStill = 0,
				kPhaseFadeIn,
				kPhaseFadeOut,
				kPhaseClose
			};
// SPDX-SnippetEnd

			struct LineInfo {
				BFont	font;
				BString	text;
				BPoint	location;
			};

			typedef std::list<LineInfo*> LineInfoList;

			BNotification*		fNotification;
			bigtime_t			fTimeout;
			int32				fIconSize;
			bool				fDisableTimeout;

			AppGroupView*		fGroupView;
			BMessageRunner*		fRunner;

			BBitmap*			fBitmap;
			LineInfoList		fLines;
			float				fHeight;
			rgb_color			fStripeColor;
			bool				fCloseClicked;
			bool				fPreviewModeOn;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BStatusBar*			fProgressBar;
			BRect				fTileRect;
			BRect				fBarRect;
			float				fTitleBaseline;
			float				fRowHeight;
			float				fLastWidth;
			bigtime_t			fArrived;
			int32				fPhase;
			bigtime_t			fPhaseStart;
			float				fCloseFrom;
			float				fGroupAlpha;
			BMessageRunner*		fAnimRunner;
// SPDX-SnippetEnd
};

#endif	// _NOTIFICATION_VIEW_H
