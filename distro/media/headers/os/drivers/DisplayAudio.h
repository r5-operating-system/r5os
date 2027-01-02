/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _DISPLAY_AUDIO_H
#define _DISPLAY_AUDIO_H


/*!	Sound that goes to a screen over HDMI or DisplayPort.

	Two drivers have a part of it. The graphics driver knows which screen is
	there, what sound it takes, and whether the card's sound part has power. The
	HD Audio driver sends the samples. This module lets them find each other, in
	any order, without one knowing the maker of the other.

	The contract is in docs/HDMI-AUDIO.md.
*/


#include <module.h>


#define DISPLAY_AUDIO_MODULE_NAME	"generic/display_audio/v1"

#define DISPLAY_AUDIO_MAX_ELD		128


//! Where a graphics card is, and how many outputs it can have.
typedef struct display_audio_card {
	uint32		size;			// sizeof(display_audio_card)
	uint16		vendor;
	uint16		device;
	uint8		bus;
	uint8		slot;
	uint8		function;
	uint8		reserved;
	uint32		output_count;	// outputs are numbered from 0
	char		name[32];		// for logs
} display_audio_card;


typedef struct display_audio_output {
	uint32		size;			// sizeof(display_audio_output)
	bool		connected;		// a screen is plugged in
	bool		sends_sound;	// it has a picture now, and its sound part is on
	uint16		eld_size;		// 0: it takes no sound, or sends_sound is false
	uint32		changes;		// how often sends_sound was set or cleared
	uint8		eld[DISPLAY_AUDIO_MAX_ELD];
		// ELD as in the HD Audio specification
} display_audio_output;


/*!	Implemented by a graphics driver. They are called from thread context and
	may sleep, and only between card_wakes() and card_sleeps(), except
	put_power() and get_output(), which can come at any time.
*/
typedef struct display_audio_card_hooks {
	uint32		size;			// sizeof(display_audio_card_hooks)

	// The sound part of the card stays on between these two. They are counted.
	status_t	(*get_power)(void* cookie);
	void		(*put_power)(void* cookie);
	// While it is on, the codec in the card reports itself to the HD Audio
	// controller. May be NULL.
	void		(*wake_codec)(void* cookie, bool on);
	status_t	(*get_output)(void* cookie, uint32 output,
					display_audio_output* _output);
	// The samples per second that come next. May be NULL.
	status_t	(*set_rate)(void* cookie, uint32 output, uint32 rate);
} display_audio_card_hooks;


/*!	Implemented by the HD Audio driver. */
typedef struct display_audio_sound_hooks {
	uint32		size;			// sizeof(display_audio_sound_hooks)

	// Something about an output is different, or a card came. It must not
	// wait: the graphics driver can hold any of its locks.
	void		(*changed)(void* cookie, int32 card);
	// The card is about to lose its power, or goes away. When this returns the
	// sound driver uses it no more, and has given back its power.
	void		(*card_sleeps)(void* cookie, int32 card);
	// It can be used again.
	void		(*card_wakes)(void* cookie, int32 card);
} display_audio_sound_hooks;


typedef struct display_audio_module_info {
	module_info	info;

	// For the graphics driver.
	status_t	(*register_card)(const display_audio_card* card,
					const display_audio_card_hooks* hooks, void* cookie,
					int32* _id);
	void		(*unregister_card)(int32 id);
	void		(*output_changed)(int32 id);
	void		(*card_sleeps)(int32 id);
	void		(*card_wakes)(int32 id);

	// For the HD Audio driver.
	status_t	(*register_sound)(const display_audio_sound_hooks* hooks,
					void* cookie, int32* _id);
	void		(*unregister_sound)(int32 id);
	// B_ENTRY_NOT_FOUND after the last one. The ids can have holes.
	status_t	(*get_next_card)(int32* _id, display_audio_card* _card);
	// B_DEV_NOT_READY while the card sleeps.
	status_t	(*get_power)(int32 card);
	void		(*put_power)(int32 card);
	status_t	(*wake_codec)(int32 card, bool on);
	status_t	(*get_output)(int32 card, uint32 output,
					display_audio_output* _output);
	status_t	(*set_rate)(int32 card, uint32 output, uint32 rate);
} display_audio_module_info;


#endif	// _DISPLAY_AUDIO_H
