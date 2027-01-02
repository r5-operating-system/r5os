/*
 * SPDX-FileCopyrightText: 2026-2027 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef MAIN_WINDOW_H
#define MAIN_WINDOW_H


#include <Window.h>

#include "ReportStore.h"

class BButton;
class BCardLayout;
class BCheckBox;
class BFilePanel;
class BGridView;
class BMenuField;
class BStringView;

namespace BAppearanceKit {
	class BIconView;
	class BSummaryListView;
}


class MainWindow : public BWindow {
public:
								MainWindow();
	virtual						~MainWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			void				_WatchFolders();
			void				_Reload();
			void				_ShowSelected();
			const ReportGroup*	_Selected() const;
			BBitmap*			_IconFor(const Report& report,
									float side) const;
			void				_SaveAs(const BMessage& message);
			void				_SettingsChanged();
			void				_SetDetail(int32 row, const char* text);

			ReportStore			fStore;
			BAppearanceKit::BSummaryListView* fList;
			BCardLayout*		fCards;
			BAppearanceKit::BIconView* fIcon;
			BStringView*		fName;
			BStringView*		fSummary;
			BStringView*		fDetails[4];
			BCheckBox*			fSave;
			BMenuField*			fDays;
			BFilePanel*			fPanel;
			Report				fSaving;
};


#endif	// MAIN_WINDOW_H
