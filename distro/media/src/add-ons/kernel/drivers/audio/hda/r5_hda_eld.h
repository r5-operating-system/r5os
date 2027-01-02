/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What a screen says about its sound, and what it is told about the sound that
 * comes. The ELD is in the HD Audio specification (section 7.3.3.34); the sounds
 * that it lists, and the infoframe, are in CTA-861.
 *
 * scripts/test-hda-screens.sh compiles this on a host.
 */
#ifndef _R5_HDA_ELD_H
#define _R5_HDA_ELD_H


#include <SupportDefs.h>

#include <string.h>

#include <hmulti_audio.h>


struct hda_eld {
	char	name[32];
		// what the screen calls itself, or "HDMI" or "DisplayPort"
	bool	display_port;
	uint32	rates;
		// B_SR_*, of stereo PCM
	uint32	formats;
		// B_FMT_*
};


static const uint32 kHdaEldMinSize = 20;
static const uint32 kHdaInfoframeSize = 14;
	// for the codec: header and contents


/*!	Returns whether a screen with this ELD can play stereo. Each screen that
	takes sound takes 16 bit at 32, 44.1 and 48 kHz (CTA-861, "basic audio").
*/
static inline bool
r5_hda_parse_eld(const uint8* eld, uint32 size, hda_eld* _eld)
{
	memset(_eld, 0, sizeof(*_eld));
	if (size < kHdaEldMinSize)
		return false;
	const uint8 version = eld[0] >> 3;
	if (version != 2 && version != 31)
		return false;

	const uint32 nameLength = eld[4] & 0x1f;
	const uint32 count = eld[5] >> 4;
	const uint8 connection = (eld[5] >> 2) & 3;
	if (nameLength > 16 || connection > 1
		|| kHdaEldMinSize + nameLength + 3 * count > size) {
		return false;
	}
	_eld->display_port = connection == 1;

	uint32 length = 0;
	for (uint32 i = 0; i < nameLength; i++) {
		const uint8 c = eld[20 + i];
		if (c == '\0' || c == '\n')
			break;
		// (no spaces in front)
		if (c < ' ' || c > '~' || (c == ' ' && length == 0))
			continue;
		_eld->name[length++] = c;
	}
	while (length > 0 && _eld->name[length - 1] == ' ')
		_eld->name[--length] = '\0';
	if (length == 0)
		strcpy(_eld->name, _eld->display_port ? "DisplayPort" : "HDMI");

	_eld->rates = B_SR_32000 | B_SR_44100 | B_SR_48000;
	_eld->formats = B_FMT_16BIT;
	for (uint32 i = 0; i < count; i++) {
		const uint8* sound = eld + 20 + nameLength + 3 * i;
		if (((sound[0] >> 3) & 0xf) != 1)
			continue;
		static const uint32 kRates[] = { B_SR_32000, B_SR_44100, B_SR_48000,
			B_SR_88200, B_SR_96000, B_SR_176400, B_SR_192000 };
		for (uint32 bit = 0; bit < 7; bit++) {
			if ((sound[1] & (1 << bit)) != 0)
				_eld->rates |= kRates[bit];
		}
		if ((sound[2] & 2) != 0)
			_eld->formats |= B_FMT_20BIT;
		if ((sound[2] & 4) != 0)
			_eld->formats |= B_FMT_24BIT;
	}
	return true;
}


/*!	What R5 offers of that: the Media Kit takes the highest rate that it finds,
	and more than 48 kHz does not fit into every picture.
*/
static inline void
r5_hda_offer(const hda_eld& eld, uint32 rates, uint32 formats, uint32* _rates,
	uint32* _formats)
{
	*_rates = eld.rates & rates & (B_SR_44100 | B_SR_48000);
	*_formats = eld.formats & formats
		& (B_FMT_16BIT | B_FMT_20BIT | B_FMT_24BIT);
}


/*!	The rate and the format that a program gets: what it asks for when that is
	offered, and else the best.
*/
static inline uint32
r5_hda_choose(uint32 offered, uint32 asked)
{
	if ((asked & offered) != 0 && (asked & (asked - 1)) == 0)
		return asked;
	uint32 best = 1u << 31;
	while (best != 0 && (best & offered) == 0)
		best >>= 1;
	return best;
}


/*!	The audio infoframe for stereo PCM, as the codec wants it byte by byte. The
	rest says "as in the stream". On DisplayPort the packet has a header of its
	own and no checksum; the codec adds the first byte of that header, which is
	always 0. (The size that Intel's codec gives for the buffer, 31 bytes, is
	three of a header and 28 of the contents for both.)
*/
static inline void
r5_hda_infoframe(bool displayPort, uint8 (&frame)[kHdaInfoframeSize])
{
	memset(frame, 0, sizeof(frame));
	frame[0] = 0x84;
	if (displayPort) {
		frame[1] = 0x1b;
		frame[2] = 0x11 << 2;
		frame[3] = 2 - 1;
		return;
	}
	frame[1] = 1;
	frame[2] = 10;
	frame[4] = 2 - 1;
	uint8 sum = 0;
	for (uint32 i = 0; i < sizeof(frame); i++)
		sum += frame[i];
	frame[3] = -sum;
}


/*!	What goes into each place of the sound packets: left, right and then nothing.
	The value for the command 734h.
*/
static inline uint8
r5_hda_channel_slot(uint32 slot)
{
	return (slot < 2 ? slot << 4 : 0xf0) | slot;
}


#endif	// _R5_HDA_ELD_H
