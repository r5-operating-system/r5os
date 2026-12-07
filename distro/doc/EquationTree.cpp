/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from craft-libs crates/math/src/math.rs and math_tree.rs at
 * 5299d8d97dc04648dff735d1bd6f60bd18f10b35 (MIT OR Apache-2.0, taken as MIT).
 * SPDX-SnippetEnd
 */


#include "private/EquationTree.h"

#include <utility>

#include <unicode/uchar.h>


namespace BDocumentKit {
namespace EquationTree {


// #pragma mark - builders


Node
MakeRun(const Run& run)
{
	Node node;
	node.kind = kRun;
	node.run = run;
	return node;
}


Node
MakeRun(const std::u32string& text)
{
	return MakeRun(Run(text));
}


Node
MakeText(char32_t c)
{
	return MakeRun(std::u32string(1, c));
}


static Node
make(Kind kind)
{
	Node node;
	node.kind = kind;
	return node;
}


Node
MakeFraction(int kind, Arg num, Arg den)
{
	Node node = make(kFraction);
	node.fraction = kind;
	node.args.push_back(std::move(num));
	node.args.push_back(std::move(den));
	return node;
}


Node
MakeScripts(int kind, Arg base, Arg sub, Arg sup)
{
	Node node = make(kScripts);
	node.scripts = kind;
	node.args.push_back(std::move(base));
	node.args.push_back(std::move(sub));
	node.args.push_back(std::move(sup));
	return node;
}


Node
MakeRadical(Arg degree, bool degreeHidden, Arg base)
{
	Node node = make(kRadical);
	node.degreeHidden = degreeHidden;
	node.args.push_back(std::move(degree));
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeNary(char32_t c, int limitPlace, bool grow, bool subHidden,
	bool supHidden, Arg sub, Arg sup, Arg operand)
{
	Node node = make(kNary);
	node.character = c;
	node.limitPlace = limitPlace;
	node.grow = grow;
	node.subHidden = subHidden;
	node.supHidden = supHidden;
	node.args.push_back(std::move(sub));
	node.args.push_back(std::move(sup));
	node.args.push_back(std::move(operand));
	return node;
}


Node
MakeDelimiter(char32_t begin, char32_t end, char32_t separator, bool grow,
	bool shapeMatch, std::vector<Arg> elements)
{
	Node node = make(kDelimiter);
	node.begin = begin;
	node.end = end;
	node.separator = separator;
	node.grow = grow;
	node.shapeMatch = shapeMatch;
	node.args = std::move(elements);
	return node;
}


Node
MakeFunction(Arg name, Arg argument)
{
	Node node = make(kFunction);
	node.args.push_back(std::move(name));
	node.args.push_back(std::move(argument));
	return node;
}


Node
MakeLimit(bool upper, Arg base, Arg limit)
{
	Node node = make(kLimit);
	node.upper = upper;
	node.args.push_back(std::move(base));
	node.args.push_back(std::move(limit));
	return node;
}


Node
MakeAccent(char32_t c, Arg base)
{
	Node node = make(kAccent);
	node.character = c;
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeBar(bool top, Arg base)
{
	Node node = make(kBar);
	node.top = top;
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeBorderBox(const bool hide[4], const bool strike[4], Arg base)
{
	Node node = make(kBorderBox);
	for (int i = 0; i < 4; i++) {
		node.hide[i] = hide[i];
		node.strike[i] = strike[i];
	}
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeBox(Arg base)
{
	Node node = make(kBox);
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeGroupChar(char32_t c, bool top, Arg base)
{
	Node node = make(kGroupChar);
	node.character = c;
	node.top = top;
	node.args.push_back(std::move(base));
	return node;
}


Node
MakeEquationArray(std::vector<Arg> rows)
{
	Node node = make(kEquationArray);
	node.args = std::move(rows);
	return node;
}


Node
MakeMatrix(std::vector<std::vector<Arg> > rows,
	std::vector<int> columnJustify)
{
	Node node = make(kMatrix);
	node.columnJustify = std::move(columnJustify);
	SetMatrixRows(node, std::move(rows));
	return node;
}


Node
MakePhantom(bool show, bool zeroWidth, bool zeroAscent, bool zeroDescent,
	Arg base)
{
	Node node = make(kPhantom);
	node.show = show;
	node.zeroWidth = zeroWidth;
	node.zeroAscent = zeroAscent;
	node.zeroDescent = zeroDescent;
	node.args.push_back(std::move(base));
	return node;
}


std::vector<std::vector<Arg> >
MatrixRows(const Node& matrix)
{
	std::vector<std::vector<Arg> > rows;
	size_t index = 0;
	for (size_t length : matrix.rowLengths) {
		std::vector<Arg> row;
		for (size_t i = 0; i < length && index < matrix.args.size(); i++)
			row.push_back(matrix.args[index++]);
		rows.push_back(std::move(row));
	}
	return rows;
}


void
SetMatrixRows(Node& matrix, std::vector<std::vector<Arg> > rows)
{
	matrix.args.clear();
	matrix.rowLengths.clear();
	for (std::vector<Arg>& row : rows) {
		matrix.rowLengths.push_back(row.size());
		for (Arg& cell : row)
			matrix.args.push_back(std::move(cell));
	}
}


bool
Node::operator==(const Node& o) const
{
	if (kind != o.kind || args != o.args)
		return false;
	switch (kind) {
		case kRun:
			return run == o.run;
		case kFraction:
			return fraction == o.fraction;
		case kScripts:
			return scripts == o.scripts;
		case kRadical:
			return degreeHidden == o.degreeHidden;
		case kNary:
			return character == o.character && limitPlace == o.limitPlace
				&& grow == o.grow && subHidden == o.subHidden
				&& supHidden == o.supHidden;
		case kDelimiter:
			return begin == o.begin && end == o.end
				&& separator == o.separator && grow == o.grow
				&& shapeMatch == o.shapeMatch;
		case kFunction:
		case kBox:
		case kEquationArray:
			return true;
		case kLimit:
			return upper == o.upper;
		case kAccent:
			return character == o.character;
		case kBar:
			return top == o.top;
		case kBorderBox:
			for (int i = 0; i < 4; i++) {
				if (hide[i] != o.hide[i] || strike[i] != o.strike[i])
					return false;
			}
			return true;
		case kGroupChar:
			return character == o.character && top == o.top;
		case kMatrix:
			return rowLengths == o.rowLengths
				&& columnJustify == o.columnJustify;
		case kPhantom:
			return show == o.show && zeroWidth == o.zeroWidth
				&& zeroAscent == o.zeroAscent && zeroDescent == o.zeroDescent;
	}
	return true;
}


size_t
ChildCount(const Node& node)
{
	return node.args.size();
}


const Arg*
Child(const Node& node, size_t index)
{
	return index < node.args.size() ? &node.args[index] : NULL;
}


Arg*
Child(Node& node, size_t index)
{
	return index < node.args.size() ? &node.args[index] : NULL;
}


// #pragma mark - characters


bool
HasNumberMark(const Arg& row)
{
	for (const Node& node : row) {
		if (node.kind == kRun && !node.run.literal && !node.run.normal
			&& node.run.text.find(U'#') != std::u32string::npos)
			return true;
	}
	return false;
}


bool
IsIntegral(char32_t c)
{
	switch (c) {
		case U'∫': case U'∬': case U'∭': case U'∮': case U'∯': case U'∰':
		case U'∱': case U'∲': case U'∳': case U'⨌':
			return true;
	}
	return false;
}


bool
IsNaryChar(char32_t c)
{
	if (IsIntegral(c))
		return true;
	switch (c) {
		case U'∑': case U'∏': case U'∐': case U'⋃': case U'⋂': case U'⋁':
		case U'⋀': case U'⨁': case U'⨂': case U'⨀': case U'⨄': case U'⨆':
			return true;
	}
	return false;
}


static char32_t
hole(char32_t c, const char32_t (*table)[2], size_t count)
{
	for (size_t i = 0; i < count; i++) {
		if (table[i][0] == c)
			return table[i][1];
	}
	return 0;
}


char32_t
MathAlphanumeric(char32_t c, bool bold, bool italic, int script)
{
	bool upperCase = c >= 'A' && c <= 'Z';
	bool lowerCase = c >= 'a' && c <= 'z';
	if (upperCase || lowerCase) {
		uint32_t k = upperCase ? c - 'A' : c - 'a';
		uint32_t baseUpper = 0;
		uint32_t baseLower = 0;
		switch (script) {
			case kScriptRoman:
				if (!bold && !italic)
					return c;
				if (bold && !italic) {
					baseUpper = 0x1D400;
					baseLower = 0x1D41A;
				} else if (!bold && italic) {
					if (c == 'h')
						return 0x210E;
					baseUpper = 0x1D434;
					baseLower = 0x1D44E;
				} else {
					baseUpper = 0x1D468;
					baseLower = 0x1D482;
				}
				break;
			case kScriptScript:
				if (!bold) {
					static const char32_t kHoles[][2] = {
						{ 'B', U'ℬ' }, { 'E', U'ℰ' }, { 'F', U'ℱ' },
						{ 'H', U'ℋ' }, { 'I', U'ℐ' }, { 'L', U'ℒ' },
						{ 'M', U'ℳ' }, { 'R', U'ℛ' }, { 'e', U'ℯ' },
						{ 'g', U'ℊ' }, { 'o', U'ℴ' }
					};
					char32_t t = hole(c, kHoles, 11);
					if (t != 0)
						return t;
					baseUpper = 0x1D49C;
					baseLower = 0x1D4B6;
				} else {
					baseUpper = 0x1D4D0;
					baseLower = 0x1D4EA;
				}
				break;
			case kScriptFraktur:
				if (!bold) {
					static const char32_t kHoles[][2] = {
						{ 'C', U'ℭ' }, { 'H', U'ℌ' }, { 'I', U'ℑ' },
						{ 'R', U'ℜ' }, { 'Z', U'ℨ' }
					};
					char32_t t = hole(c, kHoles, 5);
					if (t != 0)
						return t;
					baseUpper = 0x1D504;
					baseLower = 0x1D51E;
				} else {
					baseUpper = 0x1D56C;
					baseLower = 0x1D586;
				}
				break;
			case kScriptDoubleStruck:
			{
				static const char32_t kHoles[][2] = {
					{ 'C', U'ℂ' }, { 'H', U'ℍ' }, { 'N', U'ℕ' },
					{ 'P', U'ℙ' }, { 'Q', U'ℚ' }, { 'R', U'ℝ' },
					{ 'Z', U'ℤ' }
				};
				char32_t t = hole(c, kHoles, 7);
				if (t != 0)
					return t;
				baseUpper = 0x1D538;
				baseLower = 0x1D552;
				break;
			}
			case kScriptSansSerif:
				if (!bold && !italic) {
					baseUpper = 0x1D5A0;
					baseLower = 0x1D5BA;
				} else if (bold && !italic) {
					baseUpper = 0x1D5D4;
					baseLower = 0x1D5EE;
				} else if (!bold && italic) {
					baseUpper = 0x1D608;
					baseLower = 0x1D622;
				} else {
					baseUpper = 0x1D63C;
					baseLower = 0x1D656;
				}
				break;
			case kScriptMonospace:
				baseUpper = 0x1D670;
				baseLower = 0x1D68A;
				break;
			default:
				return c;
		}
		return (upperCase ? baseUpper : baseLower) + k;
	}
	if (c >= '0' && c <= '9') {
		uint32_t k = c - '0';
		if (script == kScriptRoman && bold)
			return 0x1D7CE + k;
		if (script == kScriptDoubleStruck)
			return 0x1D7D8 + k;
		if (script == kScriptSansSerif)
			return (bold ? 0x1D7EC : 0x1D7E2) + k;
		if (script == kScriptMonospace)
			return 0x1D7F6 + k;
		return c;
	}
	// Greek (roman alphabet only).
	if (script == kScriptRoman && (bold || italic)) {
		uint32_t capital;
		uint32_t small;
		if (bold && !italic) {
			capital = 0x1D6A8;
			small = 0x1D6C2;
		} else if (!bold && italic) {
			capital = 0x1D6E2;
			small = 0x1D6FC;
		} else {
			capital = 0x1D71C;
			small = 0x1D736;
		}
		uint32_t u = c;
		if (u >= 0x391 && u <= 0x3A9 && u != 0x3A2)
			return capital + (u - 0x391);
		if (u >= 0x3B1 && u <= 0x3C9)
			return small + (u - 0x3B1);
		int extra = -1;
		switch (c) {
			case U'∂': extra = 25; break;
			case U'ϵ': extra = 26; break;
			case U'ϑ': extra = 27; break;
			case U'ϰ': extra = 28; break;
			case U'ϕ': extra = 29; break;
			case U'ϱ': extra = 30; break;
			case U'ϖ': extra = 31; break;
		}
		if (extra >= 0 && italic)
			return small + extra;
	}
	return c;
}


Class
MathClass(char32_t c)
{
	static const char32_t kBinary[] = U"+−-±∓×÷·∙∗*∘⊕⊖⊗⊘⊙⊚⊛∪∩∧∨∖⋅⋆⊎⊓⊔⋄⊞⊟⊠⊡⋉⋊⋋⋌⋎⋏⋒⋓∔∸≀⨿⊼⊻⊽";
	static const char32_t kRelation[] = U"=<>≤≥≠≈≡≢∼≃≅≐∝≪≫≺≻≼≽⊂⊃⊆⊇⊄⊅⊈⊉⊊⊋∈∉∋∌⊥∥∦∣∤≔≕≝≜≞≟→"
		U"←↔⇒⇐⇔↦⟼⟶⟵⟷⟹⟸⟺↑↓↕⇑⇓⇕↗↘↙↖⊢⊣⊨⊩⊪⊬⊭⊮⊯≲≳≍⊏⊐⊑⊒⋢⋣≶≷≮≯≰"
		U"≱≦≧⩽⩾:∶∷∺∻≗≙≚≑≒≓≖⇌⇋⇄⇆⇇⇉⇈⇊↪↩↼↽⇀⇁↿↾⇃⇂↶↷↺↻⊸↜↝↞↠↢↣"
		U"↫↬↭⇚⇛↰↱⇝≁≄≉≇≭≨≩⊀⊁⋠⋡⋦⋧⋨⋩⋪⋫⋬⋭⋈∴∵≏≎⋘⋙⊲⊳⊴⊵⋐⋑";
	for (const char32_t* p = kBinary; *p != 0; p++) {
		if (*p == c)
			return kClassBin;
	}
	for (const char32_t* p = kRelation; *p != 0; p++) {
		if (*p == c)
			return kClassRel;
	}
	switch (c) {
		case '(': case '[': case '{': case U'⟨': case U'⌈': case U'⌊':
		case U'⟦': case U'〈':
			return kClassOpen;
		case ')': case ']': case '}': case U'⟩': case U'⌉': case U'⌋':
		case U'⟧': case U'〉': case '!':
			return kClassClose;
		case ',': case ';':
			return kClassPunct;
	}
	if (IsNaryChar(c))
		return kClassOp;
	return kClassOrd;
}


// #pragma mark - tree walks


Arg
MergeRuns(Arg arg)
{
	Arg out;
	out.reserve(arg.size());
	for (Node& node : arg) {
		if (node.kind == kRun) {
			if (!out.empty() && out.back().kind == kRun
				&& out.back().run.SameLook(node.run)
				&& node.run.lineBreak < 0) {
				out.back().run.text += node.run.text;
				continue;
			}
			out.push_back(std::move(node));
		} else
			out.push_back(MapArgs(std::move(node), MergeRuns));
	}
	return out;
}


Node
MapArgs(Node node, Arg (*function)(Arg))
{
	for (Arg& arg : node.args)
		arg = function(std::move(arg));
	return node;
}


bool
TooDeep(const Node& node)
{
	std::vector<std::pair<const Node*, size_t> > stack;
	stack.push_back(std::make_pair(&node, (size_t)1));
	while (!stack.empty()) {
		std::pair<const Node*, size_t> top = stack.back();
		stack.pop_back();
		if (top.second >= kWrapDepth)
			return true;
		for (const Arg& arg : top.first->args) {
			for (const Node& child : arg)
				stack.push_back(std::make_pair(&child, top.second + 1));
		}
	}
	return false;
}


bool
AnyTooDeep(const Arg& arg)
{
	for (const Node& node : arg) {
		if (TooDeep(node))
			return true;
	}
	return false;
}


// #pragma mark - linear format out


// Rust's char::is_alphanumeric: Unicode letters and numbers.
static bool
is_alphanumeric(char32_t c)
{
	return u_isalnum((UChar32)c) || u_hasBinaryProperty((UChar32)c,
		UCHAR_ALPHABETIC);
}


static void lin_arg(const Arg& a, std::u32string& s, size_t depth);
static void lin_node(const Node& n, std::u32string& s, size_t depth);


static char32_t
first_lin_char(const Node& n)
{
	switch (n.kind) {
		case kRun:
			return n.run.text.empty() ? 0 : n.run.text[0];
		case kFunction:
			return n.args[0].empty() ? 0 : first_lin_char(n.args[0][0]);
		case kScripts:
			if (n.scripts == kPre)
				return 0;
			return n.args[0].empty() ? 0 : first_lin_char(n.args[0][0]);
		case kLimit:
		case kFraction:
			return n.args[0].empty() ? 0 : first_lin_char(n.args[0][0]);
		default:
			return 0;
	}
}


static void
lin_arg(const Arg& a, std::u32string& s, size_t depth)
{
	if (depth > kMaxDepth)
		return;
	for (size_t i = 0; i < a.size(); i++) {
		const Node& n = a[i];
		lin_node(n, s, depth + 1);
		// A bare script or limit ends at a space: a letter, digit or period
		// after it is its own item.
		// Round 8: so does any structure that ends in a bare operand (a
		// fraction's denominator, a root, a sum, a function's argument), or
		// typing after it builds it up again with the next letter inside.
		if (n.kind != kRun) {
			bool endsBare = !s.empty()
				&& (is_alphanumeric(s.back()) || s.back() == '.');
			if (!endsBare)
				continue;
			bool next = false;
			if (i + 1 < a.size()) {
				char32_t c = first_lin_char(a[i + 1]);
				next = c != 0 && (is_alphanumeric(c) || c == '.');
			}
			// So does a `,` before a digit (`x^2,3`).
			bool commaDigit = false;
			if (!next) {
				std::u32string following;
				for (size_t k = i + 1; k < a.size() && a[k].kind == kRun
						&& following.size() < 2; k++)
					following += a[k].run.text;
				commaDigit = following.size() >= 2 && following[0] == ','
					&& following[1] >= '0' && following[1] <= '9';
			}
			if (next || commaDigit)
				s += U' ';
		}
	}
}


static bool
is_number(const std::u32string& t)
{
	auto digit = [&](size_t k) {
		return k < t.size() && t[k] >= '0' && t[k] <= '9';
	};
	if (!(digit(0) || (!t.empty() && t[0] == '.' && digit(1))))
		return false;
	for (size_t k = 0; k < t.size(); k++) {
		char32_t c = t[k];
		if (c >= '0' && c <= '9')
			continue;
		if ((c == '.' || c == ',') && digit(k + 1))
			continue;
		return false;
	}
	return true;
}


static bool
simple_operand(const Arg& a)
{
	if (a.size() != 1)
		return false;
	if (a[0].kind == kDelimiter)
		return true;
	if (a[0].kind != kRun)
		return false;
	const std::u32string& t = a[0].run.text;
	if (t.size() == 1)
		return std::u32string(U"+-−=/^_ ").find(t[0]) == std::u32string::npos;
	for (char32_t c : t) {
		if (!is_alphanumeric(c) && c != '.')
			return false;
	}
	return true;
}


static void
lin_operand(const Arg& a, std::u32string& s, size_t depth)
{
	std::u32string inner;
	lin_arg(a, inner, depth);
	if (simple_operand(a) && !inner.empty())
		s += inner;
	else
		s += U"(" + inner + U")";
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


static void
lin_base(const Arg& a, std::u32string& s, size_t depth)
{
	std::u32string inner;
	lin_arg(a, inner, depth);
	bool invisible = a.size() == 1 && a[0].kind == kDelimiter
		&& a[0].begin == 0 && a[0].end == 0 && a[0].args.size() == 1;
	bool isRun = a.size() == 1 && a[0].kind == kRun;
	bool op = isRun && all_boundary(a[0].run.text);
	bool number = isRun && is_number(a[0].run.text);
	bool name = isRun && a[0].run.style == kStylePlain
		&& IsFunctionName(a[0].run.text);
	bool letters = isRun && a[0].run.text.size() > 1 && !number && !name;
	bool joins = !s.empty()
		&& ((s.back() >= '0' && s.back() <= '9') || s.back() == '.'
			|| s.back() == ',')
		&& !inner.empty()
		&& ((inner[0] >= '0' && inner[0] <= '9') || inner[0] == '.');
	if ((simple_operand(a) || number) && !inner.empty() && !invisible && !op
		&& !letters && !joins)
		s += inner;
	else
		s += U"〖" + inner + U"〗";
}


static void
lin_script(const Arg& a, std::u32string& s, size_t depth)
{
	if (a.size() == 1 && a[0].kind == kRun && a[0].run.text.size() > 1) {
		const Run& r = a[0].run;
		bool uprightName = r.style == kStylePlain && IsFunctionName(r.text);
		bool number = r.text[0] >= '0' && r.text[0] <= '9';
		bool word = is_alphanumeric(r.text[0])
			&& !(r.text[0] >= '0' && r.text[0] <= '9');
		for (char32_t c : r.text) {
			if (!is_alphanumeric(c) && c != '.')
				number = false;
			if (!is_alphanumeric(c))
				word = false;
		}
		bool uprightOther = r.style == kStylePlain && !uprightName;
		if (uprightOther || (!number && !word)) {
			s += U"(" + r.text + U")";
			return;
		}
	}
	lin_operand(a, s, depth);
}


static void
lin_node(const Node& n, std::u32string& s, size_t depth)
{
	switch (n.kind) {
		case kRun:
			s += n.run.text;
			break;
		case kFraction:
			lin_operand(n.args[0], s, depth);
			switch (n.fraction) {
				case kFractionSkewed: s += U'⁄'; break;
				case kFractionLinear: s += U'∕'; break;
				case kFractionNoBar: s += U'¦'; break;
				default: s += U'/'; break;
			}
			lin_operand(n.args[1], s, depth);
			break;
		case kScripts:
			if (n.scripts == kPre) {
				s += U'_';
				lin_script(n.args[1], s, depth);
				s += U'^';
				lin_script(n.args[2], s, depth);
				s += U'▒';
				lin_operand(n.args[0], s, depth);
				break;
			}
			lin_base(n.args[0], s, depth);
			if (n.scripts == kSub || n.scripts == kSubSup) {
				s += U'_';
				lin_script(n.args[1], s, depth);
			}
			if (n.scripts == kSup || n.scripts == kSubSup) {
				s += U'^';
				lin_script(n.args[2], s, depth);
			}
			break;
		case kRadical:
			if (n.degreeHidden || n.args[0].empty()) {
				s += U'√';
				lin_operand(n.args[1], s, depth);
			} else {
				s += U"√(";
				lin_arg(n.args[0], s, depth);
				s += U'&';
				lin_arg(n.args[1], s, depth);
				s += U')';
			}
			break;
		case kNary:
			s += n.character;
			// A shown limit is written even when empty (`_()`).
			if (!n.subHidden) {
				s += U'_';
				lin_script(n.args[0], s, depth);
			}
			if (!n.supHidden) {
				s += U'^';
				lin_script(n.args[1], s, depth);
			}
			s += U'▒';
			lin_operand(n.args[2], s, depth);
			break;
		case kDelimiter:
		{
			bool pair = n.begin != 0 && n.end != 0 && Closer(n.begin) == n.end;
			bool invisible = n.begin == 0 && n.end == 0;
			if (pair)
				s += n.begin;
			else if (invisible)
				s += U'〖';
			else {
				s += U'├';
				if (n.begin != 0)
					s += n.begin;
			}
			for (size_t i = 0; i < n.args.size(); i++) {
				if (i > 0)
					s += U'│';
				lin_arg(n.args[i], s, depth);
			}
			if (pair)
				s += n.end;
			else if (invisible)
				s += U'〗';
			else {
				if (n.end != 0)
					s += n.end;
				s += U'┤';
			}
			break;
		}
		case kFunction:
			lin_arg(n.args[0], s, depth);
			s += U'⁡';
			lin_operand(n.args[1], s, depth);
			break;
		case kLimit:
			lin_operand(n.args[0], s, depth);
			s += n.upper ? U'┴' : U'┬';
			lin_script(n.args[1], s, depth);
			break;
		case kAccent:
			lin_operand(n.args[0], s, depth);
			s += n.character;
			break;
		case kBar:
			s += n.top ? U'¯' : U'▁';
			lin_operand(n.args[0], s, depth);
			break;
		case kBorderBox:
			s += U'▭';
			lin_operand(n.args[0], s, depth);
			break;
		case kBox:
			s += U'□';
			lin_operand(n.args[0], s, depth);
			break;
		case kGroupChar:
			s += n.character;
			lin_operand(n.args[0], s, depth);
			break;
		case kEquationArray:
			// A numbered equation (`E=mc^2#(1)`) is written as its one row.
			if (n.args.size() == 1 && HasNumberMark(n.args[0])) {
				lin_arg(n.args[0], s, depth);
				break;
			}
			s += U"█(";
			for (size_t i = 0; i < n.args.size(); i++) {
				if (i > 0)
					s += U'@';
				lin_arg(n.args[i], s, depth);
			}
			s += U')';
			break;
		case kMatrix:
		{
			s += U"■(";
			std::vector<std::vector<Arg> > rows = MatrixRows(n);
			for (size_t i = 0; i < rows.size(); i++) {
				if (i > 0)
					s += U'@';
				for (size_t j = 0; j < rows[i].size(); j++) {
					if (j > 0)
						s += U'&';
					lin_arg(rows[i][j], s, depth);
				}
			}
			s += U')';
			break;
		}
		case kPhantom:
			s += U'⟡';
			lin_operand(n.args[0], s, depth);
			break;
	}
}


std::u32string
ToLinear(const Arg& nodes)
{
	std::u32string s;
	lin_arg(nodes, s, 0);
	return s;
}


// #pragma mark - UTF-8


std::u32string
FromUTF8(const char* text, size_t length)
{
	std::u32string out;
	out.reserve(length);
	const unsigned char* p = (const unsigned char*)text;
	const unsigned char* end = p + length;
	while (p < end) {
		uint32_t c = *p++;
		int extra = 0;
		// Check of round 8, N22: 0xF5 to 0xFF never start a character,
		// and a character in more bytes than it needs (0xC0 0x80 for NUL)
		// is not one.
		uint32_t least = 0;
		if (c >= 0xF5) {
			out += U'�';
			continue;
		} else if (c >= 0xF0) {
			c &= 0x07;
			extra = 3;
			least = 0x10000;
		} else if (c >= 0xE0) {
			c &= 0x0F;
			extra = 2;
			least = 0x800;
		} else if (c >= 0xC0) {
			c &= 0x1F;
			extra = 1;
			least = 0x80;
		} else if (c >= 0x80) {
			out += U'�';
			continue;
		}
		bool bad = false;
		for (int i = 0; i < extra; i++) {
			if (p >= end || (*p & 0xC0) != 0x80) {
				bad = true;
				break;
			}
			c = (c << 6) | (*p++ & 0x3F);
		}
		if (bad || c < least || c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF))
			c = 0xFFFD;
		out += (char32_t)c;
	}
	return out;
}


std::u32string
FromUTF8(const std::string& text)
{
	return FromUTF8(text.data(), text.size());
}


std::string
ToUTF8(char32_t c)
{
	std::string out;
	if (c < 0x80)
		out += (char)c;
	else if (c < 0x800) {
		out += (char)(0xC0 | (c >> 6));
		out += (char)(0x80 | (c & 0x3F));
	} else if (c < 0x10000) {
		out += (char)(0xE0 | (c >> 12));
		out += (char)(0x80 | ((c >> 6) & 0x3F));
		out += (char)(0x80 | (c & 0x3F));
	} else if (c <= 0x10FFFF) {
		out += (char)(0xF0 | (c >> 18));
		out += (char)(0x80 | ((c >> 12) & 0x3F));
		out += (char)(0x80 | ((c >> 6) & 0x3F));
		out += (char)(0x80 | (c & 0x3F));
	}
	return out;
}


std::string
ToUTF8(const std::u32string& text)
{
	std::string out;
	out.reserve(text.size());
	for (char32_t c : text)
		out += ToUTF8(c);
	return out;
}


}	// namespace EquationTree
}	// namespace BDocumentKit
