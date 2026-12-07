/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from craft-libs crates/math/src/math_linear.rs at
 * 5299d8d97dc04648dff735d1bd6f60bd18f10b35 (MIT OR Apache-2.0, taken as MIT).
 * SPDX-SnippetEnd
 */


// The linear format (UnicodeMath, the plain text Word builds equations
// from) into a tree.
//
// Grammar, informally: an expression is a sequence of atoms and operators.
// Atoms are characters, bracket groups (`(…)`, `[…]`, `{…}`, `|…|`, `〖…〗`
// invisible, `├…┤` one-sided, `│` separators), prefix structures (`√x`,
// `∑_a^b▒x`, `█(…)`, `■(…)`, `▭x`, `□x`, `¯x`, `▁x`, `⏞x`, `⏟x`, `⟡x`),
// function names (`sin x`, `log_2 x`, `lim┬(n→∞) x`) and placeholders (`⬚`).
// Postfix operators apply to the atom before them: `^` `_` scripts,
// combining accents, `┬` `┴` limits. `/` `⁄` `∕` `¦` take the operands on
// either side. `^`/`_` with nothing before them are pre-scripts. A
// top-level `#` numbers the equation (`E=mc^2#(1)`).


#include "private/EquationTree.h"

#include <string.h>

#include <algorithm>
#include <utility>

#include <unicode/uchar.h>


