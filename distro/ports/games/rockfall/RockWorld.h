/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The world of Rockfall: a ship, rocks and shots on a field whose edges
 * lead to the other side. The rules come from "asteroids" by Tsotchke: the
 * ship that turns, pushes and slows down by itself, round rocks that touch,
 * and 100 points. R5 adds the waves, rocks that break and three ships.
 */
#ifndef ROCK_WORLD_H
#define ROCK_WORLD_H


#include <stdint.h>

#include <random>
#include <vector>


class RockWorld {
public:
	enum {
		kHeight = 300,
			// units; the width follows the shape of the window
		kShips = 3,
		kMaxShots = 6,
		kCorners = 11,
			// of a rock
		kShipEvery = 10000
			// points for one ship more
	};
	enum Event {
		kFired = 1,
		kRockBroke = 2,
		kShipLost = 4,
		kWaveDone = 8,
		kNewShip = 16,
		kOver = 32
	};
	struct Input {
		float			turn;
							// -1 (left) to 1 (right)
		float			push;
							// 0 to 1
		bool			fire;
	};
	struct Vector {
		float			x;
		float			y;
	};
	struct Rock {
		Vector			place;
		Vector			speed;
		float			angle;
		float			spin;
		int				size;
							// 0 (small) to 2 (large)
		float			corners[kCorners];
							// how far each is from the middle, as a share
	};
	struct Shot {
		Vector			place;
		Vector			speed;
		float			life;
	};

								RockWorld();

			void				Start(float width, uint32_t seed);
			// The window got another shape; what is outside comes back in.
			void				SetWidth(float width);
			float				Width() const { return fWidth; }

			// At most 1/30 of a second. Returns the events, added up.
			uint32_t			Step(float seconds, const Input& input);

			const std::vector<Rock>& Rocks() const { return fRocks; }
			const std::vector<Shot>& Shots() const { return fShots; }
	static	float				RadiusOf(const Rock& rock);

			bool				HasShip() const { return fHasShip; }
			Vector				ShipPlace() const { return fPlace; }
			float				ShipAngle() const { return fAngle; }
			// Seconds that nothing can hit a new ship.
			float				SafeFor() const { return fSafe; }
			// Where the last rock broke, or the ship was lost.
			Vector				LastHit() const { return fHit; }

			int					Points() const { return fPoints; }
			int					Wave() const { return fWave; }
			int					Ships() const { return fShips; }
			bool				IsOver() const { return fOver; }

private:
			float				_Random(float from, float to);
			void				_AddRock(Vector place, int size);
			void				_StartWave();
			void				_NewShip();
			void				_Wrap(Vector& place, float margin) const;
			bool				_IsMiddleFree() const;

			float				fWidth;
			std::mt19937		fRandom;
			std::vector<Rock>	fRocks;
			std::vector<Shot>	fShots;
			bool				fHasShip;
			Vector				fPlace;
			Vector				fSpeed;
			float				fAngle;
			float				fSafe;
			float				fReload;
			float				fWait;
				// before the next ship or wave
			Vector				fHit;
			int					fPoints;
			int					fWave;
			int					fShips;
			bool				fOver;
};


#endif	// ROCK_WORLD_H
