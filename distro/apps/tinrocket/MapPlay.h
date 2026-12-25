/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Tin Rocket: the world map: walking about, entering levels, the two
 * teleporters and the ship.
 */
#ifndef MAP_PLAY_H
#define MAP_PLAY_H


#include "Canvas.h"
#include "Field.h"
#include "GameTypes.h"


namespace TinRocket {


enum MapAction {
	kMapGoesOn,
	kMapEntersLevel,
	kMapAtShip
};


class MapPlay {
public:
								MapPlay(const GameData& data,
									Progress& progress, SoundListener& sounds);

			MapAction			Step(int32_t ticks, const Input& input);
			void				Draw(Canvas& canvas) const;

			int32_t				LevelHere() const;
				// the level at the hero's place that is not done, or 0
			const Actor&		Hero() const { return fHero; }

private:
								MapPlay(const MapPlay&);
			MapPlay&			operator=(const MapPlay&);

			bool				_IsFree(int32_t x, int32_t y) const;
			bool				_IsOpen(int32_t column, int32_t row) const;
			bool				_Walk(int32_t dx, int32_t dy);
			int32_t				_ObjectHere() const;
			MapAction			_Enter();
			void				_KeepPlace();
			void				_DrawDoneMarks(Canvas& canvas, int32_t viewX,
									int32_t viewY) const;

			const GameData&		fData;
			const LevelMap&		fMap;
			Progress&			fProgress;
			SoundListener&		fSounds;

			Actor				fHero;
			int32_t				fFacingSprite;
			int32_t				fClock;
			int32_t				fSoundClock;
};


}	// namespace TinRocket


#endif	// MAP_PLAY_H
