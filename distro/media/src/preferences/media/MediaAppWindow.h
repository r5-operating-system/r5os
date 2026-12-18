/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Media's window (issue #5680): the frame of R5's Settings
 * (BAppearanceKit::BSettingsWindow) with one page per section: Audio
 * Devices, Routing (Cortex's routing view, step 2), Mixer, Channel EQ, MIDI
 * (the SoundFont, as before) and Diagnostics; Formats & Codecs comes in its
 * own step.
 */
#ifndef MEDIA_APP_WINDOW_H
#define MEDIA_APP_WINDOW_H


#include <SettingsWindow.h>


class MediaPage;


class MediaAppWindow : public BAppearanceKit::BSettingsWindow {
public:
								MediaAppWindow();
	virtual						~MediaAppWindow();

	virtual	bool				QuitRequested();

			// The open page lets go of what it holds (Routing: the add-ons
			// palette, a window that does not quit by itself).
			void				PrepareToQuit();
	virtual	void				MessageReceived(BMessage* message);

	virtual	void				Revert();
	virtual	void				Defaults();
	virtual	void				PageSelected(const char* id);
	virtual	BBitmap*			PageIcon(const char* id, float side);

private:
			void				_AddPage(const char* id, const char* label,
									const char* description, MediaPage* page);
			MediaPage*			_PageFor(const char* id) const;
			void				_UpdateButtons();
			void				_WatchServer();

			MediaPage*			fPages[8];
			const char*			fPageIDs[8];
			int32				fPageCount;
			MediaPage*			fCurrent;
};


#endif	// MEDIA_APP_WINDOW_H
