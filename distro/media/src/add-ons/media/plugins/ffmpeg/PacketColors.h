/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the file says about the colors of a video, from the reader to the
 * decoder. Some codecs, such as VP9, do not say it in the video itself. It goes
 * with each packet, behind the avpacket_user_data in media_header::user_data.
 */
#ifndef PACKET_COLORS_H
#define PACKET_COLORS_H


#include <MediaDefs.h>

#include "Utilities.h"


// All 0 when nothing is known. The first four are the numbers of ITU-T H.273
// plus one, so of FFmpeg's enums.
struct packet_colors {
	uint8	primaries;
	uint8	transfer;
	uint8	matrix;
	uint8	range;
	uint16	screen_peak;
		// in cd/m2, of the screen that the film was made on
	uint16	brightest_pixel;
		// in cd/m2 (MaxCLL)
};

static_assert(sizeof(avpacket_user_data) + sizeof(packet_colors)
	<= sizeof(((media_header*)NULL)->user_data), "no room for the colors");


static inline packet_colors*
colors_of_packet(media_header* header)
{
	return (packet_colors*)(header->user_data + sizeof(avpacket_user_data));
}


#endif	// PACKET_COLORS_H
