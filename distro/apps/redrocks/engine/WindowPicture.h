/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * A picture of the game on the panel of a window, light or dark. A tile
 * fills its whole square; here only what stands on it is drawn.
 */
#ifndef REDROCKS_WINDOW_PICTURE_H
#define REDROCKS_WINDOW_PICTURE_H


#include <stdint.h>

#include <vector>

#include "GameData.h"


struct PanelColours {
	uint32_t	panel;
	uint32_t	ink;
		// the panel's text; both 0xrrggbb
};


// The picture without its background: the colour that is most at its edge,
// as far as it reaches from there. `background` gets that colour. A picture
// with clear pixels, as a sprite, stays as it is and gives kClear.
Picture cut_out(const Picture& picture, uint8_t& background);

// The pixels as 0xaarrggbb, 0 where nothing is drawn. A `faint` picture is
// drawn in a mix of the panel's two colours, so that it can be read on every
// panel. So is one that would be lost in the panel, but in its full ink.
std::vector<uint32_t> window_pixels(const Picture& picture,
	const PanelColours& colours, bool faint);


#endif	// REDROCKS_WINDOW_PICTURE_H
