/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Flood: the area that grows from the left top corner.
 */
#ifndef FLOOD_GAME_H
#define FLOOD_GAME_H


#include <stdint.h>

#include <string>
#include <vector>

#include <MoveHistory.h>


class FloodGame {
public:
	enum {
		kColors = 6,
		kMaxSide = 24
	};

								FloodGame();

			// A puzzle as Simon Tatham's flood.c describes it: the colors
			// of all squares, a comma and the number of moves. False, and
			// nothing changes, when `puzzle` is not one of `side`.
			bool				Start(int side, const char* puzzle);

			int					Side() const { return fSide; }
			int					Limit() const { return fLimit; }
			int					Moves() const
									{ return (int)fHistory.Moves(); }
			int					ColorAt(int index) const
									{ return fHistory.Now()[index]; }
			// Whether the square belongs to the area that grows.
			bool				IsFlooded(int index) const
									{ return fFlooded[index]; }
			int					CountFlooded() const;
			// The colors of the moves so far, one digit each.
			std::string			Fills() const;

			// False when nothing changes.
			bool				Fill(int color);
			bool				Undo();
			bool				Redo();
			bool				Restart();
			bool				CanUndo() const
									{ return fHistory.CanUndo(); }
			bool				CanRedo() const
									{ return fHistory.CanRedo(); }

			bool				IsSolved() const;
			// The moves are used up.
			bool				IsLost() const
									{ return !IsSolved()
										&& Moves() >= fLimit; }

private:
			void				_FindFlooded();

			int					fSide;
			int					fLimit;
			MoveHistory<std::vector<uint8_t> > fHistory;
			std::vector<bool>	fFlooded;
};


#endif	// FLOOD_GAME_H
