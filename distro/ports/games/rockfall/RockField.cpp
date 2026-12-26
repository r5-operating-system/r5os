/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The field of Rockfall.
 */


#include "RockField.h"

#include <InterfaceDefs.h>

#include <ctype.h>
#include <math.h>

#include <algorithm>

#include <GameDrawing.h>


using namespace GameDrawing;
using namespace GlassTiles;


static const rgb_color kRockLight = { 143, 200, 255, 255 };
static const rgb_color kShipLight = { 255, 210, 31, 255 };
static const rgb_color kFlameLight = { 255, 138, 74, 255 };
static const float kStepTime = 1 / 120.0f;
static const float kSparkTime = 0.6f;
static const int kStars = 70;


RockField::RockField()
	:
	ActionField("Rockfall", 480, 300),
	fKeys(0),
	fRandom(1),
	fScale(1)
{
	const RockWorld::Input none = { 0, 0, false };
	fController = none;
	fInput = none;
}


RockField::~RockField()
{
	StopAndJoin();
}


void
RockField::Start(uint32 seed)
{
	Change change(this);
	fWorld.Start(fWorld.Width(), seed);
	fSparks.clear();
	fKeys = 0;
	SetReady();
}


RockField::Score
RockField::GetScore()
{
	Change change(this);
	const Score score = { fWorld.Points(), fWorld.Wave(), fWorld.Ships() };
	return score;
}


void
RockField::SetController(const RockWorld::Input& input)
{
	LockScene();
	fController = input;
	UnlockScene();
}


void
RockField::ForgetKeys()
{
	const RockWorld::Input none = { 0, 0, false };
	LockScene();
	fKeys = 0;
	fController = none;
	UnlockScene();
}


// #pragma mark - drawing


void
RockField::LayoutField()
{
	if (Room().Width() < 1 || Room().Height() < 1)
		return;
	// The world is as wide as the window; on a very high one it is a square.
	fScale = std::min(Room().Height() / RockWorld::kHeight,
		Room().Width() / RockWorld::kHeight);
	const float height = RockWorld::kHeight * fScale;
	const float top = floorf((Room().Height() - height) / 2);
	SetBoard(BRect(0, top, Room().Width(), top + height));
	fWorld.SetWidth(Room().Width() / fScale);
}


BPoint
RockField::_At(float x, float y) const
{
	return BPoint(Board().left + x * fScale, Board().top + y * fScale);
}


void
RockField::_AddLight(std::vector<Quad>& quads, BPoint a, BPoint b,
	rgb_color color, float width, float alpha) const
{
	// Nothing shines outside the field.
	const float reach = 4 * fScale;
	BRect room = Board();
	room.InsetBy(width, width);
	if (!clip_line(room, std::max(0.0f, BoardCorner() - width), a, b))
		return;
	add_line_glow(quads, a, b, width, reach, color, 0.4f * alpha);
	add_line(quads, a, b, width, color, alpha);
}


void
RockField::_AddSparks(RockWorld::Vector place, int count, rgb_color color)
{
	for (int i = 0; i < count; i++) {
		const float angle = (fRandom() % 6283) / 1000.0f;
		const float speed = 40 + fRandom() % 110;
		Spark spark;
		spark.place = place;
		spark.speed.x = cosf(angle) * speed;
		spark.speed.y = sinf(angle) * speed;
		spark.age = 0;
		spark.color = color;
		fSparks.push_back(spark);
	}
}


void
RockField::_AddShip(std::vector<Quad>& quads, bigtime_t now,
	float alpha) const
{
	if (!fWorld.HasShip())
		return;
	// A new ship blinks as long as nothing can hit it.
	if (fWorld.SafeFor() > 0 && IsRunningLocked()
		&& now / 110000 % 2 != 0)
		alpha *= 0.3f;
	const float turnX = cosf(fWorld.ShipAngle());
	const float turnY = sinf(fWorld.ShipAngle());
	const RockWorld::Vector place = fWorld.ShipPlace();
	static const float kHull[4][2] = { { 17, 0 }, { -11, -10 }, { -6, 0 },
		{ -11, 10 } };
	static const float kFlame[3][2] = { { -9, -5 }, { -22, 0 }, { -9, 5 } };
	BPoint hull[4];
	for (int i = 0; i < 4; i++) {
		hull[i] = _At(place.x + kHull[i][0] * turnX - kHull[i][1] * turnY,
			place.y + kHull[i][0] * turnY + kHull[i][1] * turnX);
	}
	if (fInput.push > 0 && now / 40000 % 3 != 0) {
		BPoint flame[3];
		for (int i = 0; i < 3; i++) {
			flame[i] = _At(place.x + kFlame[i][0] * turnX
					- kFlame[i][1] * turnY,
				place.y + kFlame[i][0] * turnY + kFlame[i][1] * turnX);
		}
		_AddLight(quads, flame[0], flame[1], kFlameLight, 2 * fScale, alpha);
		_AddLight(quads, flame[1], flame[2], kFlameLight, 2 * fScale, alpha);
	}
	for (int i = 0; i < 4; i++) {
		_AddLight(quads, hull[i], hull[(i + 1) % 4], kShipLight,
			2.2f * fScale, alpha);
	}
}


