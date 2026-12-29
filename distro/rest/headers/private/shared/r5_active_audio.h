/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Who is on screen, for the sound. media_addon_server keeps the person on
 * screen in its "r5_active_audio_uid" slot (R5MediaSender.h): the media
 * nodes take a change only from that person, and the mixer plays only
 * their sound. Login says who it is, at every switch and whenever
 * media_addon_server asks (it may start or restart after the last switch).
 */
#ifndef _R5_ACTIVE_AUDIO_H
#define _R5_ACTIVE_AUDIO_H


#include <SupportDefs.h>


enum {
	// Login to media_addon_server's admin port (r5_admin_send(), uid 0
	// only): "uid", int32, the person on screen (0 for Sign in and the
	// lock).
	kMsgSetActiveAudioUid		= 'r5mu',

	// media_addon_server to Login, when it is ready: tell me who is on
	// screen. Anybody may send it; Login only repeats its own state.
	kMsgActiveAudioUidRequest	= 'r5mq'
};


#endif	// _R5_ACTIVE_AUDIO_H
