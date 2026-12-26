/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Flood.
 */
#ifndef FLOOD_FIELD_H
#define FLOOD_FIELD_H


#include <GameField.h>

#include "FloodGame.h"


class FloodField : public GameField {
public:
								FloodField();
	virtual						~FloodField();

			bool				Start(int side, const char* puzzle,
									const char* fills = "");
			const FloodGame&	Game() const { return fGame; }
			bool				StepMoves(MoveStep step);

protected:
	virtual	void				LayoutField();
	virtual	bool				DrawField(bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state);
	virtual	bool				FieldKey(char key);
	virtual	void				MoveCursor(int32 dx, int32 dy);
	virtual	void				PressCursor();
	virtual	void				FieldMouseDown(BPoint where,
									uint32 buttons);

private:
	struct Look {
		int				color;
		bool			flooded;
	};

			void				_Fill(int color);
			void				_Remember();
			BRect				_Frame(int index) const;
			void				_AddSquare(std::vector<Quad>& quads,
									int index, const Look& look,
									float alpha) const;

			FloodGame			fGame;
			std::vector<Look>	fBefore;
				// the last move, for its wave
			bigtime_t			fChangedAt;
			int					fCursor;
			float				fSquare;
			BPoint				fOrigin;
};


#endif	// FLOOD_FIELD_H
