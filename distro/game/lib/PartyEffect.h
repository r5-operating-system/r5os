/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BPartyEffect: pixel fireworks and confetti for the moment a
 * player wins (docs/LIBR5.md, "Game Kit"; R5Book game-kit.html).
 * libr5game.so. The pieces are squares that move with gravity; the effect
 * computes where each one is at a given time, and either draws them into a
 * BView or hands them to a program that draws them itself (with the GPU).
 * First user: Doubles' 2048 party.
 */
#ifndef _GAME_PARTY_EFFECT_H
#define _GAME_PARTY_EFFECT_H


#include <GraphicsDefs.h>
#include <OS.h>
#include <Point.h>
#include <Rect.h>


class BView;


namespace BGameKit {


struct party_piece {
	BPoint				center;
	float				size;
							// the side of the square
	float				angle;
							// turned by this many degrees (confetti)
	rgb_color			color;
							// alpha is how much of it shows now
};


class BPartyEffect {
public:
								BPartyEffect();
								~BPartyEffect();

			// The colours the pieces take in turn. The default is the R5
			// wave: R5 blue, sky blue, seafoam, gold, the tab yellow and
			// white.
			void				SetColors(const rgb_color* colors,
									int32 count);
			// Pixels per second per second, downwards. Default 160.
			void				SetGravity(float gravity);
			void				SetSeed(uint32 seed);

			// A burst of `count` pieces from `origin`, `delay` after
			// Start(), flying out at up to `speed` pixels per second, as
			// one firework.
			void				AddBurst(BPoint origin, int32 count,
									bigtime_t delay, float speed = 230);
			// `count` pieces that fall from above `area` to below it,
			// turning, each starting between `delay` and `delay + spread`.
			void				AddConfetti(BRect area, int32 count,
									bigtime_t delay, bigtime_t spread);
			void				MakeEmpty();

			// Every delay counts from here.
			void				Start(bigtime_t now);
			bool				IsRunning(bigtime_t now) const;
			// From Start() until the last piece is gone.
			bigtime_t			Duration() const;

			// The pieces that show at `now`: up to maxCount of them.
			// Returns how many show, which may be more than maxCount.
			int32				GetPieces(bigtime_t now,
									party_piece* pieces,
									int32 maxCount) const;
			// Draws the pieces that show at `now` as squares (confetti
			// turned), with alpha. The view's state is the same afterwards.
			void				Draw(BView* view, bigtime_t now) const;

private:
			struct Data;

								BPartyEffect(const BPartyEffect&);
			BPartyEffect&		operator=(const BPartyEffect&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_PARTY_EFFECT_H
