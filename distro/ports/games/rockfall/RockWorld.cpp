/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The world of Rockfall.
 */


#include "RockWorld.h"

#include <math.h>

#include <algorithm>


namespace {


const float kRockRadius[3] = { 13, 24, 42 };
const int kRockPoints[3] = { 100, 50, 20 };
const float kRockSpeed[3] = { 74, 50, 30 };
const float kShipRadius = 10;
const float kTurnSpeed = 4;
	// radians in a second: 0.2 for every 50 ms
const float kPushSpeed = 260;
const float kSlowDown = 0.67f;
	// what is left of the speed after a second: 0.98 for every 50 ms
const float kMaxSpeed = 330;
const float kShotSpeed = 340;
const float kShotLife = 0.85f;
const float kReloadTime = 0.19f;
const float kSafeTime = 2.2f;
const float kShipWait = 1.2f;
const float kWaveWait = 1.6f;
const int kMostRocks = 11;
	// at the start of a wave


float
distance(const RockWorld::Vector& a, const RockWorld::Vector& b)
{
	return hypotf(a.x - b.x, a.y - b.y);
}


}	// namespace


RockWorld::RockWorld()
{
	Start(480, 1);
}


void
RockWorld::Start(float width, uint32_t seed)
{
	fRandom.seed(seed);
	fWidth = std::max(width, (float)kHeight);
	fRocks.clear();
	fShots.clear();
	fPoints = 0;
	fWave = 0;
	fShips = kShips;
	fOver = false;
	fWait = 0;
	fHit.x = fWidth / 2;
	fHit.y = kHeight / 2;
	_NewShip();
	_StartWave();
}


void
RockWorld::SetWidth(float width)
{
	const float before = fWidth;
	fWidth = std::max(width, (float)kHeight);
	// Everything keeps its part of the width, so a ship in the middle stays
	// there.
	fPlace.x *= fWidth / before;
	_Wrap(fPlace, 0);
	for (size_t i = 0; i < fRocks.size(); i++) {
		fRocks[i].place.x *= fWidth / before;
		_Wrap(fRocks[i].place, RadiusOf(fRocks[i]));
	}
	for (size_t i = 0; i < fShots.size(); i++) {
		fShots[i].place.x *= fWidth / before;
		_Wrap(fShots[i].place, 0);
	}
}


float
RockWorld::_Random(float from, float to)
{
	return from + (to - from) * (fRandom() % 10001) / 10000.0f;
}


float
RockWorld::RadiusOf(const Rock& rock)
{
	return kRockRadius[rock.size];
}


void
RockWorld::_AddRock(Vector place, int size)
{
	Rock rock;
	rock.place = place;
	rock.size = size;
	_Wrap(rock.place, RadiusOf(rock));
	const float direction = _Random(0, 2 * M_PI);
	const float speed = kRockSpeed[size] * _Random(0.7f, 1.3f)
		* (1 + 0.05f * std::min(fWave, 10));
	rock.speed.x = cosf(direction) * speed;
	rock.speed.y = sinf(direction) * speed;
	rock.angle = _Random(0, 2 * M_PI);
	rock.spin = _Random(-1.1f, 1.1f);
	for (int i = 0; i < kCorners; i++)
		rock.corners[i] = _Random(0.76f, 1.08f);
	fRocks.push_back(rock);
}


void
RockWorld::_StartWave()
{
	fWave++;
	const int count = std::min(3 + fWave, kMostRocks);
	for (int i = 0; i < count; i++) {
		// From the edges, so never on the ship at once.
		Vector place;
		const Vector middle = { fWidth / 2, kHeight / 2 };
		do {
			place.x = _Random(0, fWidth);
			place.y = _Random(0, kHeight);
		} while (distance(place, middle) < 110
			|| (fHasShip && distance(place, fPlace) < 110));
		_AddRock(place, 2);
	}
	fSafe = std::max(fSafe, 1.0f);
}


void
RockWorld::_NewShip()
{
	fHasShip = true;
	fPlace.x = fWidth / 2;
	fPlace.y = kHeight / 2;
	fSpeed.x = 0;
	fSpeed.y = 0;
	fAngle = -M_PI / 2;
	fSafe = kSafeTime;
	fReload = 0;
}


void
RockWorld::_Wrap(Vector& place, float margin) const
{
	const float width = fWidth + 2 * margin;
	const float height = kHeight + 2 * margin;
	place.x = fmodf(place.x + margin, width);
	if (place.x < 0)
		place.x += width;
	place.x -= margin;
	place.y = fmodf(place.y + margin, height);
	if (place.y < 0)
		place.y += height;
	place.y -= margin;
}


