/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the buttons, the menu and the cards send to the window.
 */
#ifndef REDROCKS_WINDOW_MESSAGES_H
#define REDROCKS_WINDOW_MESSAGES_H


#include <SupportDefs.h>


enum {
	kMsgTick = 'rrtk',
	kMsgPoll = 'rrpl',
	kMsgNewGame = 'rrng',
		// asks first when a game would be lost
	kMsgStartGame = 'rrsg',
	kMsgContinue = 'rrct',
	kMsgCloseCard = 'rrcc',
	kMsgKeepPlaying = 'rrkp',
	kMsgGameOver = 'rrgo',
	kMsgPause = 'rrps',
	kMsgHighScores = 'rrhs',
	kMsgFaded = 'rrfd',
	kMsgMore = 'rrmr',
	kMsgFullScreen = 'rrfs',
	kMsgSaveGame = 'rrsv',
		// "place": int32
	kMsgOpenGame = 'rrop',
		// "place": int32
	kMsgSound = 'rrsn',
	kMsgStory = 'rrst',
	kMsgHelp = 'rrhl'
};


#endif	// REDROCKS_WINDOW_MESSAGES_H
