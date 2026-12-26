/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The buttons for fingers.
 */


#include "TouchPad.h"

#include <algorithm>
#include <math.h>

#include "Stage.h"


// A finger is on a button a little outside it too.
static const float kReach = 1.2f;
// The middle of the circle gives no direction, by its radius.
static const float kQuietPart = 0.25f;


TouchPad::TouchPad()
	:
	fParts()
{
}


void
TouchPad::SetSize(float width, float height, float button)
{
	// Everything fits: at most a sixth of the width for a button.
	const float radius = std::min(button, std::min(width / 6, height / 4))
		/ 2;
	const float gap = radius / 2;
	const float circle = radius * 1.8f;
	fParts[kTouchDirections] = { gap + circle, height - gap - circle,
		circle };
	fParts[kTouchJump] = { width - gap - radius,
		height - gap - radius, radius };
	fParts[kTouchPogo] = { width - 2 * gap - 3 * radius,
		height - gap - radius, radius };
	fParts[kTouchShoot] = { width - gap - radius,
		height - 2 * gap - 3 * radius, radius };
}


int
TouchPad::_PartOf(float x, float y) const
{
	int best = kNoTouchPart;
	float nearest = kReach;
	for (int i = 0; i < kTouchPartCount; i++) {
		if (fParts[i].radius <= 0)
			continue;
		const float distance = hypotf(x - fParts[i].x, y - fParts[i].y)
			/ fParts[i].radius;
		if (distance <= nearest) {
			nearest = distance;
			best = i;
		}
	}
	return best;
}


bool
TouchPad::Down(int32_t id, float x, float y)
{
	Up(id);
	const int part = _PartOf(x, y);
	if (part == kNoTouchPart)
		return false;
	const Finger finger = { id, part, x, y };
	fFingers.push_back(finger);
	return true;
}


void
TouchPad::Move(int32_t id, float x, float y)
{
	for (Finger& finger : fFingers) {
		if (finger.id != id)
			continue;
		finger.x = x;
		finger.y = y;
		// The thumb on the directions keeps them, also outside the circle;
		// one on a button can slide to the next.
		if (finger.part != kTouchDirections) {
			const int part = _PartOf(x, y);
			if (part != kTouchDirections)
				finger.part = part;
		}
	}
}


void
TouchPad::Up(int32_t id)
{
	fFingers.erase(std::remove_if(fFingers.begin(), fFingers.end(),
		[id](const Finger& finger) { return finger.id == id; }),
		fFingers.end());
}


bool
TouchPad::IsPressed(int part) const
{
	return std::any_of(fFingers.begin(), fFingers.end(),
		[part](const Finger& finger) { return finger.part == part; });
}


void
TouchPad::AddTo(Input& input) const
{
	input.jump |= IsPressed(kTouchJump);
	input.pogo |= IsPressed(kTouchPogo);
	input.shoot |= IsPressed(kTouchShoot);
	const Circle& circle = fParts[kTouchDirections];
	for (const Finger& finger : fFingers) {
		if (finger.part != kTouchDirections)
			continue;
		const float dx = finger.x - circle.x;
		const float dy = finger.y - circle.y;
		const float length = hypotf(dx, dy);
		if (length < circle.radius * kQuietPart)
			continue;
		// Eight directions: one that is less than a third of the way, does
		// not count.
		const float least = length * 0.38f;
		input.left |= dx < -least;
		input.right |= dx > least;
		input.up |= dy < -least;
		input.down |= dy > least;
	}
}
