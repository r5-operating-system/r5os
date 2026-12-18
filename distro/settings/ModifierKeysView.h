/*
 * Copyright 2011-2023 Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Authors:
 *		John Scipione, jscipione@gmail.com
 *		Jorge Acereda, jacereda@gmail.com
 */
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// Haiku's ModifierKeysWindow (src/preferences/keymap) as a view for the
// Special keys tab of the Keyboard page of Settings (issue #5674). It has no
// OK, Cancel or Revert button: a choice without duplicate keys is sent to
// the target at once, as kMsgUpdateModifierKeys (KeymapApplication.h), the
// message Haiku's window sent Keymap's window on OK.
#ifndef MODIFIER_KEYS_VIEW_H
#define MODIFIER_KEYS_VIEW_H


#include <GroupView.h>
#include <InterfaceDefs.h>
#include <Messenger.h>
// SPDX-SnippetEnd


class BButton;
class BMenuField;
class BPopUpMenu;
class StatusMenuField;


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
class ModifierKeysView : public BGroupView {
public:
									ModifierKeysView();
	virtual							~ModifierKeysView();

	virtual	void					AttachedToWindow();
	virtual	void					MessageReceived(BMessage* message);

			// The modifier keys of the keymap the page shows now.
			void					SetMap(const key_map& map);
			void					SetTarget(BMessenger target)
										{ fTarget = target; }
// SPDX-SnippetEnd

private:
			void					_CreateMenuField(BPopUpMenu** _menu, BMenuField** _field,
										uint32 key, const char* label);
			void					_MarkMenuItems();
			bool					_MarkMenuItem(const char*, BPopUpMenu*, uint32 l, uint32 r);
			const char*				_KeyToString(int32 key);
			int32					_KeyToKeyCode(int32 key, bool right = false);
			int32					_LastKey();
			void					_ValidateDuplicateKeys();
			void					_ValidateDuplicateKey(StatusMenuField*, uint32);
			uint32					_DuplicateKeys();
			void					_UpdateStatus();
			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			void					_Apply();
			// SPDX-SnippetEnd

			BPopUpMenu*				fCapsMenu;
			BPopUpMenu*				fShiftMenu;
			BPopUpMenu*				fControlMenu;
			BPopUpMenu*				fOptionMenu;
			BPopUpMenu*				fCommandMenu;

			StatusMenuField*		fCapsField;
			StatusMenuField*		fShiftField;
			StatusMenuField*		fControlField;
			StatusMenuField*		fOptionField;
			StatusMenuField*		fCommandField;

			key_map*				fCurrentMap;
			key_map*				fSavedMap;

			// SPDX-SnippetBegin
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// SPDX-License-Identifier: MIT
			BMessenger				fTarget;
			// SPDX-SnippetEnd
};


#endif	// MODIFIER_KEYS_VIEW_H
