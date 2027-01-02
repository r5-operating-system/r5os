/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Sound outputs that are screens (docs/HDMI-AUDIO.md).
 */
#ifndef _R5_HDA_DISPLAY_H
#define _R5_HDA_DISPLAY_H


#include <Drivers.h>


struct hda_codec;
struct hda_controller;


//! What an output that is a screen can play; of its hda_audio_group.
struct hda_screen_offer {
	char	name[32];
	uint32	rates;
	uint32	formats;
};


/*	The driver */
void hda_display_init();
void hda_display_uninit();
//! Adds the paths to \a list, up to \a space, and returns how many.
uint32 hda_display_publish(const char** list, uint32 space);
//! NULL: this is not the path of a screen.
device_hooks* hda_display_find_device(const char* name);

/*	The controller. The caller holds its open_lock. */
//! Whether a graphics card tells about the screens of this controller.
bool hda_display_has_card(hda_controller* controller);
//! Whether the codec belongs to a graphics card and sends to its screens.
bool hda_display_is_codec(const hda_codec* codec);
/*!	Keeps the codec of a graphics card on, so that the controller finds it at
	a reset. Returns what hda_display_release() wants back.
*/
int32 hda_display_hold(hda_controller* controller);
void hda_display_release(int32 card);
//! Stops what plays on screens. They start again by themselves.
void hda_display_suspend(hda_controller* controller);
//! Screens can have come and gone while the computer slept. No lock needed.
void hda_display_look();


#endif	// _R5_HDA_DISPLAY_H
