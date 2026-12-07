/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the WordCraft contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/doc/src/math_edit.rs at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT).
 * SPDX-SnippetEnd
 */


#include "private/EquationEdit.h"

#include <string.h>

#include <algorithm>


namespace BDocumentKit {
namespace EquationTree {


static size_t
node_units(const Node& node)
{
	return node.kind == kRun ? node.run.text.size() : 1;
}


size_t
Units(const Arg& arg)
{
	size_t units = 0;
	for (const Node& node : arg)
		units += node_units(node);
	return units;
}


size_t
NodeStart(const Arg& arg, size_t index)
{
	size_t units = 0;
	for (size_t i = 0; i < index && i < arg.size(); i++)
		units += node_units(arg[i]);
	return units;
}


// Children in reading order, without hidden ones.
std::vector<size_t>
VisibleChildren(const Node& node)
{
	std::vector<size_t> out;
	switch (node.kind) {
		case kScripts:
			switch (node.scripts) {
				case kSup: out = { 0, 2 }; break;
				case kSub: out = { 0, 1 }; break;
				case kSubSup: out = { 0, 1, 2 }; break;
				default: out = { 1, 2, 0 }; break;
			}
			break;
		case kRadical:
			if (node.degreeHidden)
				out = { 1 };
			else
				out = { 0, 1 };
			break;
		case kNary:
			if (!node.subHidden)
				out.push_back(0);
			if (!node.supHidden)
				out.push_back(1);
			out.push_back(2);
			break;
		default:
			for (size_t i = 0; i < ChildCount(node); i++)
				out.push_back(i);
			break;
	}
	// A child the node doesn't have is left out.
	std::vector<size_t> valid;
	for (size_t c : out) {
		if (c < node.args.size())
			valid.push_back(c);
	}
	return valid;
}


const Arg*
ArgAt(const Arg& root, const Path& path)
{
	const Arg* arg = &root;
	for (const std::pair<size_t, size_t>& step : path) {
		if (step.first >= arg->size())
			return NULL;
		arg = Child((*arg)[step.first], step.second);
		if (arg == NULL)
			return NULL;
	}
	return arg;
}


Arg*
ArgAt(Arg& root, const Path& path)
{
	return const_cast<Arg*>(ArgAt(const_cast<const Arg&>(root), path));
}


Position
Clamp(const Arg& root, const Position& position)
{
	Path path;
	const Arg* arg = &root;
	size_t depth = 0;
	for (const std::pair<size_t, size_t>& step : position.path) {
		if (depth++ >= kMaxDepth)
			break;
		const Arg* next = step.first < arg->size()
			? Child((*arg)[step.first], step.second) : NULL;
		if (next == NULL) {
			// The node is gone or has no such child: the caret goes before
			// it.
			return Position(path,
				NodeStart(*arg, std::min(step.first, arg->size())));
		}
		path.push_back(step);
		arg = next;
	}
	return Position(path, std::min(position.offset, Units(*arg)));
}


// Where an offset falls: before node `index` (which may be the length), or
// inside run `index` at character `inside`.
struct Location {
	size_t	index;
	bool	isInside;
	size_t	inside;
};


static Location
locate(const Arg& arg, size_t offset)
{
	size_t units = 0;
	for (size_t i = 0; i < arg.size(); i++) {
		if (offset == units)
			return { i, false, 0 };
		size_t length = node_units(arg[i]);
		if (offset < units + length)
			return { i, true, offset - units };
		units += length;
	}
	return { arg.size(), false, 0 };
}


// Split a run so that `offset` falls between nodes; returns that node
// index.
static size_t
split_at(Arg& arg, size_t offset)
{
	Location at = locate(arg, offset);
	if (!at.isInside)
		return at.index;
	Node& node = arg[at.index];
	if (node.kind != kRun)
		return at.index;
	Node right = node;
	right.run.text = node.run.text.substr(at.inside);
	node.run.text.erase(at.inside);
	arg.insert(arg.begin() + at.index + 1, std::move(right));
	return at.index + 1;
}


static bool
compatible(const Run& run, bool normal)
{
	return run.normal == normal && !run.literal;
}


static Node
new_run(const std::u32string& text, bool normal)
{
	if (!normal)
		return MakeRun(text);
	Run run(text);
	run.normal = true;
	run.style = kStylePlain;
	return MakeRun(run);
}


Position
InsertText(Arg& root, const Position& at, const std::u32string& text,
	bool normal)
{
	Position position = Clamp(root, at);
	if (text.empty())
		return position;
	Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return position;
	Location where = locate(*arg, position.offset);
	if (where.isInside) {
		Node& node = (*arg)[where.index];
		if (node.kind == kRun && compatible(node.run, normal))
			node.run.text.insert(where.inside, text);
		else {
			size_t index = split_at(*arg, position.offset);
			arg->insert(arg->begin() + index, new_run(text, normal));
		}
	} else {
		size_t i = where.index;
		bool previousFits = i > 0 && (*arg)[i - 1].kind == kRun
			&& compatible((*arg)[i - 1].run, normal);
		bool nextFits = i < arg->size() && (*arg)[i].kind == kRun
			&& compatible((*arg)[i].run, normal);
		if (previousFits)
			(*arg)[i - 1].run.text += text;
		else if (nextFits)
			(*arg)[i].run.text.insert(0, text);
		else {
			arg->insert(arg->begin() + std::min(i, arg->size()),
				new_run(text, normal));
		}
	}
	return Position(position.path, position.offset + text.size());
}


// Path (relative, starting with this node as index 0) to the first empty
// visible argument.
static bool
first_empty(const Node& node, size_t depth, Path& out)
{
	if (depth > kMaxDepth)
		return false;
	for (size_t c : VisibleChildren(node)) {
		const Arg* arg = Child(node, c);
		if (arg == NULL)
			return false;
		if (arg->empty()) {
			out = { { 0, c } };
			return true;
		}
		for (size_t k = 0; k < arg->size(); k++) {
			Path inner;
			if (first_empty((*arg)[k], depth + 1, inner)) {
				out = { { 0, c }, { k, inner[0].second } };
				out.insert(out.end(), inner.begin() + 1, inner.end());
				return true;
			}
		}
	}
	return false;
}


Position
InsertNodes(Arg& root, const Position& at, Arg nodes)
{
	Position position = Clamp(root, at);
	size_t count = nodes.size();
	size_t total = Units(nodes);
	Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return position;
	size_t index = std::min(split_at(*arg, position.offset), arg->size());
	arg->insert(arg->begin() + index, std::make_move_iterator(nodes.begin()),
		std::make_move_iterator(nodes.end()));
	for (size_t k = index; k < index + count && k < arg->size(); k++) {
		Path inner;
		if (first_empty((*arg)[k], 0, inner)) {
			Path path = position.path;
			path.push_back({ k, inner[0].second });
			path.insert(path.end(), inner.begin() + 1, inner.end());
			return Position(path, 0);
		}
	}
	size_t offset = NodeStart(*arg, index) + total;
	Tidy(root);
	return Clamp(root, Position(position.path, offset));
}


// Check of round 8, N4: what ParseLinear() reads (kMaxInput in
// EquationLinear.cpp).
static const size_t kMaxBuildUp = 20000;


static Arg
merge_shallow(Arg arg)
{
	Arg out;
	out.reserve(arg.size());
	for (Node& node : arg) {
		// Check of round 8, N9: a run that starts with a line break
		// (m:brk) stays a run of its own, as in MergeRuns().
		if (node.kind == kRun && !out.empty() && out.back().kind == kRun
			&& out.back().run.SameLook(node.run)
			&& node.run.lineBreak < 0) {
			out.back().run.text += node.run.text;
			continue;
		}
		out.push_back(std::move(node));
	}
	return out;
}


static void
tidy(Arg& arg, size_t depth)
{
	if (depth > kMaxDepth)
		return;
	arg.erase(std::remove_if(arg.begin(), arg.end(), [](const Node& node) {
		return node.kind == kRun && node.run.text.empty();
	}), arg.end());
	arg = merge_shallow(std::move(arg));
	for (Node& node : arg) {
		for (Arg& child : node.args)
			tidy(child, depth + 1);
	}
}


// Merge runs and drop empty ones everywhere (structures stay, empty or not).
void
Tidy(Arg& root)
{
	tidy(root, 0);
}


// Every visible argument of the node is empty.
static bool
all_empty(const Node& node)
{
	for (size_t c : VisibleChildren(node)) {
		const Arg* arg = Child(node, c);
		if (arg != NULL && !arg->empty())
			return false;
	}
	return true;
}


// The arguments' contents in reading order, one after another.
static Arg
dissolve(Node node)
{
	Arg out;
	for (size_t c : VisibleChildren(node)) {
		Arg* arg = Child(node, c);
		if (arg == NULL)
			continue;
		out.insert(out.end(), std::make_move_iterator(arg->begin()),
			std::make_move_iterator(arg->end()));
	}
	return out;
}


static bool
split_last(const Path& path, size_t& node, size_t& child, Path& parent)
{
	if (path.empty())
		return false;
	node = path.back().first;
	child = path.back().second;
	parent.assign(path.begin(), path.end() - 1);
	return true;
}


static size_t
index_of(const std::vector<size_t>& order, size_t c)
{
	for (size_t i = 0; i < order.size(); i++) {
		if (order[i] == c)
			return i;
	}
	return order.size();
}


Position
DeleteBack(Arg& root, const Position& at)
{
	Position position = Clamp(root, at);
	if (position.offset > 0) {
		Arg* arg = ArgAt(root, position.path);
		if (arg == NULL)
			return position;
		Location where = locate(*arg, position.offset - 1);
		size_t i = where.index;
		if (i >= arg->size())
			return position;
		Node& node = (*arg)[i];
		if (node.kind == kRun) {
			size_t k = where.isInside ? where.inside : 0;
			if (k < node.run.text.size())
				node.run.text.erase(k, 1);
			Position out(position.path, position.offset - 1);
			Tidy(root);
			return Clamp(root, out);
		}
		if (all_empty(node)) {
			arg->erase(arg->begin() + i);
			Position out(position.path, position.offset - 1);
			Tidy(root);
			return Clamp(root, out);
		}
		// Into the structure's last argument, at its end.
		std::vector<size_t> order = VisibleChildren(node);
		if (!order.empty()) {
			const Arg* last = Child(node, order.back());
			Path path = position.path;
			path.push_back({ i, order.back() });
			return Position(path, last != NULL ? Units(*last) : 0);
		}
		return position;
	}
	// At the start of an argument: remove an empty structure, dissolve it
	// from its first argument, or move to the previous argument.
	size_t j, c;
	Path parentPath;
	if (!split_last(position.path, j, c, parentPath))
		return position;
	Arg* parent = ArgAt(root, parentPath);
	if (parent == NULL || j >= parent->size())
		return position;
	size_t start = NodeStart(*parent, j);
	const Node& node = (*parent)[j];
	std::vector<size_t> order = VisibleChildren(node);
	bool first = !order.empty() && order.front() == c;
	if (all_empty(node) || first) {
		Node removed = std::move((*parent)[j]);
		parent->erase(parent->begin() + j);
		if (!all_empty(removed)) {
			Arg contents = dissolve(std::move(removed));
			parent->insert(parent->begin() + j,
				std::make_move_iterator(contents.begin()),
				std::make_move_iterator(contents.end()));
		}
		Tidy(root);
		return Clamp(root, Position(parentPath, start));
	}
	size_t p = index_of(order, c);
	if (p > 0 && p < order.size()) {
		size_t previous = order[p - 1];
		const Arg* arg = Child(node, previous);
		Path path = parentPath;
		path.push_back({ j, previous });
		return Position(path, arg != NULL ? Units(*arg) : 0);
	}
	return Position(parentPath, start);
}


Position
DeleteForward(Arg& root, const Position& at)
{
	Position position = Clamp(root, at);
	const Arg* current = ArgAt(root, position.path);
	size_t length = current != NULL ? Units(*current) : 0;
	if (position.offset < length) {
		Arg* arg = ArgAt(root, position.path);
		if (arg == NULL)
			return position;
		Location where = locate(*arg, position.offset);
		size_t i = where.index;
		if (i < arg->size()) {
			Node& node = (*arg)[i];
			if (node.kind == kRun) {
				size_t k = where.isInside ? where.inside : 0;
				if (k < node.run.text.size())
					node.run.text.erase(k, 1);
			} else if (all_empty(node)) {
				arg->erase(arg->begin() + i);
			} else {
				std::vector<size_t> order = VisibleChildren(node);
				if (!order.empty()) {
					Path path = position.path;
					path.push_back({ i, order.front() });
					return Position(path, 0);
				}
			}
		}
		Tidy(root);
		return Clamp(root, position);
	}
	// At the end of an argument: remove an empty structure, else move on.
	size_t j, c;
	Path parentPath;
	if (!split_last(position.path, j, c, parentPath))
		return position;
	Arg* parent = ArgAt(root, parentPath);
	if (parent == NULL || j >= parent->size())
		return position;
	size_t start = NodeStart(*parent, j);
	const Node& node = (*parent)[j];
	if (all_empty(node)) {
		parent->erase(parent->begin() + j);
		Tidy(root);
		return Clamp(root, Position(parentPath, start));
	}
	std::vector<size_t> order = VisibleChildren(node);
	size_t p = index_of(order, c);
	if (p + 1 < order.size()) {
		Path path = parentPath;
		path.push_back({ j, order[p + 1] });
		return Position(path, 0);
	}
	return Position(parentPath, start + 1);
}


bool
MoveRight(const Arg& root, const Position& at, Position& out)
{
	Position position = Clamp(root, at);
	const Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return false;
	if (position.offset < Units(*arg)) {
		Location where = locate(*arg, position.offset);
		if (where.isInside || where.index >= arg->size()) {
			out = Position(position.path, position.offset + 1);
			return true;
		}
		const Node& node = (*arg)[where.index];
		if (node.kind != kRun) {
			std::vector<size_t> order = VisibleChildren(node);
			if (!order.empty()) {
				Path path = position.path;
				path.push_back({ where.index, order.front() });
				out = Position(path, 0);
				return true;
			}
		}
		out = Position(position.path, position.offset + 1);
		return true;
	}
	size_t j, c;
	Path parentPath;
	if (!split_last(position.path, j, c, parentPath))
		return false;
	const Arg* parent = ArgAt(root, parentPath);
	if (parent == NULL || j >= parent->size())
		return false;
	std::vector<size_t> order = VisibleChildren((*parent)[j]);
	size_t p = index_of(order, c);
	if (p + 1 < order.size()) {
		Path path = parentPath;
		path.push_back({ j, order[p + 1] });
		out = Position(path, 0);
	} else
		out = Position(parentPath, NodeStart(*parent, j) + 1);
	return true;
}


bool
MoveLeft(const Arg& root, const Position& at, Position& out)
{
	Position position = Clamp(root, at);
	const Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return false;
	if (position.offset > 0) {
		Location where = locate(*arg, position.offset - 1);
		if (where.index >= arg->size())
			return false;
		const Node& node = (*arg)[where.index];
		if (!where.isInside && node.kind != kRun) {
			std::vector<size_t> order = VisibleChildren(node);
			if (!order.empty()) {
				const Arg* last = Child(node, order.back());
				Path path = position.path;
				path.push_back({ where.index, order.back() });
				out = Position(path, last != NULL ? Units(*last) : 0);
				return true;
			}
		}
		out = Position(position.path, position.offset - 1);
		return true;
	}
	size_t j, c;
	Path parentPath;
	if (!split_last(position.path, j, c, parentPath))
		return false;
	const Arg* parent = ArgAt(root, parentPath);
	if (parent == NULL || j >= parent->size())
		return false;
	const Node& node = (*parent)[j];
	std::vector<size_t> order = VisibleChildren(node);
	size_t p = index_of(order, c);
	if (p > 0 && p < order.size()) {
		const Arg* previous = Child(node, order[p - 1]);
		Path path = parentPath;
		path.push_back({ j, order[p - 1] });
		out = Position(path, previous != NULL ? Units(*previous) : 0);
	} else
		out = Position(parentPath, NodeStart(*parent, j));
	return true;
}


// The child to move to from child `c` of `node` going up or down; false
// when there is none.
static bool
vertical_target(const Node& node, size_t c, bool up, size_t& target)
{
	switch (node.kind) {
		case kFraction:
			if (c == 1 && up) {
				target = 0;
				return true;
			}
			if (c == 0 && !up) {
				target = 1;
				return true;
			}
			return false;
		case kScripts:
		{
			bool hasSub = node.scripts == kSub || node.scripts == kSubSup
				|| node.scripts == kPre;
			bool hasSup = node.scripts == kSup || node.scripts == kSubSup
				|| node.scripts == kPre;
			if ((c == 1 || c == 0) && up && hasSup) {
				target = 2;
				return true;
			}
			if ((c == 2 || c == 0) && !up && hasSub) {
				target = 1;
				return true;
			}
			return false;
		}
		case kNary:
			if (c == 0 && up && !node.supHidden) {
				target = 1;
				return true;
			}
			if (c == 1 && !up && !node.subHidden) {
				target = 0;
				return true;
			}
			return false;
		case kLimit:
			if (c == 0 && up == node.upper) {
				target = 1;
				return true;
			}
			if (c == 1 && up != node.upper) {
				target = 0;
				return true;
			}
			return false;
		case kEquationArray:
			if (up) {
				if (c == 0)
					return false;
				target = c - 1;
				return true;
			}
			if (c + 1 < node.args.size()) {
				target = c + 1;
				return true;
			}
			return false;
		case kMatrix:
		{
			// Row and column of cell `c`.
			size_t k = 0, row = 0, column = 0;
			bool found = false;
			for (size_t r = 0; r < node.rowLengths.size(); r++) {
				if (c < k + node.rowLengths[r]) {
					row = r;
					column = c - k;
					found = true;
					break;
				}
				k += node.rowLengths[r];
			}
			if (!found)
				return false;
			if (up && row == 0)
				return false;
			size_t targetRow = up ? row - 1 : row + 1;
			if (targetRow >= node.rowLengths.size()
				|| node.rowLengths[targetRow] == 0)
				return false;
			size_t start = 0;
			for (size_t r = 0; r < targetRow; r++)
				start += node.rowLengths[r];
			target = start
				+ std::min(column, node.rowLengths[targetRow] - 1);
			return target < node.args.size();
		}
		default:
			return false;
	}
}


bool
MoveVertical(const Arg& root, const Position& at, bool up, Position& out)
{
	Position position = Clamp(root, at);
	for (size_t level = position.path.size(); level-- > 0;) {
		size_t j = position.path[level].first;
		size_t c = position.path[level].second;
		Path parentPath(position.path.begin(), position.path.begin() + level);
		const Arg* parent = ArgAt(root, parentPath);
		if (parent == NULL || j >= parent->size())
			return false;
		const Node& node = (*parent)[j];
		size_t t;
		if (vertical_target(node, c, up, t)) {
			const Arg* target = Child(node, t);
			if (target == NULL)
				return false;
			Path path = parentPath;
			path.push_back({ j, t });
			size_t offset = level + 1 == position.path.size()
				? std::min(position.offset, Units(*target)) : Units(*target);
			out = Position(path, offset);
			return true;
		}
	}
	return false;
}


// Start (`end` false) or end of the current argument; from there, of the
// whole equation.
Position
HomeEnd(const Arg& root, const Position& at, bool end)
{
	Position position = Clamp(root, at);
	const Arg* arg = ArgAt(root, position.path);
	size_t length = arg != NULL ? Units(*arg) : 0;
	size_t target = end ? length : 0;
	if (position.offset != target || position.path.empty())
		return Position(position.path, target);
	return Position(Path(), end ? Units(root) : 0);
}


// All argument paths in reading order (for Tab between placeholders).
static void
arg_paths(const Arg& arg, Path& prefix, std::vector<Path>& out,
	size_t depth)
{
	if (depth > kMaxDepth || out.size() > 10000)
		return;
	out.push_back(prefix);
	for (size_t i = 0; i < arg.size(); i++) {
		for (size_t c : VisibleChildren(arg[i])) {
			const Arg* child = Child(arg[i], c);
			if (child == NULL)
				continue;
			prefix.push_back({ i, c });
			arg_paths(*child, prefix, out, depth + 1);
			prefix.pop_back();
		}
	}
}


// The next (or previous) empty argument after the caret, wrapping around.
bool
NextPlaceholder(const Arg& root, const Position& position, bool back,
	Position& out)
{
	std::vector<Path> paths;
	Path prefix;
	arg_paths(root, prefix, paths, 0);
	std::vector<size_t> empties;
	size_t current = 0;
	for (size_t i = 0; i < paths.size(); i++) {
		if (paths[i] == position.path && current == 0)
			current = i;
		const Arg* arg = ArgAt(root, paths[i]);
		if (!paths[i].empty() && arg != NULL && arg->empty())
			empties.push_back(i);
	}
	if (empties.empty())
		return false;
	size_t pick = back ? empties.back() : empties.front();
	if (back) {
		for (size_t k = empties.size(); k-- > 0;) {
			if (empties[k] < current) {
				pick = empties[k];
				break;
			}
		}
	} else {
		for (size_t k : empties) {
			if (k > current) {
				pick = k;
				break;
			}
		}
	}
	out = Position(paths[pick], 0);
	return true;
}


// The run and the character index just before the caret.
static bool
run_before(const Arg& arg, size_t offset, size_t& index, size_t& inside)
{
	Location where = locate(arg, offset);
	if (where.isInside) {
		index = where.index;
		inside = where.inside;
		return true;
	}
	if (where.index == 0 || where.index > arg.size())
		return false;
	index = where.index - 1;
	inside = node_units(arg[index]);
	return true;
}


bool
AutoCorrect(Arg& root, const Position& at, Position& out)
{
	Position position = Clamp(root, at);
	Arg* arg = ArgAt(root, position.path);
	size_t i, k;
	if (arg == NULL || !run_before(*arg, position.offset, i, k))
		return false;
	Node& node = (*arg)[i];
	if (node.kind != kRun || node.run.normal || node.run.literal)
		return false;
	std::u32string& text = node.run.text;
	size_t slash = text.rfind(U'\\', k == 0 ? 0 : k - 1);
	if (k == 0 || slash == std::u32string::npos || slash >= k)
		return false;
	std::u32string name = text.substr(slash + 1, k - slash - 1);
	if (name.empty())
		return false;
	for (char32_t c : name) {
		if (c > 0x7f || !((c >= U'a' && c <= U'z') || (c >= U'A' && c <= U'Z')
				|| (c >= U'0' && c <= U'9')))
			return false;
	}
	char32_t symbol = SymbolForName(name);
	if (symbol == 0)
		return false;
	text.replace(slash, k - slash, 1, symbol);
	out = Position(position.path, position.offset - name.size());
	return true;
}


// The character just before the caret is an n-ary operator in plain math
// text, as AutoCorrect leaves \int or \sum.
bool
NaryBefore(const Arg& root, const Position& at)
{
	Position position = Clamp(root, at);
	const Arg* arg = ArgAt(root, position.path);
	size_t i, k;
	if (arg == NULL || !run_before(*arg, position.offset, i, k))
		return false;
	const Node& node = (*arg)[i];
	return node.kind == kRun && !node.run.normal && !node.run.literal
		&& k > 0 && k - 1 < node.run.text.size()
		&& IsNaryChar(node.run.text[k - 1]);
}


// The node just before the caret is a built n-ary operator.
bool
NaryNodeBefore(const Arg& root, const Position& at)
{
	Position position = Clamp(root, at);
	const Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return false;
	Location where = locate(*arg, position.offset);
	return !where.isInside && where.index > 0
		&& where.index <= arg->size()
		&& (*arg)[where.index - 1].kind == kNary;
}


// Characters that make typed linear text build up into structures.
static bool
builds(const std::u32string& text)
{
	static const char32_t kBuilders[] = U"/⁄∕¦^_√∛∜▒┬┴█■▭□¯▁⟡⏞⏟([{|‖⟨⌈⌊〖├⁡";
	for (char32_t c : text) {
		for (const char32_t* b = kBuilders; *b != 0; b++) {
			if (c == *b)
				return true;
		}
		if (IsCombining(c) || IsNaryChar(c))
			return true;
	}
	std::string utf8 = ToUTF8(text);
	for (const char* const* name = kFunctionNames; *name != NULL; name++) {
		if (utf8.find(*name) != std::string::npos)
			return true;
	}
	return false;
}


// A node build-up may rewrite.
static bool
plain(const Node& node)
{
	switch (node.kind) {
		case kRun:
			// Check of round 8, N9 and N4: a line break is kept too.
			return !node.run.normal && !node.run.literal
				&& node.run.script == kScriptRoman && !node.run.hasColor
				&& node.run.size < 0 && node.run.font.empty()
				&& node.run.lineBreak < 0;
		// Arrays and matrices are finished pieces; typing after them builds
		// up on its own.
		case kEquationArray:
		case kMatrix:
			return false;
		default:
		{
			// Check of round 8, N4: a structure is plain only when the
			// linear format gives it back as it is, with its children's
			// colour, bold, normal text and its own flags (limit place,
			// grow, hide, strike, zero width). Anything else is left alone.
			Arg one(1, node);
			std::u32string text = ToLinear(one);
			if (text.size() > kMaxBuildUp)
				return false;
			return MergeRuns(ParseLinear(text)) == MergeRuns(one);
		}
	}
}


// Unclosed brackets (still being typed) or a backslash.
static bool
unbalanced(const Arg& nodes, size_t depth)
{
	if (depth > kMaxDepth)
		return false;
	for (const Node& node : nodes) {
		if (node.kind == kDelimiter && node.begin != 0 && node.end == 0)
			return true;
		if (node.kind == kRun) {
			if (node.run.text.find(U'\\') != std::u32string::npos)
				return true;
			continue;
		}
		for (const Arg& child : node.args) {
			if (unbalanced(child, depth + 1))
				return true;
		}
	}
	return false;
}


// Build up the linear text before the caret in its argument. True when the
// structure changed.
bool
BuildUp(Arg& root, const Position& at, Position& out)
{
	Position position = Clamp(root, at);
	Arg* arg = ArgAt(root, position.path);
	if (arg == NULL)
		return false;
	size_t end = std::min(split_at(*arg, position.offset), arg->size());
	// Rewrite from after the last formatted run (its formatting would be
	// lost) to the caret.
	size_t start = 0;
	for (size_t k = end; k-- > 0;) {
		if (!plain((*arg)[k])) {
			start = k + 1;
			break;
		}
	}
	Arg region(arg->begin() + start, arg->begin() + end);
	if (region.empty()) {
		Tidy(root);
		return false;
	}
	std::u32string text = ToLinear(region);
	// Check of round 8, N4: ParseLinear() reads at most kMaxBuildUp
	// characters; a longer region is not rewritten.
	if (text.size() > kMaxBuildUp || !builds(text)) {
		Tidy(root);
		return false;
	}
	Arg built = ParseLinear(text);
	// # numbering wraps the whole equation, not a piece of it.
	if (built.size() == 1 && built[0].kind == kEquationArray
		&& built[0].args.size() == 1 && HasNumberMark(built[0].args[0])) {
		Arg row = built[0].args[0];
		built = std::move(row);
	}
	built = MergeRuns(std::move(built));
	bool unchanged = MergeRuns(region) == built;
	if (unchanged || unbalanced(built, 0)) {
		Tidy(root);
		return false;
	}
	size_t newUnits = Units(built);
	size_t before = NodeStart(*arg, start);
	arg->erase(arg->begin() + start, arg->begin() + end);
	arg->insert(arg->begin() + start, std::make_move_iterator(built.begin()),
		std::make_move_iterator(built.end()));
	Position result(position.path, before + newUnits);
	Tidy(root);
	out = Clamp(root, result);
	return true;
}


// Typing that just built an n-ary operator without its operand goes on in
// the empty operand, so what is typed next is integrated or summed. An
// operator whose operand ends with another leads to the innermost one.
Position
IntoEmptyOperand(const Arg& root, const Position& position)
{
	Path path = position.path;
	size_t offset = position.offset;
	while (path.size() < kMaxDepth) {
		const Arg* arg = ArgAt(root, path);
		if (arg == NULL)
			break;
		Location where = locate(*arg, offset);
		if (where.isInside || where.index == 0
			|| where.index > arg->size())
			break;
		size_t k = where.index - 1;
		const Node& node = (*arg)[k];
		if (node.kind != kNary || node.args.size() < 3)
			break;
		path.push_back({ k, 2 });
		if (node.args[2].empty())
			return Position(path, 0);
		offset = Units(node.args[2]);
	}
	return position;
}


// A top-level # numbers the equation: wrap it as a one-row equation array.
bool
NumberEquation(Arg& root)
{
	if (HasNumberMark(root)
		&& !(root.size() == 1 && root[0].kind == kEquationArray)) {
		std::vector<Arg> rows;
		rows.push_back(std::move(root));
		root.clear();
		root.push_back(MakeEquationArray(std::move(rows)));
		return true;
	}
	return false;
}


std::vector<StructureAction>
StructureActions(const Arg& root, const Position& at)
{
	Position position = Clamp(root, at);
	std::vector<StructureAction> out;
	for (size_t level = position.path.size(); level-- > 0;) {
		size_t j = position.path[level].first;
		Path parentPath(position.path.begin(), position.path.begin() + level);
		const Arg* parent = ArgAt(root, parentPath);
		if (parent == NULL || j >= parent->size())
			continue;
		const Node& node = (*parent)[j];
		auto add = [&](const char* action, const char* label) {
			out.push_back({ level, action, label });
		};
		switch (node.kind) {
			case kFraction:
				if (node.fraction != kFractionBar)
					add("frac.bar", "Change to Stacked Fraction");
				if (node.fraction != kFractionSkewed)
					add("frac.skewed", "Change to Skewed Fraction");
				if (node.fraction != kFractionLinear)
					add("frac.linear", "Change to Linear Fraction");
				if (node.fraction != kFractionNoBar)
					add("frac.noBar", "Remove Fraction Bar");
				break;
			case kRadical:
				add("rad.toggleDegree",
					node.degreeHidden ? "Show Degree" : "Hide Degree");
				break;
			case kNary:
			{
				int place = node.limitPlace;
				if (place == kLimitDefault) {
					place = IsIntegral(node.character)
						? kLimitSubSup : kLimitUnderOver;
				}
				bool under = place == kLimitUnderOver;
				add(under ? "nary.limitsSide" : "nary.limitsUnder",
					under ? "Change Limit Location to Subscript-Superscript"
						: "Change Limit Location to Under-Over");
				add("nary.toggleLower", node.subHidden
					? "Show Lower Limit" : "Hide Lower Limit");
				add("nary.toggleUpper", node.supHidden
					? "Show Upper Limit" : "Hide Upper Limit");
				add("nary.toggleGrow", node.grow
					? "Don't Grow with Argument" : "Grow with Argument");
				break;
			}
			case kDelimiter:
				add("delim.addSeparator", "Insert Argument After");
				if (node.args.size() > 1)
					add("delim.deleteArgument", "Delete Argument");
				add("delim.toggleGrow", node.grow
					? "Don't Stretch Brackets" : "Stretch Brackets");
				break;
			case kScripts:
				if (node.scripts == kSubSup) {
					add("script.removeSub", "Remove Subscript");
					add("script.removeSup", "Remove Superscript");
				} else if (node.scripts == kSub)
					add("script.addSup", "Add Superscript");
				else if (node.scripts == kSup)
					add("script.addSub", "Add Subscript");
				break;
			case kMatrix:
				add("matrix.rowAbove", "Insert Row Above");
				add("matrix.rowBelow", "Insert Row Below");
				add("matrix.colBefore", "Insert Column Before");
				add("matrix.colAfter", "Insert Column After");
				add("matrix.deleteRow", "Delete Row");
				add("matrix.deleteCol", "Delete Column");
				break;
			case kEquationArray:
				add("eqarr.rowAbove", "Insert Equation Before");
				add("eqarr.rowBelow", "Insert Equation After");
				add("eqarr.deleteRow", "Delete Equation");
				break;
			case kGroupChar:
				add("group.flip", node.top
					? "Move Character Below" : "Move Character Above");
				break;
			case kBar:
				add("bar.flip", node.top
					? "Change to Underbar" : "Change to Overbar");
				break;
			default:
				break;
		}
		const char* remove;
		switch (node.kind) {
			case kDelimiter: remove = "Remove Brackets"; break;
			case kRadical: remove = "Remove Radical"; break;
			case kFraction: remove = "Remove Fraction"; break;
			case kScripts: remove = "Remove Scripts"; break;
			case kNary: remove = "Remove Operator"; break;
			case kAccent: remove = "Remove Accent"; break;
			case kMatrix: remove = "Remove Matrix"; break;
			default: remove = "Remove Structure"; break;
		}
		add("remove", remove);
	}
	return out;
}


static size_t
matrix_action(Node& matrix, size_t caret, const char* action)
{
	std::vector<std::vector<Arg> > rows = MatrixRows(matrix);
	size_t columns = 1;
	for (const std::vector<Arg>& row : rows)
		columns = std::max(columns, row.size());
	size_t rowIndex = 0, column = 0, offset = 0;
	for (size_t r = 0; r < rows.size(); r++) {
		if (caret < offset + rows[r].size()) {
			rowIndex = r;
			column = caret - offset;
			break;
		}
		offset += rows[r].size();
	}
	size_t targetRow = rowIndex, targetColumn = column;
	bool above = strcmp(action, "matrix.rowAbove") == 0;
	bool before = strcmp(action, "matrix.colBefore") == 0;
	if ((above || strcmp(action, "matrix.rowBelow") == 0)
		&& rows.size() < kMaxMatrixRows) {
		size_t at = std::min(above ? rowIndex : rowIndex + 1, rows.size());
		rows.insert(rows.begin() + at, std::vector<Arg>(columns));
		targetRow = at;
	} else if ((before || strcmp(action, "matrix.colAfter") == 0)
		&& columns < kMaxMatrixColumns) {
		size_t at = before ? column : column + 1;
		for (std::vector<Arg>& row : rows)
			row.insert(row.begin() + std::min(at, row.size()), Arg());
		targetColumn = at;
		if (!matrix.columnJustify.empty()) {
			matrix.columnJustify.insert(matrix.columnJustify.begin()
				+ std::min(at, matrix.columnJustify.size()), kColumnCenter);
		}
	} else if (strcmp(action, "matrix.deleteRow") == 0 && rows.size() > 1) {
		rows.erase(rows.begin() + std::min(rowIndex, rows.size() - 1));
		targetRow = std::min(rowIndex, rows.size() - 1);
	} else if (strcmp(action, "matrix.deleteCol") == 0 && columns > 1) {
		for (std::vector<Arg>& row : rows) {
			if (column < row.size())
				row.erase(row.begin() + column);
		}
		if (column < matrix.columnJustify.size())
			matrix.columnJustify.erase(matrix.columnJustify.begin() + column);
		targetColumn = std::min(column, columns - 2);
	}
	size_t flat = targetColumn;
	for (size_t r = 0; r < targetRow && r < rows.size(); r++)
		flat += rows[r].size();
	SetMatrixRows(matrix, std::move(rows));
	return flat;
}


bool
ApplyStructure(Arg& root, const Position& at, size_t level,
	const char* action, Position& out)
{
	Position position = Clamp(root, at);
	if (level >= position.path.size() || action == NULL)
		return false;
	size_t j = position.path[level].first;
	size_t c = position.path[level].second;
	Path parentPath(position.path.begin(), position.path.begin() + level);
	Arg* parent = ArgAt(root, parentPath);
	if (parent == NULL || j >= parent->size())
		return false;
	size_t start = NodeStart(*parent, j);
	Node& node = (*parent)[j];
	auto here = [&](size_t child) {
		Path path = parentPath;
		path.push_back({ j, child });
		return Position(path, 0);
	};
	auto is = [&](const char* name) { return strcmp(action, name) == 0; };
	auto starts = [&](const char* prefix) {
		return strncmp(action, prefix, strlen(prefix)) == 0;
	};

	Position result = position;
	if (is("remove")) {
		Node removed = std::move(node);
		parent->erase(parent->begin() + j);
		Arg contents = dissolve(std::move(removed));
		parent->insert(parent->begin() + j,
			std::make_move_iterator(contents.begin()),
			std::make_move_iterator(contents.end()));
		result = Position(parentPath, start);
	} else if (node.kind == kFraction && starts("frac.")) {
		if (is("frac.skewed"))
			node.fraction = kFractionSkewed;
		else if (is("frac.linear"))
			node.fraction = kFractionLinear;
		else if (is("frac.noBar"))
			node.fraction = kFractionNoBar;
		else
			node.fraction = kFractionBar;
	} else if (node.kind == kRadical && is("rad.toggleDegree")
		&& node.args.size() == 2) {
		node.degreeHidden = !node.degreeHidden;
		if (node.degreeHidden) {
			node.args[0].clear();
			result = here(1);
		} else
			result = here(0);
	} else if (node.kind == kNary && is("nary.limitsSide"))
		node.limitPlace = kLimitSubSup;
	else if (node.kind == kNary && is("nary.limitsUnder"))
		node.limitPlace = kLimitUnderOver;
	else if (node.kind == kNary && is("nary.toggleLower")
		&& node.args.size() == 3) {
		node.subHidden = !node.subHidden;
		if (node.subHidden) {
			node.args[0].clear();
			result = here(2);
		} else
			result = here(0);
	} else if (node.kind == kNary && is("nary.toggleUpper")
		&& node.args.size() == 3) {
		node.supHidden = !node.supHidden;
		if (node.supHidden) {
			node.args[1].clear();
			result = here(2);
		} else
			result = here(1);
	} else if ((node.kind == kNary && is("nary.toggleGrow"))
		|| (node.kind == kDelimiter && is("delim.toggleGrow")))
		node.grow = !node.grow;
	else if (node.kind == kDelimiter && is("delim.addSeparator")) {
		size_t index = std::min(c + 1, node.args.size());
		node.args.insert(node.args.begin() + index, Arg());
		if (node.separator == 0)
			node.separator = U'|';
		result = here(index);
	} else if (node.kind == kDelimiter && is("delim.deleteArgument")
		&& node.args.size() > 1) {
		size_t k = std::min(c, node.args.size() - 1);
		node.args.erase(node.args.begin() + k);
		result = here(std::min(k, node.args.size() - 1));
	} else if (node.kind == kScripts && is("script.removeSub")
		&& node.args.size() == 3) {
		node.scripts = kSup;
		node.args[1].clear();
		result = here(2);
	} else if (node.kind == kScripts && is("script.removeSup")
		&& node.args.size() == 3) {
		node.scripts = kSub;
		node.args[2].clear();
		result = here(1);
	} else if (node.kind == kScripts
		&& (is("script.addSup") || is("script.addSub"))) {
		node.scripts = kSubSup;
		result = here(is("script.addSup") ? 2 : 1);
	} else if (node.kind == kMatrix && starts("matrix."))
		result = here(matrix_action(node, c, action));
	else if (node.kind == kEquationArray && starts("eqarr.")) {
		bool above = is("eqarr.rowAbove");
		if ((above || is("eqarr.rowBelow"))
			&& node.args.size() < kMaxMatrixRows) {
			size_t index = std::min(above ? c : c + 1, node.args.size());
			node.args.insert(node.args.begin() + index, Arg());
			result = here(index);
		} else if (is("eqarr.deleteRow") && node.args.size() > 1) {
			size_t index = std::min(c, node.args.size() - 1);
			node.args.erase(node.args.begin() + index);
			result = here(std::min(index, node.args.size() - 1));
		}
	} else if (node.kind == kGroupChar && is("group.flip")) {
		node.top = !node.top;
		switch (node.character) {
			case U'⏞': node.character = U'⏟'; break;
			case U'⏟': node.character = U'⏞'; break;
			case U'⏜': node.character = U'⏝'; break;
			case U'⏝': node.character = U'⏜'; break;
			case U'⎴': node.character = U'⎵'; break;
			case U'⎵': node.character = U'⎴'; break;
		}
	} else if (node.kind == kBar && is("bar.flip"))
		node.top = !node.top;
	else
		return false;

	Tidy(root);
	out = Clamp(root, result);
	return true;
}


void
SetLimits(Arg& nodes, int limitPlace)
{
	for (Node& node : nodes) {
		if (node.kind == kNary)
			node.limitPlace = limitPlace;
	}
}


}	// namespace EquationTree
}	// namespace BDocumentKit
