/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The picture of the game, 320 x 200 in 16 colours, drawn anew for every
 * update. It knows nothing of the system it is shown on.
 */
#ifndef REDROCKS_CANVAS_H
#define REDROCKS_CANVAS_H


#include <string>
#include <vector>

#include "GameData.h"


enum {
	kColourBlack = 0,
	kColourLightGray = 7,
	kColourRed = 12,
	kColourYellow = 14,
	kColourWhite = 15,

	kColourCount = 16
};

// The 16 colours, as 0xrrggbb.
extern const uint32_t kColours[kColourCount];


class Canvas {
public:
							Canvas();

			const std::vector<uint8_t>& Pixels() const { return fPixels; }

			void			Fill(uint8_t colour);
			void			FillRect(int left, int top, int width,
								int height, uint8_t colour);

			// What is drawn after this shows only inside the rectangle.
			void			SetClip(int left, int top, int width,
								int height);
			void			ClearClip();

			void			Draw(const Picture& picture, int x, int y);
			// Only the first `rows` rows of it.
			void			DrawTop(const Picture& picture, int x, int y,
								int rows);

			// In the game's own letters. A line end begins a new line.
			void			DrawText(const GameData& data,
								const std::string& text, int x, int y);

private:
			std::vector<uint8_t> fPixels;
			int				fLeft;
			int				fTop;
			int				fRight;
			int				fBottom;
				// of the clip, the last two outside it
};


// The squares of a world, seen from `viewX`, `viewY` in pixels: those behind
// the sprites, or those in front of them. `ticks` moves the moving ones.
void					draw_world(Canvas& canvas, const GameData& data,
							const Level& level, int viewX, int viewY,
							uint32_t ticks, bool inFront);

// The colour behind the letters.
uint8_t					text_background(const GameData& data);


#endif	// REDROCKS_CANVAS_H
