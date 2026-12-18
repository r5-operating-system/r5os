/*
 * Copyright 2006, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's MimeTypeListView (src/preferences/filetypes) for the File types
// page of Settings (issue #5677), renamed FileTypeListView and FileTypeItem
// so it never meets Haiku's class: the list filters on a search text
// (SetFilter()) and a group shows a readable name (Text, Image, ...).
// SPDX-SnippetEnd


#include "IconView.h"
#include "FileTypeListView.h"

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Catalog.h>
// SPDX-SnippetEnd
#include <Bitmap.h>
#include <ControlLook.h>
#include <MessageRunner.h>

#include <strings.h>
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <string.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Settings: File types"
// SPDX-SnippetEnd


// TODO: lazy type collecting (super types only at startup)


const uint32 kMsgAddType = 'adtp';


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// R5: mimetype_is_application_signature() is Haiku's, from
// MimeTypeListView.cpp, which the File types add-on builds too (the
// Application type window lists types with it); one definition only.
// SPDX-SnippetEnd


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
/*!	The name a group shows: the supertype in words, translated. A group R5
	does not know shows its own description, else its type.
*/
static BString
group_name(BMimeType& type)
{
	struct Group {
		const char* supertype;
		const char* name;
	};
	static const Group kGroups[] = {
		{ "application", B_TRANSLATE_MARK("Application") },
		{ "audio", B_TRANSLATE_MARK("Audio") },
		{ "font", B_TRANSLATE_MARK("Font") },
		{ "image", B_TRANSLATE_MARK("Image") },
		{ "locale", B_TRANSLATE_MARK("Language") },
		{ "message", B_TRANSLATE_MARK("Message") },
		{ "model", B_TRANSLATE_MARK("3D model") },
		{ "multipart", B_TRANSLATE_MARK("Multipart") },
		{ "text", B_TRANSLATE_MARK("Text") },
		{ "video", B_TRANSLATE_MARK("Video") }
	};
	for (size_t i = 0; i < sizeof(kGroups) / sizeof(kGroups[0]); i++) {
		if (strcasecmp(type.Type(), kGroups[i].supertype) == 0)
			return B_TRANSLATE_NOCOLLECT(kGroups[i].name);
	}

	char description[B_MIME_TYPE_LENGTH];
	if (type.GetShortDescription(description) == B_OK && description[0] != '\0')
		return description;
	return type.Type();
}
// SPDX-SnippetEnd


//	#pragma mark -


FileTypeItem::FileTypeItem(BMimeType& type, bool showIcon, bool flat)
	: BStringItem(type.Type(), !flat && !type.IsSupertypeOnly() ? 1 : 0, false),
	fType(type.Type()),
	fFlat(flat),
	fShowIcon(showIcon)
{
	_SetTo(type);
}


FileTypeItem::FileTypeItem(const char* type, bool showIcon, bool flat)
	: BStringItem(type, !flat && strchr(type, '/') != NULL ? 1 : 0, false),
	fType(type),
	fFlat(flat),
	fShowIcon(showIcon)
{
	BMimeType mimeType(type);
	_SetTo(mimeType);
}


FileTypeItem::~FileTypeItem()
{
}


void
FileTypeItem::DrawItem(BView* owner, BRect frame, bool complete)
{
	BFont font;

	if (IsSupertypeOnly()) {
		owner->GetFont(&font);
		BFont boldFont(font);
		boldFont.SetFace(B_BOLD_FACE);
		owner->SetFont(&boldFont);
	}

	BRect rect = frame;
	if (fFlat) {
		// This is where the latch would be - yet can freely consider this
		// as an ugly hack
		rect.left -= 11.0f;
	}

	if (fShowIcon) {
		rgb_color lowColor = owner->LowColor();

		if (IsSelected() || complete) {
			if (IsSelected())
				owner->SetLowColor(ui_color(B_LIST_SELECTED_BACKGROUND_COLOR));

			owner->FillRect(rect, B_SOLID_LOW);
		}

		const BRect iconRect(BPoint(0, 0), be_control_look->ComposeIconSize(B_MINI_ICON));
		BBitmap bitmap(iconRect, B_RGBA32);
		BMimeType mimeType(fType.String());
		status_t status = icon_for_type(mimeType, bitmap, B_MINI_ICON);
		if (status < B_OK) {
			// get default generic/application icon
			BMimeType genericType(fApplicationMode
				? B_ELF_APP_MIME_TYPE : B_FILE_MIME_TYPE);
			status = icon_for_type(genericType, bitmap, B_MINI_ICON);
		}

		if (status == B_OK) {
			BPoint point(rect.left + 2.0f,
				rect.top + (rect.Height() - iconRect.Height()) / 2.0f);

			owner->SetDrawingMode(B_OP_ALPHA);
			owner->DrawBitmap(&bitmap, point);
		}

		owner->SetDrawingMode(B_OP_COPY);

		owner->MovePenTo(rect.left + iconRect.Width() + 8.0f, frame.top + fBaselineOffset);
		owner->DrawString(Text());

		owner->SetLowColor(lowColor);
	} else
		BStringItem::DrawItem(owner, rect, complete);

	if (IsSupertypeOnly())
		owner->SetFont(&font);
}


