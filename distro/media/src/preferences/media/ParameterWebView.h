/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The controls of a parameter web in Media (issue #5680): each top group,
 * drawn by the media theme, under a segmented control, as the tabs of the
 * Tracker page in Settings. The groups take the height they are given; there
 * is no scroll view. The web must outlive the view.
 */
#ifndef PARAMETER_WEB_VIEW_H
#define PARAMETER_WEB_VIEW_H


#include <GroupView.h>
#include <String.h>


class BCardLayout;
class BParameterWeb;

namespace BAppearanceKit {
	class BSegmentedControl;
}


class ParameterWebView : public BGroupView {
public:
								// shownGroup: the name of the group to show
								// first, or NULL for the first one.
								ParameterWebView(BParameterWeb* web,
									const char* shownGroup = NULL);

	virtual	void				AttachedToWindow();
	virtual	void				MessageReceived(BMessage* message);

			// No group had a view: the web has no visible controls.
			bool				IsEmpty() const { return fEmpty; }
			// The name of the group that is shown.
			BString				ShownGroup() const;

private:
			BAppearanceKit::BSegmentedControl* fTabs;
			BCardLayout*		fCards;
			BString				fNames[32];
			int32				fCount;
			bool				fEmpty;
};


#endif	// PARAMETER_WEB_VIEW_H
