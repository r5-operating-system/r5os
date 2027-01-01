/*
 * Controller.cpp - Media Player for the Haiku Operating System
 *
 * Copyright (C) 2006 Marcus Overhagen <marcus@overhagen.de>
 * Copyright (C) 2007 Stephan Aßmus <superstippi@gmx.de>
 * Copyright (C) 2008-2009 Fredrik Modéen 	<[FirstName]@[LastName].se> (MIT ok)
 *
 * Released under the terms of the MIT license.
 */
#ifndef __CONTROLLER_VIEW_H
#define __CONTROLLER_VIEW_H


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <Messenger.h>
// SPDX-SnippetEnd

#include "TransportControlGroup.h"


class Controller;
class Playlist;
class PlaylistObserver;


class ControllerView : public TransportControlGroup {
public:
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
						ControllerView(BRect frame, Controller* controller,
							Playlist* playlist,
							const BMessenger& player);
							// player: the window with the menus
// SPDX-SnippetEnd
						~ControllerView();

	// TransportControlGroup interface
	virtual	void		TogglePlaying();
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void		PlayOn();
	virtual	void		ToggleFullScreen();
// SPDX-SnippetEnd
	virtual	void		Stop();
	virtual	void		Rewind();
	virtual	void		Forward();
	virtual	void		SkipBackward();
	virtual	void		SkipForward();
	virtual	void		VolumeChanged(float value);
	virtual	void		ToggleMute();
	virtual	void		PositionChanged(float value);
	virtual	bigtime_t	TimePositionFor(float value);

private:
	void				AttachedToWindow();
	void				MessageReceived(BMessage* message);
	void				Draw(BRect updateRect);

	// ControllerView
			void		_CheckSkippable();

private:
	Controller*			fController;
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	BMessenger			fPlayer;
// SPDX-SnippetEnd
	Playlist*			fPlaylist;
	PlaylistObserver*	fPlaylistObserver;
};

#endif	// __CONTROLLER_VIEW_H
