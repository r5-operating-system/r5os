/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * BGameKit::BWaveEffect: pieces of a game that leave their places one by
 * one when a player wins and fly over the window in an R5 wave, turning
 * and fading at the end (docs/LIBR5.md, "Game Kit"; R5Book game-kit.html).
 * libr5game.so. The effect computes where each piece is at a given time;
 * the program draws its own pieces there. Next to BPartyEffect's
 * fireworks. First user: Patience's card wave (docs/design/PATIENCE.md,
 * choice 4).
 */
#ifndef _GAME_WAVE_EFFECT_H
#define _GAME_WAVE_EFFECT_H


#include <OS.h>
#include <Point.h>
#include <Rect.h>


namespace BGameKit {


struct wave_piece {
	BPoint				center;
	float				angle;
							// turned by this many degrees
	float				alpha;
							// 0 to 1: how much of it shows
	bool				flying;
							// false before it leaves its place
	uint8				_reserved[3];
};


class BWaveEffect {
public:
								BWaveEffect();
								~BWaveEffect();

			// The area the pieces fly over, normally the whole view.
			void				SetArea(BRect area);
			// The time between two pieces that leave (default 55 ms), and
			// the flight of one piece (default 1.5 s).
			void				SetTiming(bigtime_t interval,
									bigtime_t flight);

			// A piece at `center`; the pieces leave in the order they are
			// added, every other one to the other side. Returns its index.
			int32				AddPiece(BPoint center);
			int32				CountPieces() const;
			void				MakeEmpty();

			// Every time counts from here.
			void				Start(bigtime_t now);
			bool				IsRunning(bigtime_t now) const;
			// From Start() until the last piece is gone.
			bigtime_t			Duration() const;

			// Where the piece `index` is at `now`. B_BAD_INDEX for a piece
			// that does not exist.
			status_t			GetPiece(int32 index, bigtime_t now,
									wave_piece* piece) const;

private:
			struct Data;

								BWaveEffect(const BWaveEffect&);
			BWaveEffect&		operator=(const BWaveEffect&);

			Data*				fData;
			uint32				_reserved[4];
};


}	// namespace BGameKit


#endif	// _GAME_WAVE_EFFECT_H
