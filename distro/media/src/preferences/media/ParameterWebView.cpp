/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BMediaTheme::ViewFor() only makes a view for a whole web: a BTabView with
 * a scroll view round each group. The media theme's view of one group is
 * DefaultMediaTheme::MakeGroupView() (R5's DefaultMediaTheme.h), so the
 * controls are the theme's own, only the tabs are R5's.
 */


#include "ParameterWebView.h"

#include <CardLayout.h>
#include <LayoutBuilder.h>
#include <ParameterWeb.h>
#include <SegmentedControl.h>

#include <DefaultMediaTheme.h>


static const uint32 kMsgGroupTab = 'pwTb';


ParameterWebView::ParameterWebView(BParameterWeb* web, const char* shownGroup)
	:
	BGroupView("parameters", B_VERTICAL, B_USE_SMALL_SPACING),
	fTabs(NULL),
	fCards(NULL),
	fCount(0),
	fEmpty(true)
{
	BPrivate::DefaultMediaTheme theme;
	BView* views[32];
	for (int32 i = 0; web != NULL && i < web->CountGroups()
			&& fCount < (int32)B_COUNT_OF(views); i++) {
		BParameterGroup* group = web->GroupAt(i);
		if (group == NULL)
			continue;
		BView* view = theme.MakeGroupView(*group);
		if (view == NULL)
			continue;
		views[fCount] = view;
		fNames[fCount] = group->Name();
		fCount++;
	}
	fEmpty = fCount == 0;
	if (fCount == 0)
		return;
	if (fCount == 1) {
		BLayoutBuilder::Group<>(this)
			.Add(views[0], 1);
		return;
	}

	fTabs = new BAppearanceKit::BSegmentedControl("groups",
		new BMessage(kMsgGroupTab));
	BView* cards = new BView("cards", 0);
	fCards = new BCardLayout();
	cards->SetLayout(fCards);
	int32 shown = 0;
	for (int32 i = 0; i < fCount; i++) {
		fTabs->AddSegment(fNames[i].String());
		fCards->AddView(views[i]);
		if (shownGroup != NULL && fNames[i] == shownGroup)
			shown = i;
	}
	fTabs->SetEqualWidths(true);
	fTabs->SetValue(shown);
	fCards->SetVisibleItem(shown);
	BLayoutBuilder::Group<>(this)
		.AddGroup(B_HORIZONTAL, 0)
			.AddGlue()
			.Add(fTabs)
			.AddGlue()
			.End()
		.Add(cards, 1);
}


void
ParameterWebView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	if (fTabs != NULL)
		fTabs->SetTarget(this);
}


void
ParameterWebView::MessageReceived(BMessage* message)
{
	if (message->what == kMsgGroupTab && fTabs != NULL) {
		fCards->SetVisibleItem(fTabs->Value());
		return;
	}
	BGroupView::MessageReceived(message);
}


BString
ParameterWebView::ShownGroup() const
{
	if (fCount == 0)
		return BString();
	if (fTabs == NULL)
		return fNames[0];
	return fNames[fTabs->Value()];
}
