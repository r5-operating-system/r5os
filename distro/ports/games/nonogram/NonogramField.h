/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Nonogram.
 */
#ifndef NONOGRAM_FIELD_H
#define NONOGRAM_FIELD_H


#include <GameField.h>

#include "NonogramGame.h"


class NonogramField : public GameField {
public:
								NonogramField();
	virtual						~NonogramField();

			bool				Start(int side, const char* puzzle,
									const uint8_t* squares = NULL,
									size_t count = 0);
			const NonogramGame&	Game() const { return fGame; }
			bool				StepMoves(MoveStep step);
			// The cross of the game controller
			void				PushCross();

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
			int					_IndexAt(BPoint where) const;
			BRect				_Frame(int index) const;
			void				_Press(NonogramGame::Square square);
			void				_EndStroke();

			NonogramGame		fGame;
			int					fCursor;
			bool				fDragging;
			NonogramGame::Square fFrom;
			NonogramGame::Square fTo;
				// the stroke turns squares that are fFrom into fTo
			BPoint				fLast;
			float				fSquare;
			float				fGap;
				// after every fifth square
			BPoint				fOrigin;
};


#endif	// NONOGRAM_FIELD_H
