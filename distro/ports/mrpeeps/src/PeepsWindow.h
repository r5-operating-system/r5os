/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The window of Mr. Peeps: groups, people and one of them.
 */
#ifndef PEEPS_WINDOW_H
#define PEEPS_WINDOW_H


#include <Window.h>

#include <vector>

#include "PersonFile.h"


class BFilePanel;
class BListView;
class BMessageRunner;
class PersonPane;

namespace BAppearanceKit {
	class BChromeView;
	class BSourceListView;
	class BTextField;
	class BToolButton;
}


class PeepsWindow : public BWindow {
public:
								PeepsWindow();
	virtual						~PeepsWindow();

	virtual	void				Show();
	virtual	void				DispatchMessage(BMessage* message,
									BHandler* handler);
	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();

private:
			// building
			void				_BuildToolBar();
			void				_UpdateIcons();
			void				_RestoreFrame();
			void				_SaveFrame();

			// the lists
			void				_Load();
			void				_Loaded(const BMessage& message);
			void				_ShowGroups();
			void				_ShowPeople();
			bool				_IsShown(const ::Person& person) const;
			void				_Step(int32 by);
			void				_FolderChanged();

			// one person
			void				_SelectionChanged();
			void				_ShowPerson();
			void				_New();
			void				_Edit();
			bool				_SaveForm(bool finished);
			void				_FinishEdit();
			void				_Trash();
			void				_SetPhoto(BBitmap* picture);
			void				_LoadPhoto(const entry_ref& ref);
			void				_PastePhoto();
			void				_OpenAddress(bool mail);
			void				_OpenOne(const char* address);

			// the rest
			void				_Export(const BMessage& message);
			void				_ShowSavePanel(bool everyone);
			void				_ShowMenu(bool ofPerson, BPoint where);

			BString				fFolder;
			std::vector< ::Person> fPeople;
			std::vector<entry_ref> fElsewhere;
				// opened from another folder
			::Person			fPerson;
				// the one at the right
			bool				fHasPerson;
			bool				fEditing;
			bool				fCannotSave;
				// said once, not after each letter
			BString				fGroup;
				// the id of what is chosen at the left
			entry_ref			fOpenFirst;
				// one that Tracker asked for, before the list was there
			int32				fGeneration;
			bool				fLoaded;

			BAppearanceKit::BChromeView* fToolBar;
			BAppearanceKit::BToolButton* fNewButton;
			BAppearanceKit::BToolButton* fMoreButton;
			BAppearanceKit::BTextField* fSearch;
			BAppearanceKit::BSourceListView* fGroups;
			BListView*			fList;
			PersonPane*			fPane;
			BMessageRunner*		fReloadRunner;
			BMessageRunner*		fSaveRunner;
			BFilePanel*			fSavePanel;
			BFilePanel*			fPhotoPanel;
};


#endif	// PEEPS_WINDOW_H
