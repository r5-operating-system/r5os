/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the driver has set in a codec. A codec loses that in a sleep, and most
 * of it cannot be worked out again: the volume, for one, comes from a program.
 * So every command that sets something is noted here, the last one for each
 * setting, and after the wake they are sent again.
 *
 * scripts/test-sleep-order.sh compiles this on a host.
 */
#ifndef _R5_HDA_SETTINGS_H
#define _R5_HDA_SETTINGS_H


#include <SupportDefs.h>

#include <stdlib.h>

#include "hda_codec_defs.h"


// Valid when it is all zero, like the hda_codec it is in. The caller locks.
struct hda_settings {
	struct setting {
		uint32	verb;
		uint16	coefficient;
			// of VID_SET_PROCESSING_COEFFICIENT: which one it is
	};

	setting*	list;
	int32		count;
	int32		capacity;
	bool		incomplete;
		// there was no memory for one: the codec cannot sleep


	void Free()
	{
		free(list);
		list = NULL;
		count = capacity = 0;
	}


	/*!	Notes \a verb, as it goes to the codec. One that sets nothing that
		lasts is left out.
	*/
	void Note(uint32 verb)
	{
		const uint32 kNode = 0xfff00000;
			// (with the address of the codec)
		switch (verb & 0xf0000) {
			case VID_SET_CONVERTER_FORMAT:
				_Set(verb, kNode | 0xf0000);
				break;

			case VID_SET_AMPLIFIER_GAIN_MUTE:
			{
				// One command can set up to four amplifiers: of the output and
				// of an input, left and right.
				static const uint32 kDirections[]
					= { AMP_SET_OUTPUT, AMP_SET_INPUT };
				static const uint32 kChannels[]
					= { AMP_SET_LEFT_CHANNEL, AMP_SET_RIGHT_CHANNEL };
				const uint32 all = AMP_SET_OUTPUT | AMP_SET_INPUT
					| AMP_SET_LEFT_CHANNEL | AMP_SET_RIGHT_CHANNEL;
				for (int32 i = 0; i < 4; i++) {
					const uint32 one = kDirections[i / 2] | kChannels[i % 2];
					if ((verb & one) != one)
						continue;
					uint32 mask = kNode | 0xf0000 | all;
					if (i / 2 == 1)
						mask |= AMP_SET_INPUT_INDEX_MASK;
					_Set((verb & ~all) | one, mask);
				}
				break;
			}

			case VID_SET_COEFFICIENT_INDEX:
				_Set(verb, kNode | 0xf0000);
				break;

			case VID_SET_PROCESSING_COEFFICIENT:
			{
				const uint32 select
					= (verb & kNode) | VID_SET_COEFFICIENT_INDEX;
				uint16 coefficient = 0;
				for (int32 i = 0; i < count; i++) {
					if ((list[i].verb & (kNode | 0xf0000)) == select)
						coefficient = list[i].verb & 0xffff;
				}
				_Set(verb, kNode | 0xf0000, coefficient);
				break;
			}

			case 0x70000:
				// VID_SET_PINSENSE starts a measurement.
				if ((verb & 0xfff00) != VID_SET_PINSENSE
					&& (verb & 0xfff00) != VID_FUNCTION_RESET) {
					_Set(verb, kNode | 0xfff00);
				}
				break;

			default:
				// It reads something.
				break;
		}
	}


	/*!	Calls send(verb) for everything that was noted, in the order in which
		it was first set, until it returns an error. Only what turns a part of
		the codec on when \a power is true, and all the rest when it is not:
		a part that is off does not take its settings.
	*/
	template<typename Send>
	status_t Replay(bool power, Send send) const
	{
		for (int32 i = 0; i < count; i++) {
			const uint32 verb = list[i].verb;
			if (((verb & 0xfff00) == VID_SET_POWER_STATE) != power)
				continue;
			status_t status = B_OK;
			if ((verb & 0xf0000) == VID_SET_PROCESSING_COEFFICIENT) {
				status = send((verb & 0xfff00000) | VID_SET_COEFFICIENT_INDEX
					| list[i].coefficient);
			}
			if (status == B_OK)
				status = send(verb);
			if (status != B_OK)
				return status;
		}
		return B_OK;
	}


private:
	/*!	\a mask: the bits that say which setting it is; the others are its
		value.
	*/
	void _Set(uint32 verb, uint32 mask, uint16 coefficient = 0)
	{
		for (int32 i = 0; i < count; i++) {
			if ((list[i].verb & mask) == (verb & mask)
				&& list[i].coefficient == coefficient) {
				list[i].verb = verb;
				return;
			}
		}

		if (count == capacity) {
			const int32 newCapacity = capacity == 0 ? 64 : capacity * 2;
			setting* newList = (setting*)realloc(list,
				newCapacity * sizeof(setting));
			if (newList == NULL) {
				incomplete = true;
				return;
			}
			list = newList;
			capacity = newCapacity;
		}
		list[count].verb = verb;
		list[count].coefficient = coefficient;
		count++;
	}
};


#endif	// _R5_HDA_SETTINGS_H
