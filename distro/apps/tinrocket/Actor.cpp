/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: something that moves.
 */


#include "Actor.h"

#include <algorithm>


namespace TinRocket {


Actor::Actor(ActorKind kind)
	:
	kind(kind),
	state(kWalking),
	x(0),
	y(0),
	speedX(0),
	speedY(0),
	facing(1),
	timer(0),
	clock(0),
	sprite(0),
	variant(0),
	strength(0),
	acted(false)
{
}


int32_t
move_toward(int32_t value, int32_t target, int32_t step)
{
	return value < target ? std::min(value + step, target)
		: std::max(value - step, target);
}


}	// namespace TinRocket
