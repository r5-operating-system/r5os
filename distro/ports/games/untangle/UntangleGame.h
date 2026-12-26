/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The rules of Untangle: points joined by lines, and which lines cross.
 */
#ifndef UNTANGLE_GAME_H
#define UNTANGLE_GAME_H


#include <stdint.h>

#include <vector>

#include <MoveHistory.h>


class UntangleGame {
public:
	enum {
		kMaxPoints = 40,
		kField = 1 << 16
			// the field is this wide and this high
	};
	struct Place {
		int32_t			x;
		int32_t			y;
	};
	struct Line {
		int				from;
		int				to;
	};

								UntangleGame();

			// A puzzle as Simon Tatham's untangle.c describes it: the
			// lines, "0-3,1-2". The points begin on a circle.
			bool				Start(int points, const char* puzzle);

			int					CountPoints() const { return fPoints; }
			const std::vector<Line>& Lines() const { return fLines; }
			const std::vector<Place>& Places() const
									{ return fHistory.Now(); }
			// Puts all points back as they were saved.
			bool				SetPlaces(const std::vector<Place>& places);

			bool				Move(int point, Place to);
			bool				Undo();
			bool				Redo();
			bool				Restart();
			bool				CanUndo() const
									{ return fHistory.CanUndo(); }
			bool				CanRedo() const
									{ return fHistory.CanRedo(); }

			bool				IsSolved() const { return fCrossings == 0; }
			int					Crossings() const { return fCrossings; }

			// How many pairs of lines cross with the points at `places`,
			// and which lines those are.
			int					FindCrossings(
									const std::vector<Place>& places,
									std::vector<bool>& crossed) const;

private:
			void				_Update();

			int					fPoints;
			std::vector<Line>	fLines;
			MoveHistory<std::vector<Place> > fHistory;
			int					fCrossings;
};


#endif	// UNTANGLE_GAME_H
