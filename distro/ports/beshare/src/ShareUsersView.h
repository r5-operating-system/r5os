/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef SHARE_USERS_VIEW_H
#define SHARE_USERS_VIEW_H

#include <SummaryListView.h>

#include "BeShareNameSpace.h"

namespace beshare {

class RemoteUserItem;

/* The list of people: one row of two lines for each, in order of name. */
class ShareUsersView : public BAppearanceKit::BSummaryListView {
public:
	ShareUsersView(const char* name);

	virtual bool GetToolTipAt(BPoint point, BToolTip** retTip);

	/* Adds (item) at its place.  The list does not own its items. */
	void AddUser(RemoteUserItem* item);

	/* Call this when (item) has changed: moves it when its name no longer
	 * fits between its neighbours, and draws it again.
	 */
	void RefreshUser(RemoteUserItem* item);

	RemoteUserItem* UserAt(int32 index) const;

private:
	int32 FindPlaceFor(const RemoteUserItem* item) const;
};

} // namespace beshare

#endif
