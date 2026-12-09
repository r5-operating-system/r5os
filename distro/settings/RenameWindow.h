/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 * The computer, on one page. Rename uses the hostname file the
 * system already reads.
 */
#ifndef R5_SETTINGS_RENAME_WINDOW_H
#define R5_SETTINGS_RENAME_WINDOW_H


#include <Messenger.h>
#include <String.h>
#include <Window.h>


class BStringView;
class BTextControl;


// The Rename window of Settings pages (Information: the computer's name;
// Printers: a printer). One text field, Cancel and Rename. On Rename the
// name is checked with check (NULL: not empty); a wrong one shows rule under
// the field. A good one goes to target as what with "name" and "old name".
typedef bool (*rename_check)(const char* name);

// The check for the computer's name (Information, Discovery): letters,
// digits and '-', at most 63, not starting or ending with '-'.
bool rename_host_name_ok(const char* name);


class RenameWindow : public BWindow {
public:
								RenameWindow(const char* name,
									const BMessenger& target, uint32 what,
									rename_check check, const char* rule);
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_Submit();

			BTextControl*		fName;
			BStringView*		fError;
			BMessenger			fTarget;
			uint32				fWhat;
			rename_check		fCheck;
			BString				fRule;
			BString				fOldName;
};


#endif	// R5_SETTINGS_RENAME_WINDOW_H
