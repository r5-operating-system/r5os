/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * FilWip's window.
 */
#ifndef FILWIP_WINDOW_H
#define FILWIP_WINDOW_H


#include <Message.h>
#include <Window.h>

#include "CleanItems.h"


class BCardLayout;
class BMenu;
class BMenuField;
class BStatusBar;
class BStringView;
class CleanList;
class CleanLooper;


namespace BAppearanceKit {
	class BAccentButton;
	class BChromeMenuBar;
	class BChromeView;
}


class FilWipWindow : public BWindow {
public:
							FilWipWindow();
	virtual					~FilWipWindow();

	virtual	void			Show();
	virtual	bool			QuitRequested();
	virtual	void			WindowActivated(bool active);
	virtual	void			MenusBeginning();
	virtual	void			MessageReceived(BMessage* message);

private:
			enum State {
				kCounting,
				kReady,
				kErasing
			};

			void			_BuildMenus();
			void			_BuildList();
			void			_ResizeToList();
			void			_LoadSettings();
			void			_SaveSettings();
			void			_BuildPresetMenu(BMenu* menu);

			// NULL is what FilWip chooses by itself
			void			_UsePreset(const char* name);
			void			_SetAll(bool checked);
			void			_SetPresetLabel(const char* name);
			int32			_FindPreset(const char* name,
								BMessage& preset) const;
			void			_AskPresetName();
			void			_SavePreset(const char* name);
			void			_DeletePreset(const char* name);

			void			_StartCount();
			void			_UpdateBlocked();
			void			_UpdateFoot();
			void			_AskErase();
			void			_Erased(const BMessage* message);
			// Says what is still there, if anything.
			void			_ShowReport(const BMessage& report, bool wait);

			BAppearanceKit::BChromeMenuBar* fMenuBar;
			BAppearanceKit::BChromeView* fContent;
			BAppearanceKit::BChromeView* fFoot;
			BMenu*			fSelectionMenu;
			BMenu*			fPresetMenu;
			BMenuField*		fPresetField;
			CleanList*		fList;
			BCardLayout*	fStatusCards;
			BStringView*	fStatusText;
			BStatusBar*		fProgress;
			BAppearanceKit::BAccentButton* fButton;

			CleanLooper*	fEraser;
			State			fState;
			bigtime_t		fCounted;
			bool			fAskWhenCounted;
			BString			fLastResult;
				// shown until something changes
			BMessage		fPresets;
				// "preset": a message with "name" and "item"
};


#endif	// FILWIP_WINDOW_H
