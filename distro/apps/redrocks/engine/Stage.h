/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * One level that is being played: its tiles, Keen, what lives in it, and
 * the part of it that is in view.
 */
#ifndef REDROCKS_STAGE_H
#define REDROCKS_STAGE_H


#include <memory>
#include <vector>

#include "Actor.h"
#include "Canvas.h"
#include "Keen.h"
#include "Motion.h"
#include "Progress.h"
#include "Random.h"


// What the person holds down.
struct Input {
	bool		left = false;
	bool		right = false;
	bool		up = false;
	bool		down = false;
	bool		jump = false;
	bool		pogo = false;
	bool		shoot = false;
};

class SoundSink {
public:
	virtual					~SoundSink() {}
	virtual	void			PlaySound(int number) = 0;
};

// The part of a world that is seen.
struct View {
	int32_t		x = 0;
	int32_t		y = 0;

	// `columns` and `rows` before a place, at the start.
	void Center(const Level& level, int32_t placeX, int32_t placeY,
		int columns, int rows);
	// Goes along with something that moved by `dx`, `dy` to a place, when
	// that comes near an edge.
	void Follow(const Level& level, int32_t placeX, int32_t placeY,
		int32_t dx, int32_t dy);

private:
	void _Limit(const Level& level);
};


enum StageResult {
	kStagePlaying = 0,
	kStageDone,
	kStageSecret,
		// out by the hidden way
	kStageLost
};


class Stage {
public:
							// `number` counts from 1.
							Stage(const GameData& data, int number,
								Progress& progress, SoundSink& sounds,
								uint32_t seed);
							~Stage();

			void			Update(const Input& input, int ticks);
			void			Draw(Canvas& canvas) const;

			StageResult		Result() const { return fResult; }
			int				Number() const { return fNumber; }
			// True once after a statue was touched.
			bool			TakeMessage();
			// The colour round the picture.
			uint8_t			BorderColour() const;
			const bool*		Keys() const { return fKeys; }

	// For Keen and the creatures.
			const GameData&	Data() const { return fData; }
			const Level&	World() const { return fLevel; }
			Progress&		Game() { return fProgress; }
			class Keen&		Keen() { return fKeen; }
			const View&		Seen() const { return fView; }
			Random&			Chance() { return fRandom; }
			void			Play(int sound) { fSounds.PlaySound(sound); }
			void			Finish(StageResult result);

			// Added behind what is there: drawn under it.
			void			Add(Actor* actor);
			const std::vector<std::unique_ptr<Actor> >& Actors() const
								{ return fActors; }

			// Keen touches a tile: points, things, statues, danger.
			void			Touch(int column, int row);
			bool			HasKeyFor(int column, int row) const;
			void			OpenDoor(int column, int row);
			void			DropStone(int column, int row);
			void			FlashBorder() { fFlash = kFlashTicks; }
			int				VorticonStrength() const;

private:
	struct Cannon {
		int			column;
		int			row;
		int			direction;
	};
	struct SinkingDoor {
		int			column;
		int			row;
		std::vector<int> tiles;
		int			ticks;
	};
	struct Stone {
		int			column = 0;
		int			row = 0;
		int			ticks = 0;
		int			left = 0;
			// rows to fall
	};

	static	const int		kFlashTicks = 300;

			void			_AddObjects();
			void			_AddPoints(int32_t points);
			void			_FireCannons(int ticks);
			void			_MoveStone(int ticks);
			void			_UpdateActors(int ticks);
			bool			_IsNear(const Body& body) const;
			bool			_IsFar(const Body& body) const;

			const GameData&	fData;
			const int		fNumber;
			Progress&		fProgress;
			SoundSink&		fSounds;
			Random			fRandom;
			Level			fLevel;
			class Keen		fKeen;
			View			fView;
			std::vector<std::unique_ptr<Actor> > fActors;
			std::vector<Cannon> fCannons;
			std::vector<SinkingDoor> fDoors;
			Stone			fStone;
			bool			fKeys[kKeyCount];
			int				fCannonTicks;
			int				fFlash;
			uint32_t		fTicks;
			bool			fMessage;
			StageResult		fResult;
};


#endif	// REDROCKS_STAGE_H
