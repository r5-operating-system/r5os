/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The decisions about the sound outputs of screens that need no hardware: when
 * one comes, rests and goes, and which parts of the codec it gets.
 *
 * scripts/test-hda-screens.sh compiles this on a host.
 */
#ifndef _R5_HDA_SCREENS_H
#define _R5_HDA_SCREENS_H


#include <SupportDefs.h>

#include <string.h>


static const uint32 kMaxScreenPins = 16;
static const uint32 kMaxScreenConverters = 8;
static const uint32 kMaxScreenEld = 128;


enum hda_screen_state {
	HDA_SCREEN_ABSENT = 0,
	HDA_SCREEN_READY,
	HDA_SCREEN_QUIET
		// plugged in, but without a picture: the output stays
};


enum hda_screen_action {
	HDA_SCREEN_NOTHING = 0,
	HDA_SCREEN_APPEARS,
	HDA_SCREEN_RESTS,
		// what plays stops, and goes on by itself
	HDA_SCREEN_RETURNS,
	HDA_SCREEN_RESTARTS,
		// it was away in between: what plays starts again
	HDA_SCREEN_GOES,
	HDA_SCREEN_IS_REPLACED
		// another screen in the same place
};


//! What the card said about one of its outputs.
struct hda_screen_report {
	bool	connected;
	bool	sends_sound;
		// and its ELD can be used
	uint32	changes;
	uint32	eld_size;
	uint8	eld[kMaxScreenEld];
};


//! One output of the card. Valid when it is all zero.
struct hda_screen_place {
	hda_screen_state	state;
	uint32				changes;
	uint32				eld_size;
	uint8				eld[kMaxScreenEld];


	hda_screen_action Update(const hda_screen_report& report)
	{
		if (!report.connected) {
			const bool was = state != HDA_SCREEN_ABSENT;
			state = HDA_SCREEN_ABSENT;
			return was ? HDA_SCREEN_GOES : HDA_SCREEN_NOTHING;
		}
		if (!report.sends_sound) {
			if (state != HDA_SCREEN_READY)
				return HDA_SCREEN_NOTHING;
			state = HDA_SCREEN_QUIET;
			return HDA_SCREEN_RESTS;
		}

		const hda_screen_state before = state;
		const bool same = eld_size == report.eld_size
			&& memcmp(eld, report.eld, eld_size) == 0;
		const bool stayed = changes == report.changes;
		state = HDA_SCREEN_READY;
		changes = report.changes;
		eld_size = report.eld_size;
		memcpy(eld, report.eld, eld_size);

		if (before == HDA_SCREEN_ABSENT)
			return HDA_SCREEN_APPEARS;
		if (!same)
			return HDA_SCREEN_IS_REPLACED;
		if (before == HDA_SCREEN_QUIET)
			return HDA_SCREEN_RETURNS;
		return stayed ? HDA_SCREEN_NOTHING : HDA_SCREEN_RESTARTS;
	}
};


struct hda_screen_pin {
	uint32	node;
	uint32	input_count;
	uint32	inputs[kMaxScreenConverters];
		// the nodes that it can take its sound from
	bool	present;
		// the codec sees a screen there
	bool	used;
};


/*!	Whether the codec has the pins of Intel's manual for the Broadwell graphics:
	nodes 5, 6 and 7, for the ports B, C and D. Port A is the built-in panel there and
	has none. Newer graphics have more ports, with other numbers, and port A can be
	any screen.
*/
static inline bool
r5_hda_has_known_pins(const hda_screen_pin* pins, uint32 count)
{
	return count == 3 && pins[0].node == 5 && pins[1].node == 6
		&& pins[2].node == 7;
}


/*!	The pin for an output of the card, or -1. \a rank is the number of screens with
	sound on lower outputs. \a _sure is false for a guess: the codec sees more than one
	screen and its order is not known, or it sees none.
	A pin without a screen is never chosen while there is a screen on another.
*/
static inline int32
r5_hda_choose_pin(const hda_screen_pin* pins, uint32 count, uint32 output,
	uint32 rank, bool* _sure)
{
	*_sure = true;
	const int32 byOrder = r5_hda_has_known_pins(pins, count) && output >= 1
		&& output <= count ? (int32)output - 1 : -1;
	if (byOrder >= 0 && pins[byOrder].present && !pins[byOrder].used)
		return byOrder;

	uint32 present = 0;
	uint32 unused = 0;
	int32 first = -1;
	int32 byRank = -1;
	for (uint32 i = 0; i < count; i++) {
		if (!pins[i].present)
			continue;
		if (present++ == rank)
			byRank = i;
		if (pins[i].used)
			continue;
		if (unused++ == 0)
			first = i;
	}

	if (unused == 1) {
		// (not when its own pin is taken)
		*_sure = byOrder < 0 || !pins[byOrder].present;
		return first;
	}
	*_sure = false;
	if (unused == 0)
		return present == 0 && byOrder >= 0 && !pins[byOrder].used ? byOrder : -1;
	return byRank >= 0 && !pins[byRank].used ? byRank : first;
}


/*!	A converter that nobody uses and that the pin can take its sound from: its
	place in \a converters, or -1. \a _input is its place in the pin's own list.
*/
static inline int32
r5_hda_choose_converter(const hda_screen_pin& pin, const uint32* converters,
	uint32 count, uint32 usedMask, uint32* _input)
{
	for (uint32 input = 0; input < pin.input_count; input++) {
		for (uint32 i = 0; i < count; i++) {
			if (converters[i] == pin.inputs[input]
				&& (usedMask & (1u << i)) == 0) {
				*_input = input;
				return i;
			}
		}
	}
	return -1;
}


struct hda_bus_place {
	uint16	vendor;
	uint8	bus;
	uint8	slot;
	uint8	function;
};


/*!	Whether the sound controller sends to the screens of this graphics card. In a
	processor both are on bus 0. A card in a slot has its own controller, in the
	same place as another function.
*/
static inline bool
r5_hda_belongs_to(const hda_bus_place& controller, const hda_bus_place& card)
{
	if (controller.bus == 0 || card.bus == 0) {
		return controller.bus == 0 && card.bus == 0
			&& controller.vendor == card.vendor;
	}
	return controller.bus == card.bus && controller.slot == card.slot;
}


/*!	Gives a screen a name that no other output has: "Name", "Name 2" and so on.
	\a isTaken(name) says whether there is one.
*/
template<typename IsTaken>
static inline void
r5_hda_unique_name(char (&name)[32], IsTaken isTaken)
{
	const size_t length = strlen(name);
	for (char number = '2'; number <= '9' && isTaken(name); number++) {
		size_t end = length < sizeof(name) - 3 ? length : sizeof(name) - 3;
		name[end] = ' ';
		name[end + 1] = number;
		name[end + 2] = '\0';
	}
}


#endif	// _R5_HDA_SCREENS_H
