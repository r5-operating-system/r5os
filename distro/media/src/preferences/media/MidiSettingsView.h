/*
 * Copyright 2014-2017, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */

#ifndef MIDIVIEW_H_
#define MIDIVIEW_H_


#include <String.h>

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <GroupView.h>

// R5 (issue #5680): Media is a window with pages now (MediaAppWindow), and
// the old device views are gone. This page only needs a vertical group.
class SettingsView : public BGroupView {
public:
	SettingsView()
		:
		BGroupView(B_VERTICAL, B_USE_DEFAULT_SPACING)
	{
	}
};
// SPDX-SnippetEnd

class BButton;
class BListView;
class BStringView;

class MidiSettingsView : public SettingsView {
public:
					MidiSettingsView();

	virtual void	AttachedToWindow();
	virtual void	DetachedFromWindow();
	virtual void	MessageReceived(BMessage* message);

private:
	void 			_RetrieveSoundFontList();
	void 			_LoadSettings();
	void 			_SaveSettings();
	void 			_WatchFolders();
	void			_SelectActiveSoundFont();
	BString			_SelectedSoundFont() const;
	void			_UpdateSoundFontStatus();

	BListView*		fListView;
	BString			fActiveSoundFont;
	BStringView*	fSoundFontStatus;
};

#endif /* MIDIVIEW_H_ */
