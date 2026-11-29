/*
 * Copyright 2010-2017, Haiku, Inc. All Rights Reserved.
 * Copyright 2008-2009, Pier Luigi Fiorini. All Rights Reserved.
 * Copyright 2004-2008, Michael Davidson. All Rights Reserved.
 * Copyright 2004-2007, Mikael Eiman. All Rights Reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef _APP_GROUP_VIEW_H
#define _APP_GROUP_VIEW_H

#include <vector>

#include <GroupView.h>
#include <Messenger.h>
#include <String.h>

class BGroupView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
class BBitmap;
class BMessageRunner;
// SPDX-SnippetEnd

class NotificationWindow;
class NotificationView;

typedef std::vector<NotificationView*> infoview_t;

class AppGroupView : public BGroupView {
public:
								AppGroupView(const BMessenger& messenger, const char* label);

	virtual	void				Draw(BRect updateRect);
	virtual	void				MouseDown(BPoint point);
	virtual	void				MessageReceived(BMessage* msg);

			bool				HasChildren();
			int32				ChildrenCount();

			void				AddInfo(NotificationView* view);
			void				SetPreviewModeOn(bool enabled);

			const BString&		Group() const;
			void				SetGroup(const char* group);

			void				DrawCloseButton(const BRect& updateRect);
			float				CloseButtonSize() const;

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
	virtual						~AppGroupView();

			// The style changed (Classic or R5, the theme, the effects).
			void				ApplyStyle();
			// Every 30 seconds: the times of the rows.
			void				TimeChanged();
			bool				IsClosing() const { return fClosing; }
			// The height the group takes now, in pixels: its header and
			// its rows, or what is left of it while it closes.
			float				WantedHeight();
			// One line for the syslog: the group and each row (debug
			// round of 29 Nov 2026, rows that dropped out).
			void				LogState(BString& out);

private:
			float				_HeaderSizeR5() const;
			void				_DrawR5(BRect updateRect);
			void				_LayoutButtonsR5();
			void				_Close();
			bool				_StartCloseR5();
			void				_AnimateClose();
			int32				_CountGroups() const;
// SPDX-SnippetEnd

private:
			BString				fLabel;
			BMessenger			fMessenger;
			infoview_t			fInfo;
			bool				fCollapsed;
			BRect				fCloseRect;
			BRect				fCollapseRect;
			float				fHeaderSize;
			bool				fCloseClicked;
			bool				fPreviewModeOn;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5OS Contributors
// SPDX-License-Identifier: MIT
			BString				fSignature;
			BBitmap*			fGlyph;
			bool				fClosing;
			bigtime_t			fCloseStart;
			float				fCloseFrom;
			BMessageRunner*		fAnimRunner;
// SPDX-SnippetEnd
};

#endif	// _APP_GROUP_VIEW_H
