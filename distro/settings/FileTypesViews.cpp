/*
 * Copyright 2006-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// See FileTypesViews.h. Haiku's TypeIconView and ExtensionListView, word for
// word from FileTypesWindow.cpp, and the window's attribute edits as
// functions.


#include "FileTypesViews.h"

#include "ExtensionWindow.h"
#include "SettingsFont.h"

#include <Catalog.h>
#include <ControlLook.h>
#include <Entry.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <List.h>
#include <Locale.h>
#include <Message.h>

#include <stdlib.h>
#include <string.h>
// SPDX-SnippetEnd


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "FileTypes Window"


static const char* kAttributeNames[] = {
	"attr:public_name",
	"attr:name",
	"attr:type",
	"attr:editable",
	"attr:viewable",
	"attr:extra",
	"attr:alignment",
	"attr:width",
	"attr:display_as"
};


//	#pragma mark -


TypeIconView::TypeIconView(const char* name)
	: IconView(name)
{
	ShowEmptyFrame(false);
	SetIconSize((icon_size)48);
}


TypeIconView::~TypeIconView()
{
}


void
TypeIconView::Draw(BRect updateRect)
{
	if (!IsEnabled())
		return;

	IconView::Draw(updateRect);

	const char* text = NULL;

	switch (IconSource()) {
		case kNoIcon:
			text = B_TRANSLATE("no icon");
			break;
		case kApplicationIcon:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			text = B_TRANSLATE("(from the app)");
// SPDX-SnippetEnd
			break;
		case kSupertypeIcon:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			text = B_TRANSLATE("(from the group)");
// SPDX-SnippetEnd
			break;

		default:
			return;
	}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	SetHighColor(r5_settings_quiet_text());
// SPDX-SnippetEnd
	SetLowColor(ViewColor());

	font_height fontHeight;
	GetFontHeight(&fontHeight);

	const BRect bitmapRect = _inherited::BitmapRect();
	float y = fontHeight.ascent;
	if (IconSource() == kNoIcon) {
		// center text in the middle of the icon
		y += (bitmapRect.Height() - fontHeight.ascent - fontHeight.descent) / 2.0f;
	} else
		y += bitmapRect.Height() + 3.0f;

	DrawString(text, BPoint(ceilf((Bounds().Width() - StringWidth(text)) / 2.0f),
		ceilf(y)));
}


void
TypeIconView::GetPreferredSize(float* _width, float* _height)
{
	const BRect bitmapRect = _inherited::BitmapRect();

	if (_width) {
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		float a = StringWidth(B_TRANSLATE("(from the app)"));
		float b = StringWidth(B_TRANSLATE("(from the group)"));
// SPDX-SnippetEnd
		float width = max_c(a, b);
		if (width < bitmapRect.Width())
			width = bitmapRect.Width();

		*_width = ceilf(width);
	}

	if (_height) {
		font_height fontHeight;
		GetFontHeight(&fontHeight);

		*_height = bitmapRect.Height() + 3.0f + ceilf(fontHeight.ascent
			+ fontHeight.descent);
	}
}


BRect
TypeIconView::BitmapRect() const
{
	const BRect bitmapRect = _inherited::BitmapRect();

	if (IconSource() == kNoIcon) {
		// this also defines the drop target area
		font_height fontHeight;
		GetFontHeight(&fontHeight);

		float width = StringWidth(B_TRANSLATE("no icon")) + 8.0f;
		float height = ceilf(fontHeight.ascent + fontHeight.descent) + 6.0f;
		float x = (Bounds().Width() - width) / 2.0f;
		float y = ceilf((bitmapRect.Height() - fontHeight.ascent - fontHeight.descent)
			/ 2.0f) - 3.0f;

		return BRect(x, y, x + width, y + height);
	}

	float x = (Bounds().Width() - bitmapRect.Width()) / 2.0f;
	return BRect(x, 0.0f, x + bitmapRect.Width(), bitmapRect.Height());
}


//	#pragma mark -


ExtensionListView::ExtensionListView(const char* name,
		list_view_type type, uint32 flags)
	:
	DropTargetListView(name, type, flags)
{
}


ExtensionListView::~ExtensionListView()
{
}


BSize
ExtensionListView::MinSize()
{
	if (!fMinSize.IsWidthSet()) {
		BFont font;
		GetFont(&font);
		fMinSize.width = font.StringWidth(".mmmmm");

		font_height height;
		font.GetHeight(&height);
		fMinSize.height = (height.ascent + height.descent + height.leading) * 3;
	}

	return fMinSize;
}


void
ExtensionListView::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && AcceptsDrag(message)) {
		// create extension list
		BList list;
		entry_ref ref;
		for (int32 index = 0; message->FindRef("refs", index, &ref) == B_OK;
				index++) {
			const char* point = strchr(ref.name, '.');
			if (point != NULL && point[1])
				list.AddItem(strdup(++point));
		}

		merge_extensions(fType, list);

		// delete extension list
		for (int32 index = list.CountItems(); index-- > 0;) {
			free(list.ItemAt(index));
		}
	} else
		DropTargetListView::MessageReceived(message);
}


bool
ExtensionListView::AcceptsDrag(const BMessage* message)
{
	if (fType.Type() == NULL)
		return false;

	int32 count = 0;
	entry_ref ref;

	for (int32 index = 0; message->FindRef("refs", index, &ref) == B_OK;
			index++) {
		const char* point = strchr(ref.name, '.');
		if (point != NULL && point[1])
			count++;
	}

	return count > 0;
}


void
ExtensionListView::SetType(BMimeType* type)
{
	if (type != NULL)
		fType.SetTo(type->Type());
	else
		fType.Unset();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//	#pragma mark - attribute edits


/*!	FileTypesWindow's kMsgRemoveAttribute: removes the attribute at \a index
	from every field of the type's attribute info.
*/
status_t
remove_attribute(BMimeType& type, int32 index)
{
	BMessage attributes;
	status_t status = type.GetAttrInfo(&attributes);
	if (status != B_OK)
		return status;

	for (uint32 i = 0; i < sizeof(kAttributeNames) / sizeof(kAttributeNames[0]);
			i++) {
		attributes.RemoveData(kAttributeNames[i], index);
	}

	return type.SetAttrInfo(&attributes);
}


