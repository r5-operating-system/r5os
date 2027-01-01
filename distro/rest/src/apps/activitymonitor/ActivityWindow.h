/*
 * Copyright 2008-2009, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
#ifndef ACTIVITY_WINDOW_H
#define ACTIVITY_WINDOW_H


#include <Messenger.h>
#include <Window.h>

class BFile;
class BGroupLayout;
class BMenuItem;
class ActivityView;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class BButton;
class BCardLayout;
class BGridLayout;
class BMenuBar;
class OverviewView;
namespace BAppearanceKit {
	class BChromeView;
	class BSegmentedControl;
}
// SPDX-SnippetEnd



class ActivityWindow : public BWindow {
public:
						ActivityWindow();
	virtual				~ActivityWindow();

	virtual void		MessageReceived(BMessage* message);
	virtual bool		QuitRequested();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual void		Show();
	virtual void		Minimize(bool minimize);
// SPDX-SnippetEnd

			int32		ActivityViewCount() const;
			ActivityView* ActivityViewAt(int32 index) const;
			void		BroadcastToActivityViews(BMessage* message,
							BView* exceptToView = NULL);

			bigtime_t	RefreshInterval() const;
			bool		IsAlwaysOnTop() const;

private:
			status_t	_OpenSettings(BFile& file, uint32 mode);
			status_t	_LoadSettings(BMessage& settings);
			status_t	_SaveSettings();

			void		_AddDefaultView();
			void		_MessageDropped(BMessage *message);
			void		_SetAlwaysOnTop(bool alwaysOnTop);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// Every graph sits in a card; the cards fill two equal
			// columns (owner's choice 19).
			void		_AddCard(ActivityView* view);
			void		_PlaceCards();
			int32		_Rows(int32 cards) const;
			void		_AddFirstViews();
			// The pages Graphs and Overview.
			void		_ShowPage(int32 page);
			void		_UpdateOverview(bool minimized);
// SPDX-SnippetEnd

	BMenuItem*			fAlwaysOnTop;
#ifdef __HAIKU__
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BGridLayout*		fLayout;
	BMenuBar*			fMenuBar;
	BView*				fTop;
	BAppearanceKit::BChromeView* fPageBar;
	BAppearanceKit::BSegmentedControl* fPageControl;
	BButton*			fCopyButton;
	BView*				fPages;
	BCardLayout*		fPageLayout;
	OverviewView*		fOverview;
// SPDX-SnippetEnd
#endif
	BMessenger			fSettingsWindow;

};

static const uint32 kMsgRemoveView = 'rmvw';

#endif	// ACTIVITY_WINDOW_H
