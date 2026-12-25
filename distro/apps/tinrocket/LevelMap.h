/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: one level's map, from a LEVELnn.CK1 file.
 */
#ifndef LEVEL_MAP_H
#define LEVEL_MAP_H


#include "ByteReader.h"


namespace TinRocket {


class LevelMap {
public:
								LevelMap();

			// False when the bytes are not a level map; the map is then
			// empty.
			bool				Load(const ByteVector& packed);

			int32_t				Width() const { return fWidth; }
			int32_t				Height() const { return fHeight; }
			bool				Contains(int32_t column, int32_t row) const
									{ return column >= 0 && row >= 0
										&& column < fWidth && row < fHeight; }

			// -1 and 0 outside the map.
			int32_t				Tile(int32_t column, int32_t row) const;
			int32_t				Object(int32_t column, int32_t row) const;
			void				SetTile(int32_t column, int32_t row,
									int32_t tile);

private:
			int32_t				fWidth;
			int32_t				fHeight;
			std::vector<uint16_t> fTiles;
			std::vector<uint16_t> fObjects;
};


}	// namespace TinRocket


#endif	// LEVEL_MAP_H