bool
RockWorld::_IsMiddleFree() const
{
	const Vector middle = { fWidth / 2, kHeight / 2 };
	for (size_t i = 0; i < fRocks.size(); i++) {
		if (distance(fRocks[i].place, middle) < RadiusOf(fRocks[i]) + 50)
			return false;
	}
	return true;
}


uint32_t
RockWorld::Step(float seconds, const Input& input)
{
	uint32_t events = 0;
	seconds = std::max(0.0f, std::min(seconds, 1 / 30.0f));

	for (size_t i = 0; i < fRocks.size(); i++) {
		Rock& rock = fRocks[i];
		rock.place.x += rock.speed.x * seconds;
		rock.place.y += rock.speed.y * seconds;
		rock.angle += rock.spin * seconds;
		_Wrap(rock.place, RadiusOf(rock));
	}
	for (size_t i = 0; i < fShots.size();) {
		Shot& shot = fShots[i];
		shot.place.x += shot.speed.x * seconds;
		shot.place.y += shot.speed.y * seconds;
		shot.life -= seconds;
		_Wrap(shot.place, 0);
		if (shot.life <= 0)
			fShots.erase(fShots.begin() + i);
		else
			i++;
	}
	if (fOver)
		return 0;

	if (fHasShip) {
		fAngle += std::max(-1.0f, std::min(input.turn, 1.0f)) * kTurnSpeed
			* seconds;
		const float push = std::max(0.0f, std::min(input.push, 1.0f))
			* kPushSpeed * seconds;
		fSpeed.x += cosf(fAngle) * push;
		fSpeed.y += sinf(fAngle) * push;
		const float slower = powf(kSlowDown, seconds);
		fSpeed.x *= slower;
		fSpeed.y *= slower;
		const float speed = hypotf(fSpeed.x, fSpeed.y);
		if (speed > kMaxSpeed) {
			fSpeed.x *= kMaxSpeed / speed;
			fSpeed.y *= kMaxSpeed / speed;
		}
		fPlace.x += fSpeed.x * seconds;
		fPlace.y += fSpeed.y * seconds;
		_Wrap(fPlace, 0);
		fSafe = std::max(0.0f, fSafe - seconds);
		fReload = std::max(0.0f, fReload - seconds);
		if (input.fire && fReload == 0 && fShots.size() < kMaxShots) {
			const Vector ahead = { cosf(fAngle), sinf(fAngle) };
			Shot shot;
			shot.place.x = fPlace.x + ahead.x * 18;
			shot.place.y = fPlace.y + ahead.y * 18;
			shot.speed.x = fSpeed.x + ahead.x * kShotSpeed;
			shot.speed.y = fSpeed.y + ahead.y * kShotSpeed;
			shot.life = kShotLife;
			fShots.push_back(shot);
			fReload = kReloadTime;
			events |= kFired;
		}
	}

	for (size_t i = 0; i < fShots.size();) {
		size_t hit = 0;
		while (hit < fRocks.size() && distance(fShots[i].place,
				fRocks[hit].place) > RadiusOf(fRocks[hit]) + 2)
			hit++;
		if (hit == fRocks.size()) {
			i++;
			continue;
		}
		const Rock rock = fRocks[hit];
		fShots.erase(fShots.begin() + i);
		fRocks.erase(fRocks.begin() + hit);
		const int before = fPoints / kShipEvery;
		fPoints += kRockPoints[rock.size];
		if (fPoints / kShipEvery > before) {
			fShips++;
			events |= kNewShip;
		}
		fHit = rock.place;
		events |= kRockBroke;
		if (rock.size > 0) {
			_AddRock(rock.place, rock.size - 1);
			_AddRock(rock.place, rock.size - 1);
		}
	}

	if (fHasShip && fSafe == 0) {
		for (size_t i = 0; i < fRocks.size(); i++) {
			if (distance(fPlace, fRocks[i].place)
					> RadiusOf(fRocks[i]) * 0.92f + kShipRadius * 0.8f)
				continue;
			fHasShip = false;
			fHit = fPlace;
			fShips--;
			fWait = kShipWait;
			events |= kShipLost;
			if (fShips == 0) {
				fOver = true;
				return events | kOver;
			}
			break;
		}
	}
	if (!fHasShip) {
		fWait -= seconds;
		if (fWait <= 0 && _IsMiddleFree()) {
			_NewShip();
			fWait = 0;
		}
	} else if (fRocks.empty()) {
		if (fWait <= 0) {
			fWait = kWaveWait;
			events |= kWaveDone;
		} else {
			fWait -= seconds;
			if (fWait <= 0) {
				fWait = 0;
				_StartWave();
			}
		}
	}
	return events;
}
