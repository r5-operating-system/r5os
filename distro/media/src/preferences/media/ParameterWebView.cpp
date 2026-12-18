/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BMediaTheme::ViewFor() only makes a view for a whole web: a BTabView with
 * a scroll view round each group, and the theme lays a group out in columns
 * with a divider between its subgroups. Here each control comes from
 * DefaultMediaTheme::MakeParameterView() (R5's DefaultMediaTheme.h), so it
 * is the theme's own control that follows the hardware, and the rows are
 * R5's: a group's own controls one per row, a subgroup in one row named
 * after it. A gain stands as a horizontal slider.
 */


#include "ParameterWebView.h"

#include <ChannelSlider.h>
#include <CheckBox.h>
#include <GridLayout.h>
#include <GridView.h>
#include <LayoutBuilder.h>
#include <OptionPopUp.h>
#include <ParameterWeb.h>
#include <SegmentedControl.h>
#include <Slider.h>
#include <SpaceLayoutItem.h>
#include <StringView.h>
#include <TextControl.h>

#include <math.h>
#include <string.h>

#include <DefaultMediaTheme.h>


static const uint32 kMsgGroupTab = 'pwTb';


static bool
is_shown(BParameter& parameter)
{
	return (parameter.Flags() & B_HIDDEN_PARAMETER) == 0
		&& parameter.Type() != BParameter::B_NULL_PARAMETER;
}


// Whether a group, or one of its subgroups, has a control to show.
static bool
has_controls(BParameterGroup& group)
{
	if ((group.Flags() & B_HIDDEN_PARAMETER) != 0)
		return false;
	for (int32 i = 0; i < group.CountParameters(); i++) {
		BParameter* parameter = group.ParameterAt(i);
		if (parameter != NULL && is_shown(*parameter))
			return true;
	}
	for (int32 i = 0; i < group.CountGroups(); i++) {
		BParameterGroup* sub = group.GroupAt(i);
		if (sub != NULL && has_controls(*sub))
			return true;
	}
	return false;
}


// The label moves to the row's label column; a check box keeps its own.
// Returns whether the control should take the row's free width.
static bool
take_label(BView* view)
{
	if (BChannelSlider* slider = dynamic_cast<BChannelSlider*>(view)) {
		slider->SetOrientation(B_HORIZONTAL);
		slider->SetLabel(NULL);
		return true;
	}
	if (BSlider* slider = dynamic_cast<BSlider*>(view)) {
		slider->SetLabel(NULL);
		return true;
	}
	if (BOptionPopUp* popUp = dynamic_cast<BOptionPopUp*>(view)) {
		popUp->SetLabel("");
		return false;
	}
	if (BTextControl* text = dynamic_cast<BTextControl*>(view)) {
		text->SetLabel(NULL);
		return true;
	}
	return false;
}


ParameterWebView::ParameterWebView(BParameterWeb* web, const char* shownGroup)
	:
	BGroupView("parameters", B_VERTICAL, B_USE_DEFAULT_SPACING),
	fWeb(web),
	fCount(0),
	fShown(-1),
	fLabelWidth(0),
	fTabs(NULL),
	fHolder(NULL),
	fGrid(NULL)
{
	int32 shown = 0;
	for (int32 i = 0; web != NULL && i < web->CountGroups()
			&& fCount < (int32)B_COUNT_OF(fGroups); i++) {
		BParameterGroup* group = web->GroupAt(i);
		if (group == NULL || !has_controls(*group))
			continue;
		if (shownGroup != NULL && strcmp(group->Name(), shownGroup) == 0)
			shown = fCount;
		fGroups[fCount++] = group;
	}
	if (fCount == 0)
		return;

	fHolder = new BGroupView("group", B_VERTICAL, 0);
	if (fCount > 1) {
		fTabs = new BAppearanceKit::BSegmentedControl("groups",
			new BMessage(kMsgGroupTab));
		for (int32 i = 0; i < fCount; i++)
			fTabs->AddSegment(fGroups[i]->Name());
		fTabs->SetEqualWidths(true);
		fTabs->SetValue(shown);
		BLayoutBuilder::Group<>(this)
			.AddGroup(B_HORIZONTAL, 0)
				.AddGlue()
				.Add(fTabs)
				.AddGlue()
				.End()
			.Add(fHolder);
	} else {
		BLayoutBuilder::Group<>(this)
			.Add(fHolder);
	}
	_ShowGroup(shown);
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
		_ShowGroup(fTabs->Value());
		return;
	}
	BGroupView::MessageReceived(message);
}


BString
ParameterWebView::ShownGroup() const
{
	if (fShown < 0 || fShown >= fCount)
		return BString();
	return fGroups[fShown]->Name();
}


