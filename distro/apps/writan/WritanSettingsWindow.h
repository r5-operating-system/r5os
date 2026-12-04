/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_SETTINGS_WINDOW_H
#define WRITAN_SETTINGS_WINDOW_H


#include <SettingsWindow.h>

#include "Preferences.h"


class BCheckBox;
class BMenuField;
class BTextControl;


namespace Writan {


// Writan settings (Command-comma), in the frame of R5's Settings: General
// (page size, units, the font of new documents) and Files (autosave). A
// change applies at once.
class WritanSettingsWindow : public BAppearanceKit::BSettingsWindow {
public:
								WritanSettingsWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	void				Revert();
	virtual	void				Defaults();
	virtual	BBitmap*			PageIcon(const char* id, float side);

private:
			BView*				_GeneralPage();
			BView*				_FilesPage();
			void				_Show(const WritanPreferences& preferences);
			void				_Apply(const WritanPreferences& preferences);

			WritanPreferences	fOriginal;
			BMenuField*			fPaper;
			BMenuField*			fUnits;
			BMenuField*			fFont;
			BMenuField*			fSize;
			BCheckBox*			fAutosave;
			BTextControl*		fAuthor;
};


}	// namespace Writan


#endif	// WRITAN_SETTINGS_WINDOW_H
