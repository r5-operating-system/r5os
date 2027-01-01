/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_AIRPLAY_MESSAGES_H
#define R5_AIRPLAY_MESSAGES_H

#include <SupportDefs.h>

enum {
	kMsgAirPlayPlayTo		= 'apto',
	kMsgAirPlayStopSend		= 'apst',
	kMsgAirPlayInstallTray	= 'apdb',
	// The reply has "host" (string) while the sound goes to a speaker.
	kMsgAirPlayGetStatus	= 'apgs'
};

#define kAirPlaySignature		"application/x-vnd.R5OS-airplay"
#define kAirPlayTraySignature	"application/x-vnd.R5OS-airplay-tray"
#define kAirPlayDeskbarItem		"AirPlay"

// airplay_server has a port of this name while a device can connect to it.
// Nobody reads from it: net_server only looks whether it is there, and then
// shows AirPlay's name on the network.
#define kAirPlayListenPort		"r5 airplay listens"

status_t r5_install_airplay_deskbar();

#endif
