/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of HexVexed: the grid to fill at the left, the loose tiles at
 * the right.
 */
#ifndef HEX_FIELD_H
#define HEX_FIELD_H


#include <GameField.h>

#include "HexGame.h"


class HexField : public GameField {
public:
								HexField();
	virtual						~HexField();

			void				Start(int side, int base, uint32 seed);
			bool				Restore(int side, int base,
									const int8_t* numbers, size_t numberCount,
									const int8_t* places, size_t placeCount);
			const HexGame&		Game() const { return fGame; }
			bool				StepMoves(MoveStep step);

	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);

protected:
	virtual	void				LayoutField();
	virtual	bool				DrawField(bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state);
	virtual	void				MoveCursor(int32 dx, int32 dy);
	virtual	void				PressCursor();
	virtual	void				FieldMouseDown(BPoint where,
									uint32 buttons);

private:
			BPoint				_Middle(int place) const;
			int					_PlaceAt(BPoint where) const;
			BRect				_TilePicture(Atlas& atlas, int tile) const;
				// -1 is an empty place
			bool				_AddTile(Atlas& atlas,
									std::vector<Quad>& quads, int tile,
									BPoint center, float scale,
									float alpha) const;
			void				_AddOutline(std::vector<Quad>& quads,
									int place, rgb_color color,
									float alpha) const;
			void				_Drop(int place, BPoint from);

			HexGame				fGame;
			int					fCursor;
			int					fHeld;
				// the place it came from, or -1
			bool				fDragging;
			BPoint				fGrip;
			BPoint				fPointer;
			int					fGliding;
				// the place a tile glides to, or -1
			BPoint				fGlideFrom;
			bigtime_t			fGlideStart;
			float				fRadius;
				// from the middle of a tile to a corner
			BPoint				fOrigin;
			float				fSecond;
				// from the first grid to the second
};


#endif	// HEX_FIELD_H
