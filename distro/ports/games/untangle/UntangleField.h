/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Untangle.
 */
#ifndef UNTANGLE_FIELD_H
#define UNTANGLE_FIELD_H


#include <GameField.h>

#include "UntangleGame.h"


class UntangleField : public GameField {
public:
	typedef std::vector<UntangleGame::Place> PlaceList;

								UntangleField();
	virtual						~UntangleField();

			bool				Start(int points, const char* puzzle,
									const PlaceList* places = NULL);
			const UntangleGame&	Game() const { return fGame; }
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
			BPoint				_PointOf(UntangleGame::Place place) const;
			UntangleGame::Place	_PlaceOf(BPoint point) const;
			void				_FindCrossings();
			void				_Drop();

			UntangleGame		fGame;
			PlaceList			fPlaces;
				// as shown: one point may be on its way
			PlaceList			fBefore;
			bigtime_t			fChangedAt;
			std::vector<bool>	fCrossed;
			int					fHeld;
				// or -1
			bool				fDragging;
				// with the mouse
			BPoint				fGrip;
			int					fCursor;
			BRect				fArea;
				// the middles of the points stay in here
			float				fRadius;
};


#endif	// UNTANGLE_FIELD_H
