/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The computer's driver settings Media writes behind the lock: the engine
 * buffer of the HDA and usb_audio drivers and the channel layout of
 * usb_audio. Moved unchanged from the old MediaViews.cpp (issue #5680).
 * Virtual surround is in libr5media (R5Media.h).
 */
#ifndef MEDIA_DRIVER_SETTINGS_H
#define MEDIA_DRIVER_SETTINGS_H


#include <SupportDefs.h>


class BString;


// 0 (the card's usual buffer), 256 or 128 frames.
int32		media_engine_buffer_frames();
// Writes the choice to both drivers, or to neither.
status_t	media_set_engine_buffer_frames(int32 frames, BString& error);

// 0 (automatic) or 1 to 16 channels.
int32		media_usb_channel_layout();
status_t	media_set_usb_channel_layout(int32 channels, BString& error);

// A usb_audio card is plugged in.
bool		media_has_usb_audio();

// The driver settings are written here, without the administrator prompt.
bool		media_driver_settings_writable();


#endif	// MEDIA_DRIVER_SETTINGS_H
