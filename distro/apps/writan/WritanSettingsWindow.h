/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef WRITAN_SETTINGS_WINDOW_H
#define WRITAN_SETTINGS_WINDOW_H


#include <SettingsWindow.h>

#include "AutoCorrect.h"
#include "Preferences.h"

#include <vector>


class BButton;
class BColumnListView;
class BCheckBox;
class BMenuField;
class BTextControl;


namespace Writan {


// Writan settings (Command-comma), in the frame of R5's Settings: General
// (page size, units, the font of new documents), Files (autosave) and
// AutoCorrect (round 7). A change applies at once.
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
			BView*				_AutoCorrectPage();
			void				_ShowAutoCorrect(
									const WritanPreferences& preferences);
			void				_Show(const WritanPreferences& preferences);
			void				_Apply(const std::function<
									void(WritanPreferences&)>& change);

			WritanPreferences	fOriginal;
			BMenuField*			fPaper;
			BMenuField*			fUnits;
			BMenuField*			fFont;
			BMenuField*			fSize;
			BCheckBox*			fAutosave;
			BTextControl*		fAuthor;
			BCheckBox*			fReplaceText;
			BCheckBox*			fSmartQuotes;
			BTextControl*		fReplace;
			BTextControl*		fWith;
			BButton*			fAdd;
			BButton*			fDelete;
			BColumnListView*	fList;
			std::vector<AutoCorrectEntry> fShownList;
				// Review 5.9: what the list shows, filled only when it changes
};


}	// namespace Writan


#endif	// WRITAN_SETTINGS_WINDOW_H
