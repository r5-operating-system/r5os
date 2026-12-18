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
#ifndef FILE_TYPE_LIST_VIEW_H
#define FILE_TYPE_LIST_VIEW_H


#include <Mime.h>
#include <OutlineListView.h>
#include <String.h>


class FileTypeItem : public BStringItem {
	public:
		FileTypeItem(BMimeType& type, bool showIcon = false, bool flat = false);
		FileTypeItem(const char* type, bool showIcon = false, bool flat = false);
		virtual ~FileTypeItem();

		virtual void DrawItem(BView* owner, BRect itemRect,
			bool drawEverything = false);
		virtual void Update(BView* owner, const BFont* font);

		const char* Type() const { return fType.String(); }
		const char* Subtype() const { return fSubtype.String(); }
		const char* Supertype() const { return fSupertype.String(); }
		const char* Description() const { return fDescription.String(); }
		bool IsSupertypeOnly() const { return fIsSupertype; }

		void UpdateText();
		void AddSubtype();

		void ShowIcon(bool showIcon);
		void SetApplicationMode(bool applicationMode);

		static int Compare(const BListItem* a, const BListItem* b);
		static int CompareLabels(const BListItem* a, const BListItem* b);

	private:
		void _SetTo(BMimeType& type);

		BString		fSupertype;
		BString		fSubtype;
		BString		fType;
		BString		fDescription;
		float		fBaselineOffset;
		bool		fIsSupertype;
		bool		fFlat;
		bool		fShowIcon;
		bool		fApplicationMode;
};

class FileTypeListView : public BOutlineListView {
	public:
		FileTypeListView(const char* name,
			const char* supertype = NULL, bool showIcons = false,
			bool applicationMode = false);
		virtual ~FileTypeListView();

		void SelectNewType(const char* type);
		bool SelectType(const char* type);

		void SelectItem(FileTypeItem* item);
		FileTypeItem* FindItem(const char* type);

		void UpdateItem(FileTypeItem* item);

		void ShowIcons(bool showIcons);
		bool IsShowingIcons() const { return fShowIcons; }

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		// Shows only the types whose description, type or an extension
		// holds the text (case ignored), with their groups unfolded. An
		// empty text shows every type again.
		void SetFilter(const char* filter);
		const char* Filter() const { return fFilter.String(); }
// SPDX-SnippetEnd

	protected:
		virtual void AttachedToWindow();
		virtual void DetachedFromWindow();

		virtual void MessageReceived(BMessage* message);

	private:
		void _CollectSubtypes(const char* supertype, FileTypeItem* supertypeItem);
		void _CollectTypes();
		void _MakeTypesUnique(FileTypeItem* underItem = NULL);
		void _AddNewType(const char* type);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		bool _Matches(BMimeType& type) const;
		void _DeleteItems();
// SPDX-SnippetEnd

		BMimeType	fSupertype;
		BString		fSelectNewType;
		bool		fShowIcons;
		bool		fApplicationMode;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		BString		fFilter;
// SPDX-SnippetEnd
};

extern bool mimetype_is_application_signature(BMimeType& type);

#endif	// FILE_TYPE_LIST_VIEW_H
