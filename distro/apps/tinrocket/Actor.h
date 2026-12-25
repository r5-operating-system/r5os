/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: something that moves, and the numbers of the movement.
 * Places are in 1/256 pixel, so a tile is 4096; speeds are per tick, and
 * there are 140 ticks in a second. docs/design/TIN-ROCKET.md says which
 * numbers were measured and which were guessed.
 */
#ifndef ACTOR_H
#define ACTOR_H


#include <stdint.h>


namespace TinRocket {


static const int32_t kPixel = 256;
static const int32_t kTileSide = 16 * kPixel;

static const int32_t kGravity = 3;
static const int32_t kFastestFall = 200;
static const int32_t kFastestRise = -400;


enum ActorKind {
	kHero,
	kYorp,
	kGarg,
	kVorticon,
	kButler,
	kTank,
	kCannon,
	kChain,
	kHeroShot,
	kTankShot,
	kIceShot,
	kSpark,
	kIceChip
};

enum ActorState {
	kWalking,
	kCrouching,
		// before a jump
	kInAir,
	kShooting,
	kPogoDown,
	kPogoUp,
	kFrozen,
	kLeaving,
	kLooking,
	kCharging,
	kStunned,
	kPausing,
	kDying,
	kDead
};


struct Actor {
								Actor(ActorKind kind = kHero);

			void				SetState(ActorState state, int32_t timer = 0)
									{ this->state = state;
										this->timer = timer; }

			ActorKind			kind;
			ActorState			state;
			int32_t				x;
			int32_t				y;
			int32_t				speedX;
			int32_t				speedY;
			int32_t				facing;
				// -1 left, 1 right
			int32_t				timer;
				// ticks, in this state
			int32_t				clock;
				// ticks, for the pictures
			int32_t				sprite;
			int32_t				variant;
				// which way a cannon points
			int32_t				strength;
				// shots a vorticon still stands
			bool				acted;
				// did its one thing in this state: a jump, a shot
};


// `value`, `step` nearer to `target`.
int32_t move_toward(int32_t value, int32_t target, int32_t step);


}	// namespace TinRocket


#endif	// ACTOR_H
