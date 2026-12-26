/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Snake: one smooth snake of glass.
 */
#ifndef SNAKE_FIELD_H
#define SNAKE_FIELD_H


#include <ActionField.h>

#include "SnakeGame.h"


class SnakeField : public ActionField {
public:
								SnakeField();
	virtual						~SnakeField();

			// `step` is the time the snake takes for one square.
			void				Start(uint32 seed, bigtime_t step);
			int					Eggs();
			// From a key or a controller; also starts the game.
			void				Steer(SnakeGame::Direction direction);

protected:
	virtual	void				LayoutField();
	virtual	bool				DrawField(bigtime_t now, float alpha,
									Atlas& atlas, std::vector<Quad>& quads,
									SceneState& state);
	virtual	bool				FieldKey(char key);

private:
			void				_AddSnake(std::vector<Quad>& quads,
									bigtime_t now, float alpha) const;
			BPoint				_Middle(SnakeGame::Cell cell) const;

			SnakeGame			fGame;
			float				fStepTime;
				// seconds
			float				fIntoStep;
				// seconds since the last one
			bigtime_t			fAteAt;
			BPoint				fAteWhere;
			bigtime_t			fDiedAt;
			float				fSquare;
};


#endif	// SNAKE_FIELD_H