void
FileTypeItem::Update(BView* owner, const BFont* font)
{
	BStringItem::Update(owner, font);

	if (fShowIcon) {
		const BSize iconSize = be_control_look->ComposeIconSize(B_MINI_ICON);
		SetWidth(Width() + iconSize.Width() + 2.0f);

		if (Height() < (iconSize.Height() + 4.0f))
			SetHeight(iconSize.Height() + 4.0f);

		font_height fontHeight;
		font->GetHeight(&fontHeight);

		fBaselineOffset = fontHeight.ascent
			+ (Height() - ceilf(fontHeight.ascent + fontHeight.descent)) / 2.0f;
	}
}


void
FileTypeItem::_SetTo(BMimeType& type)
{
	fIsSupertype = type.IsSupertypeOnly();

	if (IsSupertypeOnly()) {
		// this is a super type
		fSupertype = type.Type();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		fDescription = group_name(type);
		SetText(fDescription.String());
// SPDX-SnippetEnd
		return;
	}

	const char* subType = strchr(type.Type(), '/');
	fSupertype.SetTo(type.Type(), subType - type.Type());
	fSubtype.SetTo(subType + 1);
		// omit the slash

	UpdateText();
}


void
FileTypeItem::UpdateText()
{
	if (IsSupertypeOnly())
		return;

	BMimeType type(fType.String());

	char description[B_MIME_TYPE_LENGTH];
	if (type.GetShortDescription(description) == B_OK)
		SetText(description);
	else
		SetText(Subtype());

	fDescription = Text();
}


void
FileTypeItem::AddSubtype()
{
	if (fSubtype == Text())
		return;

	BString text = Description();
	text.Append(" (");
	text.Append(fSubtype);
	text.Append(")");

	SetText(text.String());
}


void
FileTypeItem::ShowIcon(bool showIcon)
{
	fShowIcon = showIcon;
}


void
FileTypeItem::SetApplicationMode(bool applicationMode)
{
	fApplicationMode = applicationMode;
}


/*static*/
int
FileTypeItem::Compare(const BListItem* a, const BListItem* b)
{
	const FileTypeItem* typeA = dynamic_cast<const FileTypeItem*>(a);
	const FileTypeItem* typeB = dynamic_cast<const FileTypeItem*>(b);

	if (typeA != NULL && typeB != NULL) {
		int compare = strcasecmp(typeA->Supertype(), typeB->Supertype());
		if (compare != 0)
			return compare;
	}

	const BStringItem* stringA = dynamic_cast<const BStringItem*>(a);
	const BStringItem* stringB = dynamic_cast<const BStringItem*>(b);

	if (stringA != NULL && stringB != NULL)
		return strcasecmp(stringA->Text(), stringB->Text());

	return (int)(a - b);
}


/*static*/
int
FileTypeItem::CompareLabels(const BListItem* a, const BListItem* b)
{
	if (a->OutlineLevel() != b->OutlineLevel())
		return a->OutlineLevel() - b->OutlineLevel();

	const FileTypeItem* typeA = dynamic_cast<const FileTypeItem*>(a);
	const FileTypeItem* typeB = dynamic_cast<const FileTypeItem*>(b);

	if (typeA != NULL && typeB != NULL) {
		int compare = strcasecmp(typeA->Description(), typeB->Description());
		if (compare != 0)
			return compare;
	}

	const BStringItem* stringA = dynamic_cast<const BStringItem*>(a);
	const BStringItem* stringB = dynamic_cast<const BStringItem*>(b);

	if (stringA != NULL && stringB != NULL)
		return strcasecmp(stringA->Text(), stringB->Text());

	return (int)(a - b);
}


