/*
 * Copyright 2026, Haiku, Inc. All rights reserved.
 * Distributed under the terms of the MIT License.
 */
#ifndef OSD_SERVER_H
#define OSD_SERVER_H


#include <Server.h>


class LevelWindow;


class OSDServer : public BServer {
public:
								OSDServer(status_t& error);

	virtual	void				MessageReceived(BMessage* message);
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
	virtual	void				ReadyToRun();

private:
	static	status_t			_WatchKeyboardLight(void* data);
			void				_SetMicrophoneLights(bool muted);
// SPDX-SnippetEnd

private:
			LevelWindow*		fLevelWindow;
};


#endif	// OSD_SERVER_H