/*!	FileTypesWindow::_MoveUpAttributeIndex(): swaps the attribute at
	\a index with the one before it.
*/
status_t
move_up_attribute(BMimeType& type, int32 index)
{
	BMessage attributes;
	status_t status = type.GetAttrInfo(&attributes);
	if (status != B_OK)
		return status;

	// Iterate over all known attribute fields, and for each field,
	// iterate over all fields of the same name and build a copy
	// of the attributes message with the field at the given index swapped
	// with the previous field.
	BMessage resortedAttributes;
	for (uint32 i = 0; i < sizeof(kAttributeNames) / sizeof(kAttributeNames[0]);
			i++) {
		type_code fieldType;
		int32 count;
		bool isFixedSize;
		if (attributes.GetInfo(kAttributeNames[i], &fieldType, &count,
				&isFixedSize) != B_OK) {
			// Apparently the message does not contain this name,
			// so just ignore this attribute name.
			continue;
		}

		for (int32 j = 0; j < count; j++) {
			const void* data;
			ssize_t size;
			int32 originalIndex;
			if (j == index - 1)
				originalIndex = j + 1;
			else if (j == index)
				originalIndex = j - 1;
			else
				originalIndex = j;
			attributes.FindData(kAttributeNames[i], fieldType,
				originalIndex, &data, &size);
			if (j == 0) {
				resortedAttributes.AddData(kAttributeNames[i], fieldType,
					data, size, isFixedSize);
			} else {
				resortedAttributes.AddData(kAttributeNames[i], fieldType,
					data, size);
			}
		}
	}

	return type.SetAttrInfo(&resortedAttributes);
}
// SPDX-SnippetEnd