//	#pragma mark -


FileTypeListView::FileTypeListView(const char* name,
		const char* supertype, bool showIcons, bool applicationMode)
	: BOutlineListView(name, B_SINGLE_SELECTION_LIST),
	fSupertype(supertype),
	fShowIcons(showIcons),
	fApplicationMode(applicationMode)
{
}


FileTypeListView::~FileTypeListView()
{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// DetachedFromWindow() frees the items of an attached list; this frees
	// those of a list deleted while detached. Taken out first, without the
	// selection message DeselectAll() would send.
	BList items;
	for (int32 i = 0; i < FullListCountItems(); i++)
		items.AddItem(FullListItemAt(i));
	MakeEmpty();
	for (int32 i = 0; i < items.CountItems(); i++)
		delete static_cast<BListItem*>(items.ItemAt(i));
// SPDX-SnippetEnd
}


void
FileTypeListView::_CollectSubtypes(const char* supertype,
	FileTypeItem* supertypeItem)
{
	BMessage types;
	if (BMimeType::GetInstalledTypes(supertype, &types) != B_OK)
		return;

	const char* type;
	int32 index = 0;
	while (types.FindString("types", index++, &type) == B_OK) {
		BMimeType mimeType(type);

		bool isApp = mimetype_is_application_signature(mimeType);
		if (fApplicationMode ^ isApp)
			continue;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		if (!_Matches(mimeType))
			continue;
// SPDX-SnippetEnd

		FileTypeItem* typeItem = new FileTypeItem(mimeType, fShowIcons,
			supertypeItem == NULL);
		typeItem->SetApplicationMode(isApp);

		if (supertypeItem != NULL)
			AddUnder(typeItem, supertypeItem);
		else
			AddItem(typeItem);
	}
}


void
FileTypeListView::_CollectTypes()
{
	if (fSupertype.Type() != NULL) {
		// only show MIME types that belong to this supertype
		_CollectSubtypes(fSupertype.Type(), NULL);
	} else {
		BMessage superTypes;
		if (BMimeType::GetInstalledSupertypes(&superTypes) != B_OK)
			return;

		const char* supertype;
		int32 index = 0;
		while (superTypes.FindString("super_types", index++, &supertype)
			== B_OK) {
			FileTypeItem* supertypeItem = new FileTypeItem(supertype);
			AddItem(supertypeItem);

			_CollectSubtypes(supertype, supertypeItem);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
			// While searching, a group without a match goes, and a group
			// with one is unfolded.
			if (fFilter.Length() > 0) {
				if (CountItemsUnder(supertypeItem, true) == 0) {
					RemoveItem(supertypeItem);
					delete supertypeItem;
				} else
					Expand(supertypeItem);
			}
// SPDX-SnippetEnd
		}
	}

	_MakeTypesUnique();
}


void
FileTypeListView::_MakeTypesUnique(FileTypeItem* underItem)
{
	SortItemsUnder(underItem, underItem != NULL, &FileTypeItem::Compare);

	bool lastItemSame = false;
	FileTypeItem* last = NULL;

	int32 index = 0;
	uint32 level = 0;
	if (underItem != NULL) {
		index = FullListIndexOf(underItem) + 1;
		level = underItem->OutlineLevel() + 1;
	}

	for (; index < FullListCountItems(); index++) {
		FileTypeItem* item = dynamic_cast<FileTypeItem*>(FullListItemAt(index));
		if (item == NULL)
			continue;

		if (item->OutlineLevel() < level) {
			// left sub-tree
			break;
		}

		item->SetText(item->Description());

		if (last == NULL || FileTypeItem::CompareLabels(last, item)) {
			if (lastItemSame) {
				last->AddSubtype();
				if (Window())
					InvalidateItem(IndexOf(last));
			}

			lastItemSame = false;
			last = item;
			continue;
		}

		lastItemSame = true;
		last->AddSubtype();
		if (Window())
			InvalidateItem(IndexOf(last));
		last = item;
	}

	if (lastItemSame) {
		last->AddSubtype();
		if (Window())
			InvalidateItem(IndexOf(last));
	}
}


