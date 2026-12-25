/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the player sees when the ship is whole again: a list of steps, one
 * after the other.
 */
#ifndef REDROCKS_ENDING_H
#define REDROCKS_ENDING_H


#include <string>
#include <vector>

#include "Stage.h"


class Ending {
public:
							Ending(const GameData& data, SoundSink& sounds);

			// `key`: a key went down. It ends the present step, and the
			// first flight as a whole.
			void			Update(bool key, int ticks);
			void			Draw(Canvas& canvas) const;
			bool			IsDone() const;

private:
	enum Scene {
		kAtShip = 0,
		kFlight,
		kFinale,
		kLastFlight
	};

			void			_Next();
			// Does the steps that take no time.
			void			_Go();
			// One update of the present step; true when it is over.
			bool			_Work(int refreshes);
			void			_Skip();

			void			_OpenBox(int box);
			void			_CloseBox();
			bool			_Type();
			bool			_FollowPath(int path, int refreshes);
			bool			_Cross();
			void			_LimitView();
			void			_DrawBox(Canvas& canvas) const;

			const GameData&	fData;
			SoundSink&		fSounds;
			Canvas			fPage;
				// the finale, with what was drawn on it
			Scene			fScene;
			size_t			fStep;
			double			fRefreshes;
				// not yet counted
			int				fTime;
				// in the step, in refreshes
			int				fUpdates;
				// in the step
			uint32_t		fTicks;

			int				fBox;
				// -1 for none
			std::string		fText;
			size_t			fTyped;
				// so many letters are to see
			size_t			fToType;
				// after these the rest comes at once

			size_t			fPathStep;
			int				fPathTime;
			int				fShipX;
			int				fShipY;
			int				fViewX;
			int				fViewY;
			int				fShip;
				// the sprite
			int				fSign;
				// the sprite, 0 for none
};


#endif	// REDROCKS_ENDING_H
