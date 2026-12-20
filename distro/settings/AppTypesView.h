/*
 * Copyright 2006, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's ApplicationTypesWindow (src/preferences/filetypes) as the Apps tab
// of the File types page of Settings (owner, 18 Dec 2026, #5677): the same
// list, information and buttons in a view. Edit… opens FileTypes'
// Application type window inside Settings.
// SPDX-SnippetEnd
#ifndef APP_TYPES_VIEW_H
#define APP_TYPES_VIEW_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <GroupView.h>
#include <Mime.h>

class BButton;
class BGridLayout;
class BTextView;

class FileTypeListView;
class StringView;


class AppTypesView : public BGroupView {
	public:
		AppTypesView();
		virtual ~AppTypesView();

		virtual void AttachedToWindow();
		virtual void DetachedFromWindow();
		virtual void MessageReceived(BMessage* message);

		float LabelWidth() const;
		void SetLabelWidth(float width);

	private:
		void _SetType(BMimeType* type, int32 forceUpdate = 0);
		void _RemoveUninstalled();
		void _OpenApplicationType(const entry_ref& ref);

	private:
		BMimeType		fCurrentType;

		FileTypeListView* fTypeListView;
		BButton*		fRemoveButton;

		StringView*		fNameView;
		StringView*		fSignatureView;
		StringView*		fPathView;

		StringView*		fVersionView;
		StringView*		fDescriptionLabel;
		BTextView*		fDescriptionView;

		BButton*		fTrackerButton;
		BButton*		fLaunchButton;
		BButton*		fEditButton;

		BGridLayout*	fInfoGrid;
};


// Adds the list column and the information column of a File types page tab
// to its horizontal group, split 4:6 by weight above one minimum width each,
// so both tabs have the same columns and neither is wider than the page.
void file_types_add_columns(BGroupView* tab, BView* left, BView* right);
// SPDX-SnippetEnd

#endif	// APP_TYPES_VIEW_H
