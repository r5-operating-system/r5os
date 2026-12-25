/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the game's sounds.
 */


#include "ToneSet.h"

#include <string.h>


namespace TinRocket {


static const size_t kEntrySize = 16;
static const size_t kMaxTones = 63;
	// the table has room for 63 entries after its header
static const size_t kMaxSteps = 140 * 20;
static const uint16_t kEndOfTone = 0xFFFF;


bool
ToneSet::Load(const ByteVector& data)
{
	fTones.clear();
	ByteReader reader(data);
	if (!reader.Has(0, 2 * kEntrySize) || memcmp(&data[0], "SND", 4) != 0)
		return false;

	size_t tableEnd = reader.Word(kEntrySize);
	for (size_t i = 1; i <= kMaxTones; i++) {
		size_t entry = i * kEntrySize;
		if (entry + kEntrySize > tableEnd || !reader.Has(entry, kEntrySize)
			|| reader.Byte(entry + 4) == 0)
			break;
		Tone tone;
		tone.priority = reader.Byte(entry + 2);
		for (size_t offset = reader.Word(entry);
				tone.steps.size() < kMaxSteps && reader.Has(offset, 2);
				offset += 2) {
			uint16_t step = reader.Word(offset);
			if (step == kEndOfTone)
				break;
			tone.steps.push_back(step);
		}
		fTones.push_back(tone);
	}
	return !fTones.empty();
}


const Tone*
ToneSet::ToneAt(int32_t number) const
{
	if (number < 1 || (size_t)number > fTones.size())
		return NULL;
	return fTones.data() + number - 1;
}


}	// namespace TinRocket
