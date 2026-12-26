/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What flies through a level: shots, blocks of ice and their pieces.
 */
#ifndef REDROCKS_SHOTS_H
#define REDROCKS_SHOTS_H


#include "Actor.h"


// A shot of Keen or of a tank.
class Shot : public Actor {
public:
	// From someone who looks in `direction`, `down` under the top of its
	// picture. With a wall beside it the shot hits at once.
	static	void			Fire(Stage& stage, const Body& from,
								int direction, int32_t down, bool ofTank);

	virtual	void			Sleep() { Remove(); }
	virtual	void			Update(Stage& stage, int ticks);

private:
							Shot(Stage& stage, int32_t x, int32_t y,
								int direction, bool ofTank);
			void			_Burst(Stage& stage);

			const bool		fOfTank;
			bool			fBurst;
};


class IceBlock : public Actor {
public:
							IceBlock(Stage& stage, int column, int row,
								int vx, int vy);

	virtual	void			Sleep() { Remove(); }
	virtual	void			Update(Stage& stage, int ticks);
};


class IcePiece : public Actor {
public:
							IcePiece(Stage& stage, const Body& block, int vx,
								int vy);

	virtual	void			Sleep() { Remove(); }
	virtual	void			Update(Stage& stage, int ticks);
};


#endif	// REDROCKS_SHOTS_H
