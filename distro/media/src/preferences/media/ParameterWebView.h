/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The controls of a parameter web in Media (issue #5680): the top groups
 * under a segmented control, as the tabs of the Tracker page in Settings,
 * and the shown group's controls in label and control rows. The controls
 * are the media theme's own; only the shown group is built, so the view is
 * as tall as that group. The web must outlive the view.
 */
#ifndef PARAMETER_WEB_VIEW_H
#define PARAMETER_WEB_VIEW_H


#include <GroupView.h>
#include <String.h>


class BGridLayout;
class BParameter;
class BParameterGroup;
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

			// No group has a control: the web has nothing to show.
			bool				IsEmpty() const { return fCount == 0; }
			// The name of the group that is shown.
			BString				ShownGroup() const;

			// The width of the label column. A page lines its own label
			// column up with it by giving both the larger width.
			float				LabelWidth() const;
			void				SetLabelWidth(float width);

private:
			void				_ShowGroup(int32 index);
			void				_AddRows(BParameterGroup& group, bool top,
									int32& row);
			void				_AddRow(const char* label, BView* controls,
									int32& row);

			BParameterWeb*		fWeb;
			BParameterGroup*	fGroups[32];
			int32				fCount;
			int32				fShown;
			float				fLabelWidth;
			BAppearanceKit::BSegmentedControl* fTabs;
			BGroupView*			fHolder;
			BGridLayout*		fGrid;
};


#endif	// PARAMETER_WEB_VIEW_H
