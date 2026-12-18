/*
 * Copyright 2006-2007, Axel Dörfler, axeld@pinc-software.de. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

/*
 * R5 Operating System modifications in this file are MIT, like the original
 * work. They are wrapped in SPDX-Snippet markers. The copyright and license
 * notice above still cover the original work.
 */
#ifndef ATTRIBUTE_WINDOW_H
#define ATTRIBUTE_WINDOW_H


#include "AttributeListView.h"

#include <Messenger.h>
#include <Mime.h>
#include <String.h>
#include <Window.h>

class BButton;
class BCheckBox;
class BMenu;
class BMenuField;
class BTextControl;

class FileTypesWindow;


class AttributeWindow : public BWindow {
	public:
		AttributeWindow(FileTypesWindow* target, BMimeType& type,
			AttributeItem* item);

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
		AttributeWindow(BHandler* target, BWindow* placeOver,
			BMimeType& type, AttributeItem* item);
// SPDX-SnippetEnd
		virtual ~AttributeWindow();

		virtual void MessageReceived(BMessage* message);
		virtual bool QuitRequested();

	private:
		type_code _CurrentType() const;
		BMenuItem* _DefaultDisplayAs() const;
		void _CheckDisplayAs();
		void _CheckAcceptable();
		AttributeItem* _NewItemFromCurrent();

	private:
		BMessenger		fTarget;
		BMimeType		fMimeType;
		AttributeItem	fAttribute;
		BTextControl*	fPublicNameControl;
		BTextControl*	fAttributeControl;
		BMenu*			fTypeMenu;
		BMenuField*		fDisplayAsMenuField;
		BMenuField*		fAlignmentMenuField;
		BCheckBox*		fVisibleCheckBox;
		BCheckBox*		fEditableCheckBox;
		BTextControl*	fSpecialControl;
		BTextControl*	fWidthControl;
		BButton*		fAcceptButton;
};

#endif	// ATTRIBUTE_WINDOW_H
