/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Peggy.
 */
#ifndef PEGGY_FIELD_H
#define PEGGY_FIELD_H


#include <GameField.h>

#include "PeggyGame.h"


class PeggyField : public GameField {
public:
								PeggyField();
	virtual						~PeggyField();

			void				Start(uint32 seed);
			bool				Restore(const int8_t* hidden,
									const int8_t* pegs, int turn);
			const PeggyGame&	Game() const { return fGame; }
			bool				StepMoves(MoveStep step);
			void				Check();

	virtual	void				MouseMoved(BPoint where, uint32 transit,
									const BMessage* dragMessage);
	virtual	void				MouseUp(BPoint where);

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
			BPoint				_At(float x, float y) const;
			BPoint				_Hole(int turn, int hole) const;
			BPoint				_Color(int color) const;
			BRect				_AnswerFrame() const;
			int					_HoleAt(BPoint where) const;
				// of this turn, or -1
			void				_Changed();

			PeggyGame			fGame;
			int					fCursor;
			int					fDragged;
				// a color, or -1
			int					fDragHole;
				// where it came from, or -1
			bool				fDragMoved;
			BPoint				fDragStart;
			BPoint				fPointer;
			bigtime_t			fCheckedAt;
			float				fUnit;
};


#endif	// PEGGY_FIELD_H
