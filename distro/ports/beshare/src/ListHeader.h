/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef LIST_HEADER_H
#define LIST_HEADER_H

#include <interface/GroupView.h>
#include <interface/StringView.h>

#include "BeShareNameSpace.h"

namespace beshare {

/* The line above a list: what is in it, and how many. */
class ListHeader : public BGroupView {
public:
	ListHeader(const char* title);

	virtual void AttachedToWindow();
	virtual void MessageReceived(BMessage* msg);

	void SetCount(int32 count);

private:
	void UpdateColors();

	BStringView* fTitle;
	BStringView* fCount;
};

} // namespace beshare

#endif
