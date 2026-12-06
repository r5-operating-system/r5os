/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/doc/src/math_edit.rs at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT).
 * SPDX-SnippetEnd
 */
#ifndef _R5_EQUATION_EDIT_H
#define _R5_EQUATION_EDIT_H


// Editing inside an equation: caret positions, typing, inserting structures,
// deleting, moving the caret, build-up (typing a/b then a space makes a
// fraction) and Math AutoCorrect (\alpha then a space makes α). Private.
//
// A caret position is an argument (a path of node index and argument number
// from the equation's top level) and an offset in units: each character of
// a run is one unit, every other node is one unit. Every call takes any
// position and clamps it.

#include <utility>
#include <vector>

#include "EquationTree.h"


namespace BDocumentKit {
namespace EquationTree {


typedef std::vector<std::pair<size_t, size_t> > Path;


struct Position {
	Path	path;
	size_t	offset = 0;

	Position() {}
	Position(const Path& p, size_t o) : path(p), offset(o) {}
	bool operator==(const Position& o) const
		{ return path == o.path && offset == o.offset; }
	bool operator!=(const Position& o) const { return !(*this == o); }
};


size_t		Units(const Arg& arg);
size_t		NodeStart(const Arg& arg, size_t index);
std::vector<size_t>	VisibleChildren(const Node& node);
const Arg*	ArgAt(const Arg& root, const Path& path);
Arg*		ArgAt(Arg& root, const Path& path);
Position	Clamp(const Arg& root, const Position& position);

// Typing; `normal` sets the text as normal (non-math) text.
Position	InsertText(Arg& root, const Position& position,
				const std::u32string& text, bool normal);
// Structures; the caret goes to their first empty argument, or after them.
Position	InsertNodes(Arg& root, const Position& position, Arg nodes);
Position	DeleteBack(Arg& root, const Position& position);
Position	DeleteForward(Arg& root, const Position& position);
// One step; false at the very end (or start): the caret leaves the
// equation.
bool		MoveRight(const Arg& root, const Position& position,
				Position& out);
bool		MoveLeft(const Arg& root, const Position& position,
				Position& out);
bool		MoveVertical(const Arg& root, const Position& position, bool up,
				Position& out);
Position	HomeEnd(const Arg& root, const Position& position, bool end);
bool		NextPlaceholder(const Arg& root, const Position& position,
				bool back, Position& out);
void		Tidy(Arg& root);

// Math AutoCorrect: \name before the caret becomes its character.
bool		AutoCorrect(Arg& root, const Position& position, Position& out);
bool		NaryBefore(const Arg& root, const Position& position);
bool		NaryNodeBefore(const Arg& root, const Position& position);
// Build up the linear text before the caret in its argument.
bool		BuildUp(Arg& root, const Position& position, Position& out);
Position	IntoEmptyOperand(const Arg& root, const Position& position);
bool		NumberEquation(Arg& root);

// Word's actions for the structures around the caret, innermost first.
// `level` indexes the position's path.
struct StructureAction {
	size_t		level;
	const char*	action;
	const char*	label;
};
std::vector<StructureAction>	StructureActions(const Arg& root,
									const Position& position);
bool		ApplyStructure(Arg& root, const Position& position, size_t level,
				const char* action, Position& out);
// Limit placement of the top-level n-ary operators.
void		SetLimits(Arg& nodes, int limitPlace);


}	// namespace EquationTree
}	// namespace BDocumentKit


#endif	// _R5_EQUATION_EDIT_H
