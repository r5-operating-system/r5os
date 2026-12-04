/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef QUILL_SETTINGS_WINDOW_H
#define QUILL_SETTINGS_WINDOW_H


#include <SettingsWindow.h>

#include "Preferences.h"


class BCheckBox;
class BMenuField;
class BTextControl;


namespace Quill {


// Quill settings (Command-comma), in the frame of R5's Settings: General
// (page size, units, the font of new documents) and Files (autosave). A
// change applies at once.
class QuillSettingsWindow : public BAppearanceKit::BSettingsWindow {
public:
								QuillSettingsWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Revert();
	virtual	void				Defaults();
	virtual	BBitmap*			PageIcon(const char* id, float side);

private:
			BView*				_GeneralPage();
			BView*				_FilesPage();
			void				_Show(const QuillPreferences& preferences);
			void				_Apply(const QuillPreferences& preferences);

			QuillPreferences	fOriginal;
			BMenuField*			fPaper;
			BMenuField*			fUnits;
			BMenuField*			fFont;
			BMenuField*			fSize;
			BCheckBox*			fAutosave;
			BTextControl*		fAuthor;
};


}	// namespace Quill


#endif	// QUILL_SETTINGS_WINDOW_H
