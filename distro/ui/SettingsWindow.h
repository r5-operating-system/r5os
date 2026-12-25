/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#ifndef _R5_SETTINGS_WINDOW_H
#define _R5_SETTINGS_WINDOW_H


#include <Window.h>


class BBitmap;


namespace BAppearanceKit {


// A program's own settings window in the frame of R5's Settings: a list of
// pages on the left (BSidebar), the page heading (BPageHeader) beside it,
// the page under the heading (one at a time, in a BCardLayout), and Revert
// and Defaults at the bottom right. A change applies at once; there is no
// Save button. The window is opaque, like Settings: a form stays on the
// panel. Not for a page of the Settings program itself: that is a module
// (R5Book, Settings modules). First user: Aomi; Writan is the second.
//
// The program fills each page and keeps the values. The window calls the
// hooks: Revert() and Defaults() when their button is pressed,
// PageSelected() when another page is shown, and PageIcon() for the icon
// of a page in the list and in the heading.
class BSettingsWindow : public BWindow {
public:
								// eyebrow: the small line over the page
								// title, usually the program's name.
								BSettingsWindow(const char* title,
									const char* eyebrow);
	virtual						~BSettingsWindow();

			// Adds a page at the end of the list. The window owns `page`.
			status_t			AddPage(const char* id, const char* label,
									const char* description, BView* page);
			int32				CountPages() const;
			status_t			SelectPage(const char* id);
			const char*			CurrentPage() const;

			void				SetRevertEnabled(bool enabled);
			void				SetDefaultsEnabled(bool enabled);

			// The administrator lock at the left of Revert and Defaults, as
			// in Settings (hidden by default). A click opens the prompt or
			// locks again. When the lock opens or closes, the window gets
			// kMsgAdminLockChanged (<AdminLock.h>); a MessageReceived() of a
			// subclass passes it on to this class first, then reads
			// IsUnlocked(). A part marked with r5_admin_mark_locked() opens
			// the prompt when it is clicked, and while one is shown the row
			// says "Click the lock to make changes.".
			void				SetLockShown(bool shown);
			bool				IsUnlocked() const;

	virtual	void				MessageReceived(BMessage* message);
			// asks PageIcon() again, for another scale of the desktop
	virtual	void				ScreenChanged(BRect frame, color_space space);

	// Hooks.
	virtual	void				Revert();
	virtual	void				Defaults();
	virtual	void				PageSelected(const char* id);
			// A new bitmap of `side` pixels for the page, or NULL. The
			// default is the program's own icon. No preferences wrench: that
			// is only for the Settings program.
	virtual	BBitmap*			PageIcon(const char* id, float side);

private:
			struct Data;

			void				_ShowPage(int32 index);
			void				_ReloadLock(bool notify);
			void				_UpdateLockHint();

	virtual	void				_ReservedSettingsWindow1();
	virtual	void				_ReservedSettingsWindow2();
	virtual	void				_ReservedSettingsWindow3();
	virtual	void				_ReservedSettingsWindow4();

								BSettingsWindow(const BSettingsWindow&);
			BSettingsWindow&	operator=(const BSettingsWindow&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BAppearanceKit


#endif	// _R5_SETTINGS_WINDOW_H