void
FileTypeListView::_AddNewType(const char* type)
{
	FileTypeItem* item = FindItem(type);

	BMimeType mimeType(type);
	bool isApp = mimetype_is_application_signature(mimeType);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// A type that does not match the search is not shown either.
	if (!_Matches(mimeType)) {
		if (item != NULL) {
			RemoveItem(item);
			delete item;
		}
		return;
	}
// SPDX-SnippetEnd
	if (fApplicationMode ^ isApp || !mimeType.IsInstalled()) {
		if (item != NULL) {
			// type doesn't belong here
			RemoveItem(item);
			delete item;
		}
		return;
	}

	if (item != NULL) {
		// for some reason, the type already exists
		return;
	}

	BMimeType superType;
	FileTypeItem* superItem = NULL;
	if (mimeType.GetSupertype(&superType) == B_OK)
		superItem = FindItem(superType.Type());

	item = new FileTypeItem(mimeType, fShowIcons, fSupertype.Type() != NULL);

	if (item->IsSupertypeOnly())
		item->ShowIcon(false);
	item->SetApplicationMode(isApp);

	if (superItem != NULL) {
		AddUnder(item, superItem);
		InvalidateItem(IndexOf(superItem));
			// the super item is not picked up from the class (ie. bug)
	} else
		AddItem(item);

	UpdateItem(item);

	if (!fSelectNewType.ICompare(mimeType.Type())) {
		SelectItem(item);
		fSelectNewType = "";
	}
}


void
FileTypeListView::AttachedToWindow()
{
	BOutlineListView::AttachedToWindow();

	BMimeType::StartWatching(this);
	_CollectTypes();
}


void
FileTypeListView::DetachedFromWindow()
{
	BOutlineListView::DetachedFromWindow();
	BMimeType::StopWatching(this);

	// free all items, they will be retrieved again in AttachedToWindow()

	for (int32 i = FullListCountItems(); i-- > 0;) {
		delete FullListItemAt(i);
	}
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	// R5: and the list forgets them, so a page shown again starts clean.
	MakeEmpty();
// SPDX-SnippetEnd
}


void
FileTypeListView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_META_MIME_CHANGED:
		{
			const char* type;
			int32 which;
			if (message->FindString("be:type", &type) != B_OK
				|| message->FindInt32("be:which", &which) != B_OK)
				break;

			switch (which) {
				case B_SHORT_DESCRIPTION_CHANGED:
				{
					// update label

					FileTypeItem* item = FindItem(type);
					if (item != NULL)
						UpdateItem(item);
					break;
				}
				case B_MIME_TYPE_CREATED:
				{
					// delay creation of new item a bit, until the type is fully installed

					BMessage addType(kMsgAddType);
					addType.AddString("type", type);

					if (BMessageRunner::StartSending(this, &addType, 200000ULL,
						1) != B_OK) {
						_AddNewType(type);
					}
					break;
				}
				case B_MIME_TYPE_DELETED:
				{
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
					// R5: Defaults on the File types page deletes only the
					// person's copy; the shipped type stays, so keep its item
					// and show the shipped description and icon.
					if (BMimeType(type).IsInstalled()) {
						FileTypeItem* shipped = FindItem(type);
						if (shipped != NULL)
							UpdateItem(shipped);
						break;
					}
// SPDX-SnippetEnd
					// delete item
					FileTypeItem* item = FindItem(type);
					if (item != NULL) {
						RemoveItem(item);
						delete item;
					}
					break;
				}
				case B_PREFERRED_APP_CHANGED:
				{
					// try to add or remove this type (changing the preferred
					// app might change visibility in our list)
					_AddNewType(type);

					// supposed to fall through
				}
				case B_ICON_CHANGED:
				// TODO: take B_ICON_FOR_TYPE_CHANGED into account, too
				{
					FileTypeItem* item = FindItem(type);
					if (item != NULL && fShowIcons) {
						// refresh item
						InvalidateItem(IndexOf(item));
					}
					break;
				}

				default:
					break;
			}
			break;
		}

		case kMsgAddType:
		{
			const char* type;
			if (message->FindString("type", &type) == B_OK)
				_AddNewType(type);
			break;
		}

		default:
			BOutlineListView::MessageReceived(message);
	}
}


