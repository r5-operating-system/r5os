/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * What the player sees when the ship is whole again.
 */
#ifndef REDROCKS_ENDING_H
#define REDROCKS_ENDING_H


#include <string>
#include <vector>

#include "Stage.h"


class Ending {
public:
							Ending(const GameData& data, SoundSink& sounds);

			// `key`: a key went down. It shows the whole text at once, and
			// then goes on.
			void			Update(bool key, int ticks);
			void			Draw(Canvas& canvas) const;
			bool			IsDone() const { return fScene == kDone; }

private:
	enum Scene {
		kAtShip = 0,
		kArriving,
			// the first path
		kCrossing,
			// on with the view
		kSignEarth,
		kFlyingLeft,
		kSignMars,
		kFlyingRight,
		kAtHome,
		kLastFlight,
		kDone
	};

			void			_Start(Scene scene);
			void			_NextText();
			// Types; true when the text was read.
			bool			_Type(bool key, int refreshes);
			// Goes along a path; true at its end.
			bool			_FollowPath(int path, int refreshes);
			void			_Cross();
			void			_Limit();
			void			_DrawText(Canvas& canvas) const;

			const GameData&	fData;
			SoundSink&		fSounds;
			Scene			fScene;
			double			fRefreshes;
				// not yet counted
			int				fTime;
				// in the scene, in refreshes
			int				fUpdates;
				// in the scene
			uint32_t		fTicks;
			size_t			fText;
				// the next one
			std::vector<std::string> fLines;
			int				fLetters;
				// to see
			int				fTypeTime;
			int				fReadTime;
			size_t			fStep;
			int				fStepTime;
			int				fShipX;
			int				fShipY;
			int				fViewX;
			int				fViewY;
			int				fShip;
			bool			fLight;
};


// Lines of at most `width` letters.
std::vector<std::string> wrap_text(const std::string& text, size_t width);


#endif	// REDROCKS_ENDING_H