namespace BDocumentKit {
namespace EquationTree {


const char* const kFunctionNames[] = {
	"arccos", "arccot", "arccsc", "arcsec", "arcsin", "arctan", "arg", "cos",
	"cosh", "cot", "coth", "csc", "csch", "deg", "det", "dim", "exp", "gcd",
	"hom", "inf", "ker", "lg", "lim", "liminf", "limsup", "ln", "log", "max",
	"min", "mod", "Pr", "sec", "sech", "sin", "sinh", "sup", "tan", "tanh",
	NULL
};

static const size_t kMaxName = 6;

static const char* const kLimitNames[] = {
	"lim", "liminf", "limsup", "max", "min", "sup", "inf", "det", "gcd", "Pr",
	NULL
};

static const size_t kMaxInput = 20000;
static const size_t kMaxSteps = 400000;


static bool
in_list(const char* const* list, const std::u32string& name)
{
	if (name.empty() || name.size() > kMaxName)
		return false;
	std::string ascii;
	for (char32_t c : name) {
		if (c >= 0x80)
			return false;
		ascii += (char)c;
	}
	for (size_t i = 0; list[i] != NULL; i++) {
		if (ascii == list[i])
			return true;
	}
	return false;
}


bool
IsFunctionName(const std::u32string& name)
{
	return in_list(kFunctionNames, name);
}


static Node
text(char32_t c)
{
	return MakeText(c);
}


char32_t
Closer(char32_t c)
{
	switch (c) {
		case '(': return ')';
		case '[': return ']';
		case '{': return '}';
		case U'⟨': return U'⟩';
		case U'〈': return U'〉';
		case U'⌈': return U'⌉';
		case U'⌊': return U'⌋';
		case U'⟦': return U'⟧';
		case U'〖': return U'〗';
	}
	return 0;
}


static bool
is_closer(char32_t c)
{
	switch (c) {
		case ')': case ']': case '}': case U'⟩': case U'〉': case U'⌉':
		case U'⌋': case U'⟧': case U'〗': case U'┤':
			return true;
	}
	return false;
}


static bool
is_prefix(char32_t c)
{
	switch (c) {
		case U'√': case U'∛': case U'∜': case U'█': case U'■': case U'▭':
		case U'□': case U'¯': case U'▁': case U'⟡': case U'⏞': case U'⏟':
		case U'⏜': case U'⏝': case U'⎴': case U'⎵':
			return true;
	}
	return IsNaryChar(c);
}


bool
IsCombining(char32_t c)
{
	return (c >= 0x300 && c <= 0x36F) || (c >= 0x20D0 && c <= 0x20FF);
}


bool
IsBoundary(char32_t c)
{
	switch (c) {
		case ' ': case '&': case '@': case '#': case U'▒': case U'│':
		case '/': case U'⁄': case U'∕': case U'¦': case 0x2061:
			return true;
	}
	if (is_closer(c))
		return true;
	Class k = MathClass(c);
	return k == kClassBin || k == kClassRel || k == kClassPunct;
}


static bool
is_ascii_alpha(char32_t c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}


static bool
is_ascii_digit(char32_t c)
{
	return c >= '0' && c <= '9';
}


static bool
is_alphabetic(char32_t c)
{
	return u_hasBinaryProperty((UChar32)c, UCHAR_ALPHABETIC);
}


static bool
is_alphanumeric(char32_t c)
{
	return u_isalnum((UChar32)c) || is_alphabetic(c);
}


static bool
contains(const std::vector<char32_t>& stops, char32_t c)
{
	return std::find(stops.begin(), stops.end(), c) != stops.end();
}


static bool
all_boundary(const std::u32string& t)
{
	for (char32_t c : t) {
		if (!IsBoundary(c))
			return false;
	}
	return true;
}


Arg
StripParens(Arg a)
{
	if (a.size() == 1 && a[0].kind == kDelimiter && a[0].args.size() == 1
		&& ((a[0].begin == '(' && a[0].end == ')')
			|| (a[0].begin == 0 && a[0].end == 0))) {
		Arg inner = std::move(a[0].args[0]);
		return inner;
	}
	return a;
}


// `group`: the base was just closed by `〗`, so a characterless delimiter
// around it is that grouping (and dropped), not an explicit `├…┤` one.
static Node
attach_script(bool hasBase, Node base, bool sup, Arg s, bool group)
{
	if (hasBase && base.kind == kScripts && base.scripts == kSub && sup) {
		base.scripts = kSubSup;
		base.args[2] = std::move(s);
		return base;
	}
	if (hasBase && base.kind == kScripts && base.scripts == kSup && !sup) {
		base.scripts = kSubSup;
		base.args[1] = std::move(s);
		return base;
	}
	Arg b;
	if (hasBase && base.kind == kDelimiter && base.begin == 0 && base.end == 0
		&& group && base.args.size() == 1)
		b = std::move(base.args[0]);
	else if (hasBase)
		b.push_back(std::move(base));
	if (sup)
		return MakeScripts(kSup, std::move(b), Arg(), std::move(s));
	return MakeScripts(kSub, std::move(b), std::move(s), Arg());
}


// `█(a@b)` equation array, `■(a&b@c&d)` matrix from the parsed inside.
static Node
grid(bool matrix, Arg inner)
{
	std::vector<std::vector<Arg> > rows(1, std::vector<Arg>(1));
	for (Node& n : inner) {
		if (n.kind == kRun && n.run.text == U"@")
			rows.push_back(std::vector<Arg>(1));
		else if (n.kind == kRun && n.run.text == U"&" && matrix)
			rows.back().push_back(Arg());
		else
			rows.back().back().push_back(std::move(n));
	}
	if (matrix)
		return MakeMatrix(std::move(rows), std::vector<int>());
	std::vector<Arg> flat;
	for (std::vector<Arg>& row : rows) {
		Arg joined;
		for (Arg& cell : row) {
			for (Node& n : cell)
				joined.push_back(std::move(n));
		}
		flat.push_back(std::move(joined));
	}
	return MakeEquationArray(std::move(flat));
}


// Drop placeholders and build-up spaces, merge runs; recursively.
static Arg
clean(Arg a)
{
	Arg out;
	out.reserve(a.size());
	for (Node& n : a) {
		if (n.kind == kRun) {
			bool placeholders = true;
			for (char32_t c : n.run.text) {
				if (c != kPlaceholder)
					placeholders = false;
			}
			if (n.run.text == U" " || placeholders)
				continue;
		}
		out.push_back(MapArgs(std::move(n), clean));
	}
	return MergeRuns(std::move(out));
}


// Where the trailing operand of `out` starts (after the last operator or
// space).
static size_t
operand_start(const Arg& out)
{
	size_t k = out.size();
	while (k > 0) {
		const Node& n = out[k - 1];
		if (n.kind == kRun && all_boundary(n.run.text))
			break;
		k--;
	}
	return k;
}


namespace {


struct P {
	std::u32string	c;
	size_t			i = 0;
	size_t			depth = 0;
	size_t			noLimits = 0;	// inside a brace's operand
	size_t			steps = 0;

