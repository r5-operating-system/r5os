/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_SAVE_PANEL_H
#define WRITAN_SAVE_PANEL_H


#include <FilePanel.h>
#include <Handler.h>
#include <String.h>


class BMenuField;
class BPopUpMenu;


namespace Writan {


// The field of B_SAVE_REQUESTED that holds the format chosen in the panel's
// Format menu (a translator type, or R5_DOCUMENT_FORMAT).
extern const char* kSaveFormatField;


// Writan's Save as panel: Haiku's save panel with a Format menu beside the
// name, the way Icon-O-Matic's SavePanel adds one. The menu lists the
// formats a translator writes (and the R5 document, which Writan writes
// itself). Choosing one puts its extension on the name; the format goes
// with B_SAVE_REQUESTED in kSaveFormatField.
class SavePanel : public BFilePanel, public BHandler {
public:
								SavePanel(BMessenger* target);
	virtual						~SavePanel();

	// Marks \a format in the menu (the first format when it is not listed)
	// and puts its extension on the name. Locks the panel's window.
			void				SetFormat(uint32 format);
			uint32				Format() const;

	virtual	void				SendMessage(const BMessenger* target,
									BMessage* message);
	virtual	void				MessageReceived(BMessage* message);

private:
			void				_BuildMenu();
			void				_AdjustExtension();

			BPopUpMenu*			fFormatMenu;
			BMenuField*			fFormatField;
};


// The extension of a format Writan saves, without the dot; NULL for another
// format.
const char* save_format_extension(uint32 format);

// \a name with the extension of \a format: a known extension at its end is
// replaced, else the extension is added.
BString name_for_save_format(const char* name, uint32 format);


}	// namespace Writan


#endif	// WRITAN_SAVE_PANEL_H
