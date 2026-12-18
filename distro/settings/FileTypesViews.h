/*
 * Copyright 2006-2010, Axel Dörfler, axeld@pinc-software.de.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// The icon view, the extension list and the attribute edits of Haiku's
// FileTypesWindow.cpp (src/preferences/filetypes), taken out of that window
// for the File types page of Settings (issue #5677). The classes are
// Haiku's; remove_attribute() and move_up_attribute() are the bodies of the
// window's "Remove" and "Move up" for the extra attributes.
#ifndef FILE_TYPES_VIEWS_H
#define FILE_TYPES_VIEWS_H


#include <Mime.h>
#include <Size.h>

#include "DropTargetListView.h"
#include "IconView.h"


status_t remove_attribute(BMimeType& type, int32 index);
status_t move_up_attribute(BMimeType& type, int32 index);
// SPDX-SnippetEnd


class TypeIconView : public IconView {
	typedef IconView _inherited;

	public:
		TypeIconView(const char* name);
		virtual ~TypeIconView();

		virtual void Draw(BRect updateRect);
		virtual void GetPreferredSize(float* _width, float* _height);

	protected:
		virtual BRect BitmapRect() const;
};


class ExtensionListView : public DropTargetListView {
	public:
		ExtensionListView(const char* name,
			list_view_type type = B_SINGLE_SELECTION_LIST,
			uint32 flags = B_WILL_DRAW | B_FRAME_EVENTS | B_NAVIGABLE);
		virtual ~ExtensionListView();

		virtual	BSize MinSize();

		virtual void MessageReceived(BMessage* message);
		virtual bool AcceptsDrag(const BMessage* message);

		void SetType(BMimeType* type);

	private:
		BMimeType	fType;
		BSize		fMinSize;
};


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#endif	// FILE_TYPES_VIEWS_H
// SPDX-SnippetEnd
