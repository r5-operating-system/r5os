/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The numbers by which the files of the game are read: which tile, sprite
 * and sound is what.
 */
#ifndef REDROCKS_NUMBERS_H
#define REDROCKS_NUMBERS_H


#include <stdint.h>


// Places and distances are in 1/256 pixel, speeds in that per tick.
static const int32_t kPixel = 256;
static const int32_t kTile = 16 * kPixel;
static const int kTilePixels = 16;

static const int kViewWidth = 320;
static const int kViewHeight = 200;

// The clock of the game, and how much of it one update covers.
static const int kTimerRate = 1193182;
static const int kTimerPerTick = 8192;
static const int kTicksPerUpdate = 6;

static const int kTileCount = 611;
static const int kLevelCount = 16;
static const int kPartCount = 4;
static const int kKeyCount = 4;


// What a tile does.
enum TileAction {
	kActionInFront = -1,
	kActionInFrontWithHoles = -2,
	kActionNone = 0,
	kActionDeadly = 1,
	kActionFirstDoor = 2,
	kActionLastDoor = 5,
	kActionFirstPoints = 6,
	kActionLastPoints = 10,
	kActionFirstPart = 11,
	kActionLastPart = 14,
	kActionRaygun = 15,
	kActionPogo = 16,
	kActionExit = 17,
	kActionFirstKey = 18,
	kActionLastKey = 21,
	kActionStatue = 22,
	kActionSecretExit = 24,
	kActionLast = 26
};

// The top of a tile.
enum {
	kTopOpen = 0,
	kTopClosed = 1,
	kTopSlippery = 2,
	kTopSliding = 3
};

// Tiles the game puts down itself.
enum {
	kTileEmpty = 143,
	kTileEmptyDark = 276,
	kFirstDarkItem = 305,
	kTileStatueDone = 315,
	kTileStatueDoneDark = 434,
	kTileFallen = 155,
	kTileExitEdge = 160,
	kTileDone = 77,
	kTileDoneLarge = 78,
	kTilePartMissing = 321,
	kTilePartFound = 448,
	kTileKey = 424,
	kTileRaygun = 414,
	kTilePogo = 415,
	kTileStoneTop = 476,
	kTileStoneBottom = 489
};

// Sprites.
enum {
	kSpriteWalkRight = 0,
	kSpriteWalkLeft = 4,
	kSpriteJumpRight = 8,
	kSpriteJumpLeft = 14,
	kSpriteShootRight = 20,
	kSpriteShootLeft = 21,
	kSpriteDead = 22,
	kSpritePogoRight = 24,
	kSpritePogoLeft = 26,
	kSpriteFrozen = 28,
	kSpriteMelting = 31,
	kSpriteMapRight = 32,
	kSpriteMapDown = 36,
	kSpriteMapLeft = 40,
	kSpriteMapUp = 44,
	kSpriteYorpLook = 48,
	kSpriteYorpRight = 52,
	kSpriteYorpLeft = 54,
	kSpriteYorpStunned = 56,
	kSpriteYorpDead = 58,
	kSpriteGargLook = 60,
	kSpriteGargRight = 64,
	kSpriteGargLeft = 66,
	kSpriteGargDead = 68,
	kSpriteVorticonLeft = 70,
	kSpriteVorticonRight = 74,
	kSpriteVorticonLook = 78,
	kSpriteVorticonJumpRight = 80,
	kSpriteVorticonJumpLeft = 81,
	kSpriteVorticonDying = 82,
	kSpriteButlerRight = 88,
	kSpriteButlerLeft = 92,
	kSpriteButlerTurn = 96,
	kSpriteTankRight = 98,
	kSpriteTankLeft = 102,
	kSpriteTankTurn = 106,
	kSpriteShot = 108,
	kSpriteTankShot = 109,
	kSpriteHit = 110,
	kSpriteIce = 112,
	kSpriteIcePiece = 113,
	kSpriteChain = 114,
	kSpriteShipRight = 115,
	kSpriteShipLeft = 116,
	kSpriteSignMars = 117,
	kSpriteSignEarth = 118,

	kSpriteCount = 119
};

// Objects in a level.
enum {
	kObjectYorp = 1,
	kObjectGarg = 2,
	kObjectVorticon = 3,
	kObjectButler = 4,
	kObjectTank = 5,
	kObjectCannonUpRight = 6,
	kObjectCannonUp = 7,
	kObjectCannonDown = 8,
	kObjectCannonUpLeft = 9,
	kObjectChain = 10,
	kObjectStart = 255
};

// Objects on the map.
enum {
	kMapShip = 20,
	kMapTeleporter = 0x20,
	kMapCloses = 0x8000
};

// Sounds.
enum {
	kSoundMapStep = 1,
	kSoundMapBlocked = 2,
	kSoundEnterLevel = 3,
	kSoundStep = 4,
	kSoundWall = 5,
	kSoundJump = 6,
	kSoundLand = 7,
	kSoundDie = 8,
	kSoundPoints = 9,
	kSoundItem = 10,
	kSoundPart = 11,
	kSoundShot = 12,
	kSoundLevelDone = 15,
	kSoundGameOver = 16,
	kSoundTeleport = 18,
	kSoundIceBreaks = 19,
	kSoundCeiling = 21,
	kSoundCannon = 23,
	kSoundClick = 25,
	kSoundFall = 27,
	kSoundExtraKeen = 28,
	kSoundPushed = 29,
	kSoundOtherStep = 30,
	kSoundStunned = 31,
	kSoundKey = 32,
	kSoundDoor = 33,
	kSoundYorpDies = 34,
	kSoundGargDies = 35,
	kSoundNoShots = 36,
	kSoundHit = 37,
	kSoundTankShot = 38,
	kSoundVorticonDies = 39,
	kSoundFrozen = 40,
	kSoundKeensLeft = 41,

	kSoundCount = 63
};

// Large pictures.
enum {
	kPictureTitle = 0,
	kPictureCredits = 1,
	kPictureTitleLine = 2,
	kPictureLightOn = 12,
	kPictureLightOff = 13,

	kPictureCount = 18
};


#endif	// REDROCKS_NUMBERS_H
