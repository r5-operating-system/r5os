/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETTINGS_WINDOW_H
#define R5_SETTINGS_WINDOW_H


#include <List.h>
#include <String.h>
#include <Window.h>

#include <Sidebar.h>


class BBitmap;
class BButton;
class BCardLayout;
class BGroupLayout;
class BMessageRunner;
class BStringView;
class BTextControl;
class BView;
class HomeView;
namespace BAppearanceKit { class BPageHeader; }
class SettingsContext;
class SettingsManager;
class SettingsModule;
class SettingsStorage;


class SettingsWindow : public BWindow {
public:
								SettingsWindow(SettingsManager* manager,
									SettingsStorage* storage);
	virtual						~SettingsWindow();

	virtual	void				MessageReceived(BMessage* message);
	virtual	bool				QuitRequested();
	virtual	void				ScreenChanged(BRect frame, color_space space);

			SettingsContext*	Context() const { return fContext; }
			void				ModulesLoaded();

private:
			void				_BuildSidebar();
			void				_ShowHome();
			void				_ShowCategory(const char* categoryId);
			void				_ShowModule(const char* moduleId);
			void				_PassPageArguments(const char* moduleId,
									BMessage* message);
			void				_ApplyCurrent();
			void				_SetHeader(const char* eyebrow,
									const char* title,
									const char* description,
									const BBitmap* icon);
			void				_UpdateTip();
			void				_NoteRecent(const char* moduleId);
			void				_ShowRecent();
			void				_UpdateActions();
			void				_ReloadLock(bool pageChanged);
			void				_ApplyPageLock();
			void				_RestoreLockedControls(BView* view);
			bool				_WaitsForLock() const;
			void				_DisableLocked(BView* view);
			void				_UpdateLockHint();
			BView*				_PageContent() const;
			BView*				_ModuleView(SettingsModule* module);
			BView*				_MakePage(SettingsModule* module);
			void				_RemakePage(SettingsModule* module);
			bool				_IsPageInUse(BView* scroller,
									BView* page) const;
			BView*				_CategoryView(const char* categoryId,
									const char* name);
			bool				_Matches(SettingsModule* module,
									const char* query) const;
			const char*			_CategoryName(const char* categoryId) const;
			const char*			_CategorySummary(const char* categoryId) const;
			void				_SelectSidebar(const char* moduleId);
			void				_ReloadIcons();
			void				_ApplySizes();
			void				_FitOnScreen();
			void				_FollowText();

			SettingsManager*	fManager;
			SettingsStorage*	fStorage;
			SettingsContext*	fContext;
			BTextControl*		fSearch;
			BAppearanceKit::BSidebar* fList;
			BAppearanceKit::BPageHeader* fHeader;
			HomeView*			fHomeView;
			BView*				fTip;
			BCardLayout*		fCards;
			BView*				fDeck;
			BButton*			fRevert;
			BButton*			fDefaults;
			SettingsModule*		fCurrent;
			BString				fCurrentCategory;
			bool				fAdjusting;
			BString				fQuery;
			status_t			fLastApplyError;
			BButton*			fLock;
			BMessageRunner*		fLockRunner;
			BStringView*		fLockHint;
			bool				fLockAdmin;
			bool				fLockOpen;
			float				fLockButtonHeight;
			// _ApplySizes() gives these their room.
			BGroupLayout*		fRootLayout;
			BGroupLayout*		fColumnsLayout;
			BGroupLayout*		fListLayout;
			BGroupLayout*		fPageLayout;
			BGroupLayout*		fButtonsLayout;
			// How much larger than 12 points the text is, and the width of
			// the list for that.
			float				fGrowth;
			float				fListWidth;
			BView*				fListFrame;
			// The size the window has where there is room for it, and the
			// one _FitOnScreen() gave it.
			BSize				fWantedSize;
			BSize				fFittedSize;
			rgb_color			fTileFill;
			rgb_color			fQuietText;
			rgb_color			fDisabledText;
};


#endif
