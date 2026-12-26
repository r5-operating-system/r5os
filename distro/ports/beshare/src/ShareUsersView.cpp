/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#include <string.h>
#include <interface/ToolTip.h>

#include "ShareUsersView.h"
#include "RemoteUserItem.h"

namespace beshare {


ShareUsersView::ShareUsersView(const char* name)
	:
	BSummaryListView(name, B_MULTIPLE_SELECTION_LIST)
{
	// empty
}


RemoteUserItem*
ShareUsersView::UserAt(int32 index) const
{
	return dynamic_cast<RemoteUserItem*>(ItemAt(index));
}


bool
ShareUsersView::GetToolTipAt(BPoint point, BToolTip** retTip)
{
	RemoteUserItem* item = UserAt(IndexOf(point));
	if (item == NULL)
		return false;

	// SetToolTip() makes the tip once and changes its text after that.
	SetToolTip(item->GetToolTipText()());
	BToolTip* tip = ToolTip();
	*retTip = tip;
	return tip != NULL;
}


static int
CompareUsers(const RemoteUserItem* u1, const RemoteUserItem* u2)
{
	int ret = strcasecmp(u1->GetDisplayHandle(), u2->GetDisplayHandle());
	return ret != 0 ? ret : atoi(u1->GetSessionID()) - atoi(u2->GetSessionID());
}


int32
ShareUsersView::FindPlaceFor(const RemoteUserItem* item) const
{
	int32 low = 0, high = CountItems();
	while (low < high) {
		int32 middle = (low + high) / 2;
		if (CompareUsers(UserAt(middle), item) <= 0)
			low = middle + 1;
		else
			high = middle;
	}
	return low;
}


void
ShareUsersView::AddUser(RemoteUserItem* item)
{
	AddItem(item, FindPlaceFor(item));
}


void
ShareUsersView::RefreshUser(RemoteUserItem* item)
{
	int32 index = IndexOf(item);
	if (index < 0)
		return;

	const bool isBeforePrevious = index > 0 && CompareUsers(UserAt(index - 1), item) > 0;
	const bool isAfterNext = index + 1 < CountItems()
		&& CompareUsers(item, UserAt(index + 1)) > 0;
	if (isBeforePrevious || isAfterNext) {
		bool selected = item->IsSelected();
		RemoveItem(index);
		index = FindPlaceFor(item);
		AddItem(item, index);
		if (selected)
			Select(index, true);
	} else
		InvalidateItem(index);
}


} // namespace beshare
