/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The moves of a puzzle: every state it went through, and where it is now.
 */
#ifndef MOVE_HISTORY_H
#define MOVE_HISTORY_H


#include <stddef.h>

#include <vector>


template<class State>
class MoveHistory {
public:
								MoveHistory() : fAt(0) {}

			void				Start(const State& state)
								{
									fStates.assign(1, state);
									fAt = 0;
								}
			// A move: what was taken back before it is gone.
			void				Add(const State& state)
								{
									fStates.resize(fAt + 1);
									fStates.push_back(state);
									fAt++;
								}
			const State&		Now() const { return fStates[fAt]; }
			const State&		At(size_t move) const
									{ return fStates[move]; }
			size_t				Moves() const { return fAt; }
			bool				CanUndo() const { return fAt > 0; }
			bool				CanRedo() const
									{ return fAt + 1 < fStates.size(); }
			bool				GoTo(size_t move)
								{
									if (move >= fStates.size()
										|| move == fAt)
										return false;
									fAt = move;
									return true;
								}
			bool				Undo() { return fAt > 0 && GoTo(fAt - 1); }
			bool				Redo() { return GoTo(fAt + 1); }

private:
			std::vector<State>	fStates;
			size_t				fAt;
};


#endif	// MOVE_HISTORY_H