float
ParameterWebView::LabelWidth() const
{
	return fLabelWidth;
}


void
ParameterWebView::SetLabelWidth(float width)
{
	if (width < fLabelWidth)
		return;
	fLabelWidth = width;
	if (fGrid != NULL)
		fGrid->SetMinColumnWidth(0, width);
}


void
ParameterWebView::_ShowGroup(int32 index)
{
	if (index < 0 || index >= fCount || index == fShown)
		return;
	fShown = index;

	// The controls of the group shown before go; the new group's are made,
	// so the view is as tall as the group on screen.
	while (BView* child = fHolder->ChildAt(0)) {
		child->RemoveSelf();
		delete child;
	}
	BGridView* grid = new BGridView(B_USE_DEFAULT_SPACING,
		B_USE_SMALL_SPACING);
	fGrid = grid->GridLayout();
	fGrid->SetColumnWeight(0, 0);
	fGrid->SetColumnWeight(1, 1);
	float labelWidth = fLabelWidth;
	fLabelWidth = 0;
	int32 row = 0;
	_AddRows(*fGroups[index], true, row);
	fHolder->GroupLayout()->AddView(grid);
	if (labelWidth > fLabelWidth)
		fLabelWidth = labelWidth;
	fGrid->SetMinColumnWidth(0, fLabelWidth);
}


void
ParameterWebView::_AddRows(BParameterGroup& group, bool top, int32& row)
{
	if ((group.Flags() & B_HIDDEN_PARAMETER) != 0)
		return;

	// The first null parameter names a subgroup, as the theme's title view
	// does.
	BString title(group.Name());
	BParameter* parameters[64];
	int32 count = 0;
	bool named = false;
	for (int32 i = 0; i < group.CountParameters(); i++) {
		BParameter* parameter = group.ParameterAt(i);
		if (parameter == NULL)
			continue;
		if (parameter->Type() == BParameter::B_NULL_PARAMETER) {
			if (!named && (parameter->Flags() & B_HIDDEN_PARAMETER) == 0) {
				title = parameter->Name();
				named = true;
			}
			continue;
		}
		if (is_shown(*parameter) && count < (int32)B_COUNT_OF(parameters))
			parameters[count++] = parameter;
	}

	BPrivate::DefaultMediaTheme theme;
	if (top) {
		// A group's own controls: one row each, named after the control.
		for (int32 i = 0; i < count; i++) {
			BView* control = theme.MakeParameterView(*parameters[i]);
			if (control == NULL)
				continue;
			bool isCheckBox = dynamic_cast<BCheckBox*>(control) != NULL;
			bool wide = take_label(control);
			BGroupView* cell = new BGroupView(B_HORIZONTAL, 0);
			BLayoutBuilder::Group<>(cell)
				.Add(control, wide ? 1 : 0);
			if (!wide)
				cell->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
			BString label;
			if (!isCheckBox)
				label << parameters[i]->Name() << ":";
			_AddRow(label, cell, row);
		}
	} else if (count > 0) {
		// A subgroup: its controls side by side in one row, named after it.
		BGroupView* cell = new BGroupView(B_HORIZONTAL, B_USE_DEFAULT_SPACING);
		bool anyWide = false;
		for (int32 i = 0; i < count; i++) {
			BView* control = theme.MakeParameterView(*parameters[i]);
			if (control == NULL)
				continue;
			bool wide = dynamic_cast<BCheckBox*>(control) == NULL
				? take_label(control) : false;
			anyWide |= wide;
			cell->GroupLayout()->AddView(control, wide ? 1 : 0);
		}
		if (!anyWide)
			cell->GroupLayout()->AddItem(BSpaceLayoutItem::CreateGlue());
		if (cell->CountChildren() == 0)
			delete cell;
		else {
			BString label(title);
			label << ":";
			_AddRow(label, cell, row);
		}
	}

	for (int32 i = 0; i < group.CountGroups(); i++) {
		BParameterGroup* sub = group.GroupAt(i);
		if (sub != NULL)
			_AddRows(*sub, false, row);
	}
}


void
ParameterWebView::_AddRow(const char* label, BView* controls, int32& row)
{
	BStringView* labelView = new BStringView("label", label);
	labelView->SetExplicitAlignment(BAlignment(B_ALIGN_LEFT,
		B_ALIGN_VERTICAL_CENTER));
	float width = ceilf(labelView->StringWidth(label));
	if (width > fLabelWidth)
		fLabelWidth = width;
	fGrid->AddView(labelView, 0, row);
	fGrid->AddView(controls, 1, row);
	row++;
}
