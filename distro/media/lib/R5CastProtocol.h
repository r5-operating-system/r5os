/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What libr5media.so and cast_server say to each other
 * (docs/design/CHROMECAST.md). Private: programs use <CastKit.h>.
 *
 * A request goes to the port of cast_server that names its sender
 * (R5AdminWire.h), and only a program of the same person is answered. A
 * reply has "error" (int32) and, after kMsgCastLoad, "session" (int32).
 */
#ifndef _R5_CAST_PROTOCOL_H
#define _R5_CAST_PROTOCOL_H


#include <SupportDefs.h>


#define kCastServerSignature "application/x-vnd.R5OS-cast"
#define kCastServerName "cast_server"


enum {
	// "device" (BMessage), "refs", "type", "title", "position" (int64)
	kMsgCastLoad		= 'csLd',
	kMsgCastPlay		= 'csPl',
	kMsgCastPause		= 'csPa',
	kMsgCastSeek		= 'csSk',	// "position" (int64)
	kMsgCastVolume		= 'csVo',	// "volume" (float)
	kMsgCastMute		= 'csMu',	// "muted" (bool)
	kMsgCastStop		= 'csSt',
	kMsgCastGetStatus	= 'csGs',	// the reply is a status
	kMsgCastWatch		= 'csWa',	// "target" (BMessenger)
	kMsgCastUnwatch		= 'csUw'	// "target" (BMessenger)
};


#endif	// _R5_CAST_PROTOCOL_H