bool
RockField::DrawField(bigtime_t now, float alpha, Atlas& atlas,
	std::vector<Quad>& quads, SceneState& state)
{
	// A slow frame is made up for, but not more than a tenth of a second.
	const float passed = std::min(Advance(now), 0.1f);
	if (passed > 0 || IsRunningLocked())
		state = kSceneMoving;
	const RockWorld::Input none = { 0, 0, false };
	fInput = IsRunningLocked() ? fController : none;
	if (IsRunningLocked()) {
		if ((fKeys & kKeyLeft) != 0)
			fInput.turn -= 1;
		if ((fKeys & kKeyRight) != 0)
			fInput.turn += 1;
		if ((fKeys & kKeyPush) != 0)
			fInput.push = 1;
		if ((fKeys & kKeyFire) != 0)
			fInput.fire = true;
	}
	const int steps = passed > 0 ? (int)ceilf(passed / kStepTime) : 0;
	for (int i = 0; i < steps; i++) {
		const uint32 events = fWorld.Step(passed / steps, fInput);
		Report(events);
		if ((events & RockWorld::kRockBroke) != 0)
			_AddSparks(fWorld.LastHit(), 9, kRockLight);
		if ((events & RockWorld::kShipLost) != 0)
			_AddSparks(fWorld.LastHit(), 26, kShipLight);
		if ((events & RockWorld::kOver) != 0)
			SetOver();
	}
	for (size_t i = 0; i < fSparks.size();) {
		Spark& spark = fSparks[i];
		spark.age += passed;
		spark.place.x += spark.speed.x * passed;
		spark.place.y += spark.speed.y * passed;
		if (spark.age >= kSparkTime)
			fSparks.erase(fSparks.begin() + i);
		else
			i++;
	}

	add_field(quads, Board(), IsDark(), alpha, BoardCorner());
	std::minstd_rand stars(11);
	for (int i = 0; i < kStars; i++) {
		const float x = (stars() % 9600 + 200) / 10000.0f;
		const float y = (stars() % 9600 + 200) / 10000.0f;
		const float size = (1 + stars() % 10 / 6.0f) * std::max(0.8f, fScale);
		const float light = 0.22f + stars() % 45 / 100.0f;
		quads.push_back(make_quad(kQuadFill, centered(
			Board().left + x * Board().Width(),
			Board().top + y * Board().Height(), size, size), kWhite,
			light * alpha, size / 2));
	}

	const std::vector<RockWorld::Rock>& rocks = fWorld.Rocks();
	for (size_t i = 0; i < rocks.size(); i++) {
		const RockWorld::Rock& rock = rocks[i];
		const float radius = RockWorld::RadiusOf(rock);
		// A little blue inside, gone before the rock crosses the edge
		const float edge = std::min(
			std::min(rock.place.x, fWorld.Width() - rock.place.x),
			std::min(rock.place.y, RockWorld::kHeight - rock.place.y));
		const float inside = std::max(0.0f,
			std::min((edge - radius) / 12, 1.0f));
		const BPoint middle = _At(rock.place.x, rock.place.y);
		if (inside > 0) {
			const float size = 1.5f * radius * fScale;
			quads.push_back(make_quad(kQuadShadow, centered(middle.x,
				middle.y, size, size), kR5Blue, 0.22f * inside * alpha,
				size / 2, 0.2f * radius * fScale));
		}
		BPoint corners[RockWorld::kCorners];
		for (int j = 0; j < RockWorld::kCorners; j++) {
			const float angle = rock.angle
				+ j * 2 * (float)M_PI / RockWorld::kCorners;
			corners[j] = _At(rock.place.x + cosf(angle) * radius
					* rock.corners[j],
				rock.place.y + sinf(angle) * radius * rock.corners[j]);
		}
		for (int j = 0; j < RockWorld::kCorners; j++) {
			_AddLight(quads, corners[j],
				corners[(j + 1) % RockWorld::kCorners], kRockLight,
				1.8f * fScale, alpha);
		}
	}

	for (size_t i = 0; i < fSparks.size(); i++) {
		const Spark& spark = fSparks[i];
		_AddLight(quads, _At(spark.place.x, spark.place.y),
			_At(spark.place.x + spark.speed.x * 0.05f,
				spark.place.y + spark.speed.y * 0.05f), spark.color,
			1.5f * fScale, (1 - spark.age / kSparkTime) * alpha);
	}
	const std::vector<RockWorld::Shot>& shots = fWorld.Shots();
	for (size_t i = 0; i < shots.size(); i++) {
		const BPoint at = _At(shots[i].place.x, shots[i].place.y);
		_AddLight(quads, at, at + BPoint(0.1f, 0), kWhite, 4 * fScale,
			alpha);
	}
	_AddShip(quads, now, alpha);
	return DrawSign(alpha, atlas, quads);
}


// #pragma mark - input


uint32
RockField::_KeyBit(char key)
{
	switch (tolower(key)) {
		case B_LEFT_ARROW:
		case 'a':
			return kKeyLeft;
		case B_RIGHT_ARROW:
		case 'd':
			return kKeyRight;
		case B_UP_ARROW:
		case 'w':
			return kKeyPush;
		case B_SPACE:
			return kKeyFire;
	}
	return 0;
}


bool
RockField::FieldKey(char key)
{
	if (tolower(key) == 'p' || key == B_ESCAPE) {
		if (!IsKeyRepeat())
			TogglePause();
		return true;
	}
	const uint32 bit = _KeyBit(key);
	if (bit == 0)
		return false;
	LockScene();
	fKeys |= bit;
	UnlockScene();
	Run();
	return true;
}


void
RockField::KeyUp(const char* bytes, int32 numBytes)
{
	const uint32 bit = _KeyBit(bytes[0]);
	if (bit != 0) {
		LockScene();
		fKeys &= ~bit;
		UnlockScene();
		return;
	}
	ActionField::KeyUp(bytes, numBytes);
}