/*!
	\brief This method makes sure a new MIME type will be selected.

	If it's not in the list yet, it will be selected as soon as it's
	added.
*/
void
FileTypeListView::SelectNewType(const char* type)
{
	if (SelectType(type))
		return;

	fSelectNewType = type;
}


bool
FileTypeListView::SelectType(const char* type)
{
	FileTypeItem* item = FindItem(type);
	if (item == NULL)
		return false;

	SelectItem(item);
	return true;
}


void
FileTypeListView::SelectItem(FileTypeItem* item)
{
	if (item == NULL) {
		Select(-1);
		return;
	}

	// Make sure the item is visible

	BListItem* superItem = item;
	while ((superItem = Superitem(superItem)) != NULL) {
		Expand(superItem);
	}

	// Select it, and make it visible

	int32 index = IndexOf(item);
	Select(index);
	ScrollToSelection();
}


FileTypeItem*
FileTypeListView::FindItem(const char* type)
{
	if (type == NULL)
		return NULL;

	for (int32 i = FullListCountItems(); i-- > 0;) {
		FileTypeItem* item = dynamic_cast<FileTypeItem*>(FullListItemAt(i));
		if (item == NULL)
			continue;

		if (!strcasecmp(item->Type(), type))
			return item;
	}

	return NULL;
}


void
FileTypeListView::UpdateItem(FileTypeItem* item)
{
	int32 selected = -1;
	if (IndexOf(item) == CurrentSelection())
		selected = CurrentSelection();

	item->UpdateText();
	_MakeTypesUnique(dynamic_cast<FileTypeItem*>(Superitem(item)));

	if (selected != -1) {
		int32 index = IndexOf(item);
		if (index != selected) {
			Select(index);
			ScrollToSelection();
		}
	}
	if (Window())
		InvalidateItem(IndexOf(item));
}


void
FileTypeListView::ShowIcons(bool showIcons)
{
	if (showIcons == fShowIcons)
		return;

	fShowIcons = showIcons;

	if (Window() == NULL)
		return;

	// update items

	BFont font;
	GetFont(&font);

	for (int32 i = FullListCountItems(); i-- > 0;) {
		FileTypeItem* item = dynamic_cast<FileTypeItem*>(FullListItemAt(i));
		if (item == NULL)
			continue;

		if (!item->IsSupertypeOnly())
			item->ShowIcon(showIcons);

		item->Update(this, &font);
	}

	FrameResized(Bounds().Width(), Bounds().Height());
		// update scroller

	Invalidate();
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
FileTypeListView::SetFilter(const char* filter)
{
	BString text(filter != NULL ? filter : "");
	text.Trim();
	// ".pdf" finds the extension pdf
	if (text.ByteAt(0) == '.')
		text.Remove(0, 1);
	if (text == fFilter)
		return;
	fFilter = text;

	if (Window() == NULL)
		return;

	// Keep the chosen type chosen when it is still in the list.
	BString selected;
	FileTypeItem* item = dynamic_cast<FileTypeItem*>(ItemAt(CurrentSelection()));
	if (item != NULL)
		selected = item->Type();

	_DeleteItems();
	_CollectTypes();

	if (selected.Length() > 0)
		SelectType(selected.String());
	if (CurrentSelection() < 0)
		ScrollTo(0, 0);
}


bool
FileTypeListView::_Matches(BMimeType& type) const
{
	if (fFilter.Length() == 0 || type.IsSupertypeOnly())
		return true;

	if (strcasestr(type.Type(), fFilter.String()) != NULL)
		return true;

	char description[B_MIME_TYPE_LENGTH];
	if (type.GetShortDescription(description) == B_OK
		&& strcasestr(description, fFilter.String()) != NULL) {
		return true;
	}

	BMessage extensions;
	if (type.GetFileExtensions(&extensions) != B_OK)
		return false;
	const char* extension;
	for (int32 i = 0; extensions.FindString("extensions", i, &extension) == B_OK;
			i++) {
		if (strcasestr(extension, fFilter.String()) != NULL)
			return true;
	}
	return false;
}


void
FileTypeListView::_DeleteItems()
{
	DeselectAll();
	for (int32 i = FullListCountItems(); i-- > 0;)
		delete FullListItemAt(i);
	MakeEmpty();
}
// SPDX-SnippetEnd