	char32_t peek() const { return i < c.size() ? c[i] : 0; }
	bool has() const { return i < c.size(); }
	char32_t peek_at(size_t k) const
	{
		return i + k < c.size() ? c[i + k] : 0;
	}

	size_t number_len() const
	{
		auto digit = [&](size_t k) { return is_ascii_digit(peek_at(k)); };
		if (!digit(0) && !(peek() == '.' && digit(1)))
			return 0;
		size_t k = 0;
		while (true) {
			char32_t ch = peek_at(k);
			if (is_ascii_digit(ch))
				k++;
			else if ((ch == '.' || ch == ',') && digit(k + 1))
				k++;
			else
				return k;
		}
	}

	bool tired()
	{
		steps++;
		return steps > kMaxSteps || depth > kMaxDepth;
	}

	Arg rest()
	{
		std::u32string t = i < c.size() ? c.substr(i) : std::u32string();
		i = c.size();
		Arg out;
		if (!t.empty())
			out.push_back(MakeRun(t));
		return out;
	}

	bool after_group() const
	{
		return i > 0 && c[i - 1] == U'〗';
	}

	Arg expr(const std::vector<char32_t>& stops);
	Arg atom(const std::vector<char32_t>& stops);
	Node group(char32_t open, const std::vector<char32_t>& closers);
	bool explicit_group(Node& result);
	Node prefix(char32_t ch, const std::vector<char32_t>& stops);
	Arg word(const std::vector<char32_t>& stops);
	Node prescript(const std::vector<char32_t>& stops);
	Arg operand(const std::vector<char32_t>& stops);
	void postfix(Arg& out, const std::vector<char32_t>& stops, bool whole);
	Arg script_chain(char32_t op, const std::vector<char32_t>& stops,
		size_t level);
	Arg script_operand(const std::vector<char32_t>& stops);
};


Arg
P::expr(const std::vector<char32_t>& stops)
{
	depth++;
	Arg out;
	if (tired()) {
		depth--;
		return rest();
	}
	while (has()) {
		char32_t ch = peek();
		if (contains(stops, ch) || (is_closer(ch) && !stops.empty()))
			break;
		if (tired()) {
			Arg r = rest();
			out.insert(out.end(), r.begin(), r.end());
			break;
		}
		if (ch == '/' || ch == U'⁄' || ch == U'∕' || ch == U'¦') {
			i++;
			size_t start = operand_start(out);
			Arg tail(out.begin() + start, out.end());
			// A numerator that is already deep stays as it is.
			if (AnyTooDeep(tail)) {
				out.push_back(text(ch));
				continue;
			}
			out.erase(out.begin() + start, out.end());
			Arg num = StripParens(std::move(tail));
			Arg den = operand(stops);
			int kind = kFractionBar;
			if (ch == U'⁄')
				kind = kFractionSkewed;
			else if (ch == U'∕')
				kind = kFractionLinear;
			else if (ch == U'¦')
				kind = kFractionNoBar;
			out.push_back(MakeFraction(kind, std::move(num), std::move(den)));
		} else if (ch == '^' || ch == '_') {
			bool pre;
			if (out.empty())
				pre = true;
			else if (out.back().kind == kRun) {
				const std::u32string& t = out.back().run.text;
				pre = t == U" ";
				if (!pre) {
					pre = true;
					for (char32_t k : t) {
						if (!IsBoundary(k) || k == '#')
							pre = false;
					}
				}
			} else
				pre = false;
			if (pre)
				out.push_back(prescript(stops));
			else {
				bool grouped = after_group();
				i++;
				Arg s = script_chain(ch, stops, 0);
				if (TooDeep(out.back())) {
					out.push_back(text(ch));
					out.insert(out.end(), s.begin(), s.end());
				} else {
					Node base = std::move(out.back());
					out.pop_back();
					out.push_back(attach_script(true, std::move(base),
						ch == '^', std::move(s), grouped));
				}
			}
		} else if (ch == U'┬' || ch == U'┴') {
			i++;
			Arg lim = script_operand(stops);
			if (!out.empty() && TooDeep(out.back())) {
				out.push_back(text(ch));
				out.insert(out.end(), lim.begin(), lim.end());
			} else {
				Arg e;
				if (!out.empty()) {
					e.push_back(std::move(out.back()));
					out.pop_back();
				}
				out.push_back(MakeLimit(ch == U'┴', StripParens(std::move(e)),
					std::move(lim)));
			}
		} else if (IsCombining(ch)) {
			i++;
			if (!out.empty() && TooDeep(out.back()))
				out.push_back(text(ch));
			else {
				Arg e;
				if (!out.empty()) {
					e.push_back(std::move(out.back()));
					out.pop_back();
					e = StripParens(std::move(e));
				}
				out.push_back(MakeAccent(ch, std::move(e)));
			}
		} else if (ch == U'▒' || ch == 0x2061) {
			i++;
		} else if (ch == ' ') {
			i++;
			out.push_back(text(' '));
		} else {
			Arg a = atom(stops);
			out.insert(out.end(), a.begin(), a.end());
		}
	}
	depth--;
	return out;
}


Arg
P::atom(const std::vector<char32_t>& stops)
{
	Arg out;
	if (!has())
		return out;
	char32_t ch = peek();
	char32_t close = Closer(ch);
	if (close != 0) {
		i++;
		out.push_back(group(ch, std::vector<char32_t>(1, close)));
		return out;
	}
	if (ch == U'├') {
		i++;
		Node d;
		if (explicit_group(d)) {
			out.push_back(std::move(d));
			return out;
		}
		static const char32_t kClosers[] = { ')', ']', '}', U'⟩', U'⌉',
			U'⌋', '|', U'‖' };
		out.push_back(group(0, std::vector<char32_t>(kClosers,
			kClosers + 8)));
		return out;
	}
	if ((ch == '|' || ch == U'‖')
		&& c.find(ch, i + 1) != std::u32string::npos) {
		i++;
		out.push_back(group(ch, std::vector<char32_t>(1, ch)));
		return out;
	}
	if (is_prefix(ch)) {
		i++;
		out.push_back(prefix(ch, stops));
		return out;
	}
	if (is_ascii_alpha(ch))
		return word(stops);
	// A number is one item, so a script or a fraction takes all of it.
	size_t n = number_len();
	if (n > 0) {
		out.push_back(MakeRun(c.substr(i, n)));
		i += n;
		return out;
	}
	i++;
	out.push_back(text(ch));
	return out;
}


Node
P::group(char32_t open, const std::vector<char32_t>& closers)
{
	std::vector<char32_t> stops = closers;
	stops.push_back(U'┤');
	stops.push_back(U'│');
	std::vector<Arg> elems;
	char32_t end = 0;
	while (true) {
		elems.push_back(expr(stops));
		char32_t ch = peek();
		if (ch == U'│' && has())
			i++;
		else if (ch == U'┤' && has()) {
			i++;
			break;
		} else if (has() && contains(closers, ch)) {
			i++;
			end = ch;
			break;
		} else
			break;
		if (tired())
			break;
	}
	char32_t begin = open == U'〖' ? 0 : open;
	if (end == U'〗')
		end = 0;
	char32_t separator = elems.size() > 1 ? '|' : 0;
	return MakeDelimiter(begin, end, separator, true, false, std::move(elems));
}


static bool
is_bracket(char32_t c)
{
	switch (c) {
		case '(': case ')': case '[': case ']': case '{': case '}':
		case U'⟨': case U'⟩': case U'⌈': case U'⌉': case U'⌊': case U'⌋':
		case '|': case U'‖': case U'⟦': case U'⟧':
			return true;
	}
	return false;
}


// `├X … Y┤`: brackets given explicitly, the cursor just after `├`. False
// (cursor unchanged) when there's no matching `┤`.
bool
P::explicit_group(Node& result)
{
	size_t level = 1;
	size_t k = i;
	while (k < c.size()) {
		if (c[k] == U'├')
			level++;
		else if (c[k] == U'┤') {
			level--;
			if (level == 0)
				break;
		}
		k++;
	}
	if (level != 0)
		return false;
	std::u32string inner = c.substr(i, k - i);
	i = k + 1;
	char32_t begin = 0;
	if (!inner.empty() && is_bracket(inner[0])) {
		begin = inner[0];
		inner.erase(0, 1);
	}
	// A closing bracket at the end that pairs with an opening one inside
	// is content.
	auto paired = [](const std::u32string& in) {
		if (in.empty())
			return false;
		char32_t last = in.back();
		char32_t opener;
		switch (last) {
			case ')': opener = '('; break;
			case ']': opener = '['; break;
			case '}': opener = '{'; break;
			case U'⟩': opener = U'⟨'; break;
			case U'⌉': opener = U'⌈'; break;
			case U'⌋': opener = U'⌊'; break;
			case U'⟧': opener = U'⟦'; break;
			default: return false;
		}
		std::u32string body = in.substr(0, in.size() - 1);
		return std::count(body.begin(), body.end(), opener)
			> std::count(body.begin(), body.end(), last);
	};
	char32_t end = 0;
	if (!inner.empty() && is_bracket(inner.back()) && !paired(inner)) {
		end = inner.back();
		inner.pop_back();
	}
	P sub;
	sub.c = inner;
	sub.depth = depth + 1;
	sub.steps = steps;
	std::vector<Arg> elems(1);
	std::vector<char32_t> bar(1, U'│');
	while (sub.i < sub.c.size()) {
		Arg e = sub.expr(bar);
		elems.back().insert(elems.back().end(), e.begin(), e.end());
		if (sub.has()) {
			char32_t ch = sub.peek();
			sub.i++;
			if (ch == U'│')
				elems.push_back(Arg());
			else
				elems.back().push_back(text(ch));
		}
		if (sub.tired())
			break;
	}
	steps = sub.steps;
	char32_t separator = elems.size() > 1 ? '|' : 0;
	result = MakeDelimiter(begin, end, separator, true, false,
		std::move(elems));
	return true;
}


Node
P::prefix(char32_t ch, const std::vector<char32_t>& stops)
{
	if (ch == U'√' || ch == U'∛' || ch == U'∜') {
		Arg degree;
		if (ch == U'∛')
			degree.push_back(text('3'));
		else if (ch == U'∜')
			degree.push_back(text('4'));
		Arg e = operand(stops);
		for (size_t k = 0; k < e.size(); k++) {
			if (e[k].kind == kRun && e[k].run.text == U"&") {
				Arg restArg(e.begin() + k + 1, e.end());
				e.erase(e.begin() + k, e.end());
				degree = std::move(e);
				e = std::move(restArg);
				break;
			}
		}
		bool hidden = degree.empty();
		return MakeRadical(std::move(degree), hidden, std::move(e));
	}
	if (ch == U'█' || ch == U'■') {
		if (peek() == '(' && has()) {
			i++;
			Arg inner = expr(std::vector<char32_t>(1, ')'));
			if (peek() == ')' && has())
				i++;
			return grid(ch == U'■', std::move(inner));
		}
		return text(ch);
	}
	if (ch == U'▭') {
		bool none[4] = { false, false, false, false };
		return MakeBorderBox(none, none, operand(stops));
	}
	if (ch == U'□')
		return MakeBox(operand(stops));
	if (ch == U'¯')
		return MakeBar(true, operand(stops));
	if (ch == U'▁')
		return MakeBar(false, operand(stops));
	if (ch == U'⟡')
		return MakePhantom(false, false, false, false, operand(stops));
	if (ch == U'⏞' || ch == U'⏜' || ch == U'⎴' || ch == U'⏟' || ch == U'⏝'
		|| ch == U'⎵') {
		// A label (`┴`/`┬`) after the operand belongs to the whole brace.
		noLimits++;
		Arg e = operand(stops);
		noLimits--;
		return MakeGroupChar(ch, ch == U'⏞' || ch == U'⏜' || ch == U'⎴',
			std::move(e));
	}
	// N-ary operator: limits, then the operand.
	Arg sub;
	Arg sup;
	bool hasSub = false;
	bool hasSup = false;
	while (has()) {
		if (peek() == '_') {
			i++;
			sub = script_operand(stops);
			hasSub = true;
		} else if (peek() == '^') {
			i++;
			sup = script_operand(stops);
			hasSup = true;
		} else
			break;
	}
	if (has() && peek() == U'▒')
		i++;
	Arg e;
	if (!(has() && peek() == ' '))
		e = operand(stops);
	return MakeNary(ch, kLimitDefault, false, !hasSub, !hasSup,
		std::move(sub), std::move(sup), std::move(e));
}


// Letters: a function application when they spell a function name, else
// one letter.
Arg
P::word(const std::vector<char32_t>& stops)
{
	size_t start = i;
	size_t end = start;
	while (end - start <= kMaxName && end < c.size()
		&& is_ascii_alpha(c[end]))
		end++;
	std::u32string name;
	if (end - start <= kMaxName)
		name = c.substr(start, end - start);
	Arg out;
	if (!IsFunctionName(name)) {
		i = start + 1;
		out.push_back(text(start < c.size() ? c[start] : ' '));
		return out;
	}
	i = end;
	Arg plain(1, MakeRun(Run::Plain(name)));
	Arg named;
	char32_t ch = peek();
	if (has() && (ch == U'┬' || ch == U'┴')) {
		bool upper = ch == U'┴';
		i++;
		Arg lim = script_operand(stops);
		named.push_back(MakeLimit(upper, std::move(plain), std::move(lim)));
	} else if (has() && ch == '_' && in_list(kLimitNames, name)) {
		i++;
		Arg lim = script_operand(stops);
		named.push_back(MakeLimit(false, std::move(plain), std::move(lim)));
	} else if (has() && (ch == '^' || ch == '_')) {
		i++;
		// `sin^2^3` nests to the right like any other script.
		Arg s = script_chain(ch, stops, 0);
		Node n = attach_script(true, MakeRun(Run::Plain(name)), ch == '^',
			std::move(s), false);
		char32_t c2 = peek();
		if (has() && (c2 == '^' || c2 == '_') && c2 != ch) {
			i++;
			Arg s2 = script_chain(c2, stops, 0);
			n = attach_script(true, std::move(n), c2 == '^', std::move(s2),
				false);
		}
		named.push_back(std::move(n));
	} else
		named = std::move(plain);
	// The operand, after an optional space or function-application mark.
	if (has() && (peek() == ' ' || peek() == 0x2061 || peek() == U'▒'))
		i++;
	char32_t next = peek();
	bool applies = has() && !contains(stops, next) && !is_closer(next)
		&& next != '^' && next != '_'
		&& (!IsBoundary(next) || next == '(' || next == U'−' || next == '-'
			|| next == '+');
	if (!applies)
		return named;
	Arg e = operand(stops);
	if (e.empty())
		return named;
	out.push_back(MakeFunction(std::move(named), std::move(e)));
	return out;
}


Node
P::prescript(const std::vector<char32_t>& stops)
{
	Arg sub;
	Arg sup;
	while (has() && (peek() == '^' || peek() == '_')) {
		char32_t ch = peek();
		i++;
		Arg s = script_operand(stops);
		if (ch == '^')
			sup = std::move(s);
		else
			sub = std::move(s);
	}
	if (has() && peek() == U'▒')
		i++;
	Arg base = operand(stops);
	return MakeScripts(kPre, std::move(base), std::move(sub), std::move(sup));
}


static Arg
unwrap_group(Node g, char32_t requiredEnd)
{
	if (g.kind == kDelimiter && g.args.size() == 1
		&& (requiredEnd == 0 || g.end == requiredEnd)) {
		Arg inner = std::move(g.args[0]);
		return inner;
	}
	return Arg(1, std::move(g));
}


Arg
P::operand(const std::vector<char32_t>& stops)
{
	if (tired())
		return rest();
	depth++;
	Arg out;
	if (has() && peek() == '(') {
		i++;
		out = unwrap_group(group('(', std::vector<char32_t>(1, ')')), ')');
		postfix(out, stops, true);
	} else if (has() && peek() == U'〖') {
		i++;
		out = unwrap_group(group(U'〖', std::vector<char32_t>(1, U'〗')), 0);
		postfix(out, stops, true);
	} else {
		// A signed operand (`e^-x`, `−b`).
		char32_t ch = peek();
		if (has() && (ch == U'−' || ch == '-' || ch == '+' || ch == U'±'
				|| ch == U'∓') && i + 1 < c.size()
			&& !IsBoundary(peek_at(1))) {
			i++;
			out.push_back(text(ch));
		}
		while (has()) {
			char32_t k = peek();
			if (contains(stops, k) || IsBoundary(k) || tired())
				break;
			Arg a = atom(stops);
			if (a.empty())
				break;
			out.insert(out.end(), a.begin(), a.end());
			postfix(out, stops, false);
		}
		if (out.empty() && has()) {
			char32_t k = peek();
			if (k != ' ' && !contains(stops, k) && !is_closer(k)
				&& k != '/' && k != U'⁄' && k != U'∕' && k != U'¦'
				&& k != '&' && k != '@' && k != '#' && k != U'│'
				&& k != U'▒') {
				// A lone operator as operand.
				i++;
				out.push_back(text(k));
			}
		}
	}
	depth--;
	return out;
}


void
P::postfix(Arg& out, const std::vector<char32_t>& stops, bool whole)
{
	while (has()) {
		char32_t ch = peek();
		if (tired())
			break;
		bool script = ch == '^' || ch == '_';
		bool limit = (ch == U'┬' || ch == U'┴') && noLimits == 0;
		if (!(script || limit || IsCombining(ch)))
			break;
		bool deep = whole ? AnyTooDeep(out)
			: (!out.empty() && TooDeep(out.back()));
		bool grouped = after_group();
		i++;
		if (deep) {
			Arg s;
			if (script || ch == U'┬' || ch == U'┴')
				s = script_operand(stops);
			out.push_back(text(ch));
			out.insert(out.end(), s.begin(), s.end());
			continue;
		}
		// The base: all of `out` as one group when `whole`.
		bool hasBase = true;
		Node base;
		if (whole && out.size() != 1) {
			if (out.empty())
				hasBase = false;
			else {
				std::vector<Arg> elems(1, std::move(out));
				out.clear();
				base = MakeDelimiter(0, 0, 0, true, false, std::move(elems));
			}
		} else if (!out.empty()) {
			base = std::move(out.back());
			out.pop_back();
		} else
			hasBase = false;
		if (script) {
			Arg s = script_chain(ch, stops, 0);
			out.push_back(attach_script(hasBase, std::move(base), ch == '^',
				std::move(s), grouped));
		} else if (ch == U'┬' || ch == U'┴') {
			Arg lim = script_operand(stops);
			Arg e;
			if (hasBase)
				e.push_back(std::move(base));
			out.push_back(MakeLimit(ch == U'┴', std::move(e), std::move(lim)));
		} else {
			Arg e;
			if (hasBase) {
				e.push_back(std::move(base));
				e = StripParens(std::move(e));
			}
			out.push_back(MakeAccent(ch, std::move(e)));
		}
	}
}


// A script operand, with the same script operator after it nested inside:
// `a^b^c` is `a^(b^c)`, as Word builds it.
Arg
P::script_chain(char32_t op, const std::vector<char32_t>& stops, size_t level)
{
	Arg s = script_operand(stops);
	if (!has() || peek() != op || s.empty() || level + 1 >= kWrapDepth
		|| tired() || AnyTooDeep(s))
		return s;
	i++;
	depth++;
	Arg inner = script_chain(op, stops, level + 1);
	depth--;
	Node node = op == '^'
		? MakeScripts(kSup, s, Arg(), inner)
		: MakeScripts(kSub, s, inner, Arg());
	if (!TooDeep(node))
		return Arg(1, std::move(node));
	Arg out = std::move(node.args[0]);
	out.push_back(text(op));
	out.insert(out.end(), node.args[1].begin(), node.args[1].end());
	out.insert(out.end(), node.args[2].begin(), node.args[2].end());
	return out;
}


Arg
P::script_operand(const std::vector<char32_t>& stops)
{
	if (tired())
		return rest();
	depth++;
	Arg out;
	char32_t ch = peek();
	if (!has()) {
		// nothing
	} else if (ch == '(') {
		i++;
		out = unwrap_group(group('(', std::vector<char32_t>(1, ')')), ')');
	} else if (ch == U'〖') {
		i++;
		out = unwrap_group(group(U'〖', std::vector<char32_t>(1, U'〗')), 0);
	} else if (is_prefix(ch) || Closer(ch) != 0) {
		out = atom(stops);
	} else if (is_ascii_digit(ch) || number_len() > 0) {
		// A number by `number_len`'s rule, and letters after it stay in
		// the script (`V_10a`).
		size_t start = i;
		while (has()) {
			char32_t k = peek();
			if (is_alphanumeric(k))
				i++;
			else if ((k == '.' || k == ',') && is_ascii_digit(peek_at(1)))
				i += 2;
			else
				break;
		}
		out.push_back(MakeRun(c.substr(start, i - start)));
	} else if ((ch == U'−' || ch == '-' || ch == '+' || ch == U'±'
			|| ch == U'∓') && i + 1 < c.size() && !IsBoundary(peek_at(1))) {
		i++;
		out.push_back(text(ch));
		Arg more = script_operand(stops);
		out.insert(out.end(), more.begin(), more.end());
	} else if (is_alphabetic(ch)) {
		// The whole run of letters and digits up to a space or operator.
		size_t start = i;
		while (has() && is_alphanumeric(peek()))
			i++;
		std::u32string t = c.substr(start, i - start);
		out.push_back(MakeRun(IsFunctionName(t) ? Run::Plain(t) : Run(t)));
	} else if (!contains(stops, ch) && ch != ' ' && !is_closer(ch)) {
		i++;
		out.push_back(text(ch));
	}
	depth--;
	return out;
}


}	// namespace


Arg
ParseLinear(const std::u32string& s)
{
	P p;
	p.c = s.substr(0, kMaxInput);
	Arg out;
	std::vector<char32_t> none;
	// Stray closers at the top level are text.
	while (p.i < p.c.size()) {
		Arg e = p.expr(none);
		out.insert(out.end(), e.begin(), e.end());
		if (p.has()) {
			char32_t ch = p.peek();
			p.i++;
			out.push_back(text(ch));
		}
	}
	out = clean(std::move(out));
	// `expr#(n)`: a numbered equation.
	for (const Node& n : out) {
		if (n.kind == kRun && n.run.text.find(U'#') != std::u32string::npos) {
			std::vector<Arg> rows(1, std::move(out));
			Arg numbered(1, MakeEquationArray(std::move(rows)));
			return numbered;
		}
	}
	return out;
}


}	// namespace EquationTree
}	// namespace BDocumentKit
