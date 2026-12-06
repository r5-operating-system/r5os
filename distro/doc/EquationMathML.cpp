/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from craft-libs crates/math/src/mathml.rs and
 * crates/odf/src/text/formula_size.rs at
 * 5299d8d97dc04648dff735d1bd6f60bd18f10b35 (MIT OR Apache-2.0, taken as MIT).
 * SPDX-SnippetEnd
 */


// Equations as Presentation MathML, the content of an OpenDocument formula
// object. The writer walks the tree and wraps it in <semantics> with the
// linear format as an application/x-unicodemath annotation, which other
// programs ignore and the reader takes back exactly. The reader takes that
// annotation when present, else builds the tree from the presentation
// elements. Both bound their nesting and size.


#include "private/EquationTree.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#include <algorithm>

#include <unicode/uchar.h>

#include "pugixml.hpp"


namespace BDocumentKit {
namespace EquationTree {


static const char* const kNamespace = "http://www.w3.org/1998/Math/MathML";
static const char* const kUnicodeMath = "application/x-unicodemath";
static const size_t kMaxNodes = 20000;
// Check of round 8, N17: elements in a formula, as for Office Math, and
// the bytes of text read from one element.
static const size_t kMaxElements = 250000;
static const size_t kMaxElementText = 1024 * 1024;
// Check of round 8, N2: the longest UnicodeMath annotation used; a longer
// one is left for the tree (ParseLinear() reads 20000 characters).
static const size_t kMaxAnnotation = 20000;

// Check of round 8, N11: set when the source held more than is kept.
static thread_local bool sCut = false;


// Check of round 8, N23: the characters XML 1.0 allows.
static bool
xml_char_ok(char32_t c)
{
	return c == '\t' || c == '\n' || c == '\r'
		|| (c >= 0x20 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD)
		|| (c >= 0x10000 && c <= 0x10FFFF);
}


static std::string
esc(const std::u32string& s)
{
	std::string o;
	for (char32_t c : s) {
		switch (c) {
			case '&': o += "&amp;"; break;
			case '<': o += "&lt;"; break;
			case '>': o += "&gt;"; break;
			case '"': o += "&quot;"; break;
			default:
				if (!xml_char_ok(c))
					break;
				o += ToUTF8(c);
		}
	}
	return o;
}


static bool
is_alphabetic(char32_t c)
{
	return u_hasBinaryProperty((UChar32)c, UCHAR_ALPHABETIC);
}


static bool
is_whitespace(char32_t c)
{
	return u_isUWhiteSpace((UChar32)c);
}


static bool
is_digit(char32_t c)
{
	return c >= '0' && c <= '9';
}


// #pragma mark - writer


static void arg(const Arg& a, std::string& o, size_t depth, bool equationArray);


static void
group(const Arg& a, std::string& o, size_t depth)
{
	o += "<mrow>";
	arg(a, o, depth, false);
	o += "</mrow>";
}


static void
mo(char32_t c, const std::string& attributes, std::string& o)
{
	o += "<mo" + attributes + ">" + esc(std::u32string(1, c)) + "</mo>";
}


static void
write_run(const Run& r, std::string& o, bool equationArray)
{
	std::string color;
	if (r.hasColor) {
		char hex[32];
		snprintf(hex, sizeof(hex), " mathcolor=\"#%06X\"",
			(unsigned)(r.color & 0xFFFFFF));
		color = hex;
	}
	if (r.normal) {
		if (!r.text.empty())
			o += "<mtext" + color + ">" + esc(r.text) + "</mtext>";
		return;
	}
	bool bold = r.style == kStyleBold || r.style == kStyleBoldItalic;
	bool italic = r.style == kStyleDefault ? r.script == kScriptRoman
		: (r.style == kStyleItalic || r.style == kStyleBoldItalic);
	const std::u32string& cs = r.text;
	size_t i = 0;
	while (i < cs.size()) {
		char32_t c = cs[i];
		if (is_digit(c) || (c == '.' && i + 1 < cs.size()
				&& is_digit(cs[i + 1]))) {
			std::u32string number;
			while (i < cs.size()) {
				char32_t d = cs[i];
				bool more = is_digit(d) || d == '.'
					|| (d == ',' && i + 1 < cs.size() && is_digit(cs[i + 1]));
				if (!more)
					break;
				number += bold ? MathAlphanumeric(d, true, false, kScriptRoman)
					: d;
				i++;
			}
			o += "<mn" + color + ">" + esc(number) + "</mn>";
			continue;
		}
		i++;
		if (is_whitespace(c) || (equationArray && c == '&'))
			continue;
		std::u32string one(1, c);
		if (is_alphabetic(c)) {
			if (bold || r.script != kScriptRoman) {
				char32_t m = MathAlphanumeric(c, bold, italic, r.script);
				const char* plain = m == c && !italic
					? " mathvariant=\"normal\"" : "";
				o += std::string("<mi") + plain + color + ">"
					+ esc(std::u32string(1, m)) + "</mi>";
			} else if (italic)
				o += "<mi" + color + ">" + esc(one) + "</mi>";
			else {
				o += "<mi mathvariant=\"normal\"" + color + ">" + esc(one)
					+ "</mi>";
			}
		} else if (MathClass(c) == kClassOrd
			&& !(c < 0x80 && ispunct((int)c)) && c != 0x2061) {
			// Infinity, partial and the like: identifiers, not operators.
			o += "<mi" + color + ">" + esc(one) + "</mi>";
		} else
			mo(c, color, o);
	}
}


// A function name: one upright identifier when it's plain text.
static void
func_name(const Arg& name, std::string& o, size_t depth)
{
	if (name.size() == 1 && name[0].kind == kRun && !name[0].run.normal
		&& !name[0].run.text.empty()) {
		bool letters = true;
		for (char32_t c : name[0].run.text) {
			if (!is_alphabetic(c))
				letters = false;
		}
		if (letters) {
			o += "<mi>" + esc(name[0].run.text) + "</mi>";
			return;
		}
	}
	group(name, o, depth);
}


struct accent_pair {
	char32_t	combining;
	char32_t	spacing;
};


static const accent_pair kAccents[] = {
	{ 0x0302, '^' }, { 0x0303, '~' }, { 0x0304, U'¯' }, { 0x0305, 0x203E },
	{ 0x0306, U'˘' }, { 0x0307, U'˙' }, { 0x0308, U'¨' }, { 0x030C, U'ˇ' },
	{ 0x0301, U'´' }, { 0x0300, '`' }, { 0x030A, U'˚' }, { 0x20D7, U'→' },
	{ 0x20D6, U'←' }, { 0x20E1, U'↔' }, { 0x20D1, U'⇀' }, { 0x20D0, U'↼' },
	{ 0, 0 }
};


static char32_t
spacing_accent(char32_t c)
{
	for (size_t i = 0; kAccents[i].combining != 0; i++) {
		if (kAccents[i].combining == c)
			return kAccents[i].spacing;
	}
	return c;
}


static char32_t
combining_accent(char32_t c)
{
	switch (c) {
		case U'ˆ': c = '^'; break;
		case U'˜': c = '~'; break;
		case U'‾': c = 0x203E; break;
		case 0x20D7: case 0x0302: case 0x0303: case 0x0307: case 0x0308:
			return c;
	}
	for (size_t i = 0; kAccents[i].combining != 0; i++) {
		if (kAccents[i].spacing == c)
			return kAccents[i].combining;
	}
	return 0;
}


static void
write_node(const Node& n, std::string& o, size_t depth, bool equationArray)
{
	switch (n.kind) {
		case kRun:
			write_run(n.run, o, equationArray);
			break;
		case kFraction:
			if (n.fraction == kFractionBar || n.fraction == kFractionNoBar) {
				o += n.fraction == kFractionNoBar
					? "<mfrac linethickness=\"0\">" : "<mfrac>";
				group(n.args[0], o, depth);
				group(n.args[1], o, depth);
				o += "</mfrac>";
			} else {
				o += "<mrow>";
				group(n.args[0], o, depth);
				mo(n.fraction == kFractionSkewed ? U'⁄' : '/', "", o);
				group(n.args[1], o, depth);
				o += "</mrow>";
			}
			break;
		case kScripts:
			switch (n.scripts) {
				case kSup:
					o += "<msup>";
					group(n.args[0], o, depth);
					group(n.args[2], o, depth);
					o += "</msup>";
					break;
				case kSub:
					o += "<msub>";
					group(n.args[0], o, depth);
					group(n.args[1], o, depth);
					o += "</msub>";
					break;
				case kSubSup:
					o += "<msubsup>";
					group(n.args[0], o, depth);
					group(n.args[1], o, depth);
					group(n.args[2], o, depth);
					o += "</msubsup>";
					break;
				default:
					o += "<mmultiscripts>";
					group(n.args[0], o, depth);
					o += "<mprescripts/>";
					if (n.args[1].empty())
						o += "<none/>";
					else
						group(n.args[1], o, depth);
					if (n.args[2].empty())
						o += "<none/>";
					else
						group(n.args[2], o, depth);
					o += "</mmultiscripts>";
			}
			break;
		case kRadical:
			if (n.degreeHidden || n.args[0].empty()) {
				o += "<msqrt>";
				arg(n.args[1], o, depth, false);
				o += "</msqrt>";
			} else {
				o += "<mroot>";
				group(n.args[1], o, depth);
				group(n.args[0], o, depth);
				o += "</mroot>";
			}
			break;
		case kNary:
		{
			bool underOver = n.limitPlace == kLimitDefault
				? !IsIntegral(n.character)
				: n.limitPlace == kLimitUnderOver;
			bool hasSub = !n.subHidden && !n.args[0].empty();
			bool hasSup = !n.supHidden && !n.args[1].empty();
			const char* tag = "";
			if (hasSub && hasSup)
				tag = underOver ? "munderover" : "msubsup";
			else if (hasSub)
				tag = underOver ? "munder" : "msub";
			else if (hasSup)
				tag = underOver ? "mover" : "msup";
			o += "<mrow>";
			if (tag[0] != '\0')
				o += std::string("<") + tag + ">";
			mo(n.character, " largeop=\"true\" movablelimits=\"false\"", o);
			if (hasSub)
				group(n.args[0], o, depth);
			if (hasSup)
				group(n.args[1], o, depth);
			if (tag[0] != '\0')
				o += std::string("</") + tag + ">";
			group(n.args[2], o, depth);
			o += "</mrow>";
			break;
		}
		case kDelimiter:
		{
			std::string stretchy = n.grow ? "" : " stretchy=\"false\"";
			o += "<mrow>";
			if (n.begin != 0)
				mo(n.begin, " fence=\"true\" form=\"prefix\"" + stretchy, o);
			for (size_t i = 0; i < n.args.size(); i++) {
				if (i > 0) {
					mo(n.separator != 0 ? n.separator : '|',
						" separator=\"true\"" + stretchy, o);
				}
				group(n.args[i], o, depth);
			}
			if (n.end != 0)
				mo(n.end, " fence=\"true\" form=\"postfix\"" + stretchy, o);
			o += "</mrow>";
			break;
		}
		case kFunction:
			o += "<mrow>";
			func_name(n.args[0], o, depth);
			mo(0x2061, "", o);
			group(n.args[1], o, depth);
			o += "</mrow>";
			break;
		case kLimit:
			o += n.upper ? "<mover>" : "<munder>";
			func_name(n.args[0], o, depth);
			group(n.args[1], o, depth);
			o += n.upper ? "</mover>" : "</munder>";
			break;
		case kAccent:
			o += "<mover accent=\"true\">";
			group(n.args[0], o, depth);
			mo(spacing_accent(n.character), "", o);
			o += "</mover>";
			break;
		case kBar:
			if (n.top) {
				o += "<mover accent=\"true\">";
				group(n.args[0], o, depth);
				mo(0x203E, "", o);
				o += "</mover>";
			} else {
				o += "<munder accentunder=\"true\">";
				group(n.args[0], o, depth);
				mo('_', "", o);
				o += "</munder>";
			}
			break;
		case kBorderBox:
		{
			static const char* const kSides[] = { "top", "bottom", "left",
				"right" };
			static const char* const kStrikes[] = { "horizontalstrike",
				"verticalstrike", "updiagonalstrike", "downdiagonalstrike" };
			std::vector<std::string> notation;
			for (int i = 0; i < 4; i++) {
				if (!n.hide[i])
					notation.push_back(kSides[i]);
			}
			if (notation.size() == 4)
				notation.assign(1, "box");
			for (int i = 0; i < 4; i++) {
				if (n.strike[i])
					notation.push_back(kStrikes[i]);
			}
			std::string joined;
			for (size_t i = 0; i < notation.size(); i++) {
				if (i > 0)
					joined += ' ';
				joined += notation[i];
			}
			o += "<menclose notation=\"" + joined + "\">";
			arg(n.args[0], o, depth, false);
			o += "</menclose>";
			break;
		}
		case kBox:
			group(n.args[0], o, depth);
			break;
		case kGroupChar:
			o += n.top ? "<mover>" : "<munder>";
			group(n.args[0], o, depth);
			mo(n.character, " stretchy=\"true\"", o);
			o += n.top ? "</mover>" : "</munder>";
			break;
		case kEquationArray:
			// displaystyle marks an equation array; a bare one-column
			// table reads as a matrix.
			o += "<mtable displaystyle=\"true\">";
			for (const Arg& row : n.args) {
				o += "<mtr><mtd>";
				arg(row, o, depth, true);
				o += "</mtd></mtr>";
			}
			o += "</mtable>";
			break;
		case kMatrix:
		{
			o += "<mtable>";
			std::vector<std::vector<Arg> > rows = MatrixRows(n);
			for (const std::vector<Arg>& row : rows) {
				o += "<mtr>";
				for (size_t k = 0; k < row.size(); k++) {
					int jc = k < n.columnJustify.size() ? n.columnJustify[k]
						: kColumnCenter;
					if (jc == kColumnLeft)
						o += "<mtd columnalign=\"left\">";
					else if (jc == kColumnRight)
						o += "<mtd columnalign=\"right\">";
					else
						o += "<mtd>";
					arg(row[k], o, depth, false);
					o += "</mtd>";
				}
				o += "</mtr>";
			}
			o += "</mtable>";
			break;
		}
		case kPhantom:
		{
			std::string pad;
			if (n.zeroWidth)
				pad += " width=\"0\"";
			if (n.zeroAscent)
				pad += " height=\"0\"";
			if (n.zeroDescent)
				pad += " depth=\"0\"";
			if (!pad.empty())
				o += "<mpadded" + pad + ">";
			o += n.show ? "<mrow>" : "<mphantom>";
			arg(n.args[0], o, depth, false);
			o += n.show ? "</mrow>" : "</mphantom>";
			if (!pad.empty())
				o += "</mpadded>";
			break;
		}
	}
}


static void
arg(const Arg& a, std::string& o, size_t depth, bool equationArray)
{
	if (depth > kMaxDepth)
		return;
	for (const Node& n : a)
		write_node(n, o, depth + 1, equationArray);
}


std::string
WriteMathML(const Arg& nodes, bool display)
{
	std::string o = std::string("<math xmlns=\"") + kNamespace + "\"";
	if (display)
		o += " display=\"block\"";
	o += "><semantics><mrow>";
	arg(nodes, o, 0, false);
	o += "</mrow>";
	std::u32string linear = ToLinear(nodes);
	if (!linear.empty()) {
		o += std::string("<annotation encoding=\"") + kUnicodeMath + "\">"
			+ esc(linear) + "</annotation>";
	}
	o += "</semantics></math>";
	return o;
}


// #pragma mark - reader


static const char*
local(const char* name)
{
	const char* colon = strrchr(name, ':');
	return colon != NULL ? colon + 1 : name;
}


static bool
is(pugi::xml_node e, const char* name)
{
	return strcasecmp(local(e.name()), name) == 0;
}


static const char*
attribute(pugi::xml_node e, const char* name)
{
	for (pugi::xml_attribute a = e.first_attribute(); a;
			a = a.next_attribute()) {
		if (strcmp(local(a.name()), name) == 0)
			return a.value();
	}
	return NULL;
}


static std::string
trim(const std::string& s)
{
	size_t start = s.find_first_not_of(" \t\r\n");
	if (start == std::string::npos)
		return std::string();
	size_t end = s.find_last_not_of(" \t\r\n");
	return s.substr(start, end - start + 1);
}


static void
text_into(pugi::xml_node e, std::string& s, size_t depth)
{
	if (depth > kMaxDepth) {
		sCut = true;
		return;
	}
	for (pugi::xml_node c = e.first_child(); c; c = c.next_sibling()) {
		// Check of round 8, N17: at most kMaxElementText bytes.
		if (s.size() > kMaxElementText) {
			sCut = true;
			s.resize(kMaxElementText);
			return;
		}
		if (c.type() == pugi::node_pcdata || c.type() == pugi::node_cdata)
			s += c.value();
		else if (c.type() == pugi::node_element)
			text_into(c, s, depth + 1);
	}
	if (s.size() > kMaxElementText) {
		sCut = true;
		s.resize(kMaxElementText);
	}
}


static std::string
text_of(pugi::xml_node e)
{
	std::string s;
	text_into(e, s, 0);
	return s;
}


static std::vector<pugi::xml_node>
elements(pugi::xml_node e)
{
	std::vector<pugi::xml_node> out;
	for (pugi::xml_node c = e.first_child(); c; c = c.next_sibling()) {
		if (c.type() != pugi::node_element)
			continue;
		// Check of round 8, N17: no more than the tree can take.
		if (out.size() >= kMaxNodes) {
			sCut = true;
			break;
		}
		out.push_back(c);
	}
	return out;
}


static Arg elem(pugi::xml_node e, size_t depth, size_t& budget);


// A sequence of elements; an n-ary operator without an operand takes the
// next element.
static Arg
seq(const std::vector<pugi::xml_node>& els, size_t depth, size_t& budget)
{
	Arg out;
	size_t i = 0;
	while (i < els.size()) {
		pugi::xml_node el = els[i++];
		// A function name applies to the next element even without U+2061.
		if (is(el, "mi") && i < els.size() && !is(els[i], "mo")) {
			std::u32string t = FromUTF8(trim(text_of(el)));
			if (IsFunctionName(t) && budget > 0) {
				budget--;
				pugi::xml_node next = els[i++];
				Arg name(1, MakeRun(Run::Plain(t)));
				out.push_back(MakeFunction(std::move(name),
					elem(next, depth + 1, budget)));
				continue;
			}
		}
		Arg a = elem(el, depth, budget);
		if (a.size() == 1 && a[0].kind == kNary && a[0].args[2].empty()
			&& i < els.size())
			a[0].args[2] = elem(els[i++], depth, budget);
		out.insert(out.end(), a.begin(), a.end());
	}
	return out;
}


static Arg
children(pugi::xml_node e, size_t depth, size_t& budget)
{
	return seq(elements(e), depth, budget);
}


static Arg
nth(pugi::xml_node e, size_t k, size_t depth, size_t& budget)
{
	std::vector<pugi::xml_node> els = elements(e);
	return k < els.size() ? elem(els[k], depth, budget) : Arg();
}


static char32_t
lone_char(const Arg& a)
{
	if (a.size() != 1 || a[0].kind != kRun)
		return 0;
	std::u32string t = FromUTF8(trim(ToUTF8(a[0].run.text)));
	return t.size() == 1 ? t[0] : 0;
}


static bool
word(const Arg& a)
{
	if (a.size() != 1 || a[0].kind != kRun || a[0].run.text.size() < 2)
		return false;
	for (char32_t c : a[0].run.text) {
		if (!is_alphabetic(c))
			return false;
	}
	return true;
}


static Node
nary(char32_t c, int limitPlace, Arg sub, Arg sup)
{
	int natural = IsIntegral(c) ? kLimitSubSup : kLimitUnderOver;
	bool subHidden = sub.empty();
	bool supHidden = sup.empty();
	return MakeNary(c, limitPlace == natural ? kLimitDefault : limitPlace,
		false, subHidden, supHidden, std::move(sub), std::move(sup), Arg());
}


static bool
has_align_mark(pugi::xml_node e, size_t depth)
{
	if (depth > 4)
		return false;
	for (pugi::xml_node c : elements(e)) {
		if (is(c, "maligngroup") || is(c, "malignmark")
			|| has_align_mark(c, depth + 1))
			return true;
	}
	return false;
}


static bool
has_word(const char* list, const char* word)
{
	std::string s(list);
	size_t start = 0;
	while (start < s.size()) {
		size_t end = s.find_first_of(" \t\r\n", start);
		if (end == std::string::npos)
			end = s.size();
		if (end > start && strcasecmp(s.substr(start, end - start).c_str(),
				word) == 0)
			return true;
		start = end + 1;
	}
	return false;
}


static Arg
elem(pugi::xml_node e, size_t depth, size_t& budget)
{
	if (depth > kMaxDepth || budget == 0) {
		sCut = true;
		return Arg();
	}
	budget--;
	size_t d = depth + 1;
	Arg out;
	if (is(e, "mi") || is(e, "mn") || is(e, "mo") || is(e, "ms")) {
		std::u32string t = FromUTF8(trim(text_of(e)));
		if (t.empty())
			return out;
		Run r(t);
		const char* variant = attribute(e, "mathvariant");
		if (is(e, "mi") && variant != NULL && strcmp(variant, "normal") == 0
			&& t.size() == 1)
			r.style = kStylePlain;
		out.push_back(MakeRun(r));
	} else if (is(e, "mtext")) {
		std::string t = text_of(e);
		if (trim(t).empty())
			return out;
		Run r(FromUTF8(t));
		r.normal = true;
		out.push_back(MakeRun(r));
	} else if (is(e, "mfrac")) {
		const char* thickness = attribute(e, "linethickness");
		bool thin = false;
		if (thickness != NULL) {
			std::string s = trim(thickness);
			if (strcasecmp(s.c_str(), "none") == 0)
				thin = true;
			else {
				while (!s.empty() && (isalpha((unsigned char)s.back())
						|| s.back() == '%'))
					s.pop_back();
				thin = trim(s) == "0";
			}
		}
		const char* bevelled = attribute(e, "bevelled");
		int kind = kFractionBar;
		if (bevelled != NULL && strcasecmp(bevelled, "true") == 0)
			kind = kFractionSkewed;
		else if (thin)
			kind = kFractionNoBar;
		Arg num = nth(e, 0, d, budget);
		Arg den = nth(e, 1, d, budget);
		out.push_back(MakeFraction(kind, std::move(num), std::move(den)));
	} else if (is(e, "msqrt")) {
		out.push_back(MakeRadical(Arg(), true, children(e, d, budget)));
	} else if (is(e, "mroot")) {
		Arg degree = nth(e, 1, d, budget);
		Arg base = nth(e, 0, d, budget);
		out.push_back(MakeRadical(std::move(degree), false, std::move(base)));
	} else if (is(e, "msup") || is(e, "msub") || is(e, "msubsup")) {
		Arg base = nth(e, 0, d, budget);
		Arg sub;
		Arg sup;
		int kind;
		if (is(e, "msup")) {
			sup = nth(e, 1, d, budget);
			kind = kSup;
		} else if (is(e, "msub")) {
			sub = nth(e, 1, d, budget);
			kind = kSub;
		} else {
			sub = nth(e, 1, d, budget);
			sup = nth(e, 2, d, budget);
			kind = kSubSup;
		}
		char32_t c = lone_char(base);
		if (c != 0 && IsNaryChar(c)) {
			out.push_back(nary(c, kLimitSubSup, std::move(sub),
				std::move(sup)));
			return out;
		}
		out.push_back(MakeScripts(kind, std::move(base), std::move(sub),
			std::move(sup)));
	} else if (is(e, "munder") || is(e, "mover") || is(e, "munderover")) {
		Arg base = nth(e, 0, d, budget);
		Arg under;
		Arg over;
		if (is(e, "munder"))
			under = nth(e, 1, d, budget);
		else if (is(e, "mover"))
			over = nth(e, 1, d, budget);
		else {
			under = nth(e, 1, d, budget);
			over = nth(e, 2, d, budget);
		}
		char32_t c = lone_char(base);
		if (c != 0 && IsNaryChar(c)) {
			out.push_back(nary(c, kLimitUnderOver, std::move(under),
				std::move(over)));
			return out;
		}
		if (is(e, "munderover")) {
			Arg inner(1, MakeLimit(false, std::move(base), std::move(under)));
			out.push_back(MakeLimit(true, std::move(inner), std::move(over)));
			return out;
		}
		bool upper = is(e, "mover");
		char32_t mark = upper ? lone_char(over) : lone_char(under);
		if (upper && (mark == 0x203E || mark == U'¯' || mark == U'‾'))
			out.push_back(MakeBar(true, std::move(base)));
		else if (!upper && (mark == '_' || mark == 0x203E || mark == U'¯'))
			out.push_back(MakeBar(false, std::move(base)));
		else if ((mark == U'⏞' || mark == U'⏟' || mark == U'⏜'
				|| mark == U'⏝' || mark == U'⎴' || mark == U'⎵'
				|| mark == U'←' || mark == U'→' || mark == U'↔'
				|| mark == U'⇐' || mark == U'⇒' || mark == U'⇔')
			&& !word(base))
			out.push_back(MakeGroupChar(mark, upper, std::move(base)));
		else if (upper && mark != 0 && combining_accent(mark) != 0)
			out.push_back(MakeAccent(combining_accent(mark), std::move(base)));
		else {
			out.push_back(MakeLimit(upper, std::move(base),
				upper ? std::move(over) : std::move(under)));
		}
	} else if (is(e, "mmultiscripts")) {
		std::vector<pugi::xml_node> els = elements(e);
		Arg base = els.empty() ? Arg() : elem(els[0], d, budget);
		size_t pre = els.size();
		for (size_t k = 0; k < els.size(); k++) {
			if (is(els[k], "mprescripts")) {
				pre = k;
				break;
			}
		}
		auto script = [&](size_t k) {
			if (k < els.size() && !is(els[k], "none"))
				return elem(els[k], d, budget);
			return Arg();
		};
		if (pre < els.size()) {
			Arg sub = script(pre + 1);
			Arg sup = script(pre + 2);
			Node preNode = MakeScripts(kPre, std::move(base), std::move(sub),
				std::move(sup));
			if (pre > 1) {
				Arg postSub = script(1);
				Arg postSup = script(2);
				if (postSub.empty() && postSup.empty()) {
					out.push_back(std::move(preNode));
					return out;
				}
				int kind = postSup.empty() ? kSub
					: postSub.empty() ? kSup : kSubSup;
				out.push_back(MakeScripts(kind, Arg(1, std::move(preNode)),
					std::move(postSub), std::move(postSup)));
			} else
				out.push_back(std::move(preNode));
		} else {
			Arg sub = script(1);
			Arg sup = script(2);
			if (sub.empty() && sup.empty())
				return base;
			int kind = sup.empty() ? kSub : sub.empty() ? kSup : kSubSup;
			out.push_back(MakeScripts(kind, std::move(base), std::move(sub),
				std::move(sup)));
		}
	} else if (is(e, "mfenced")) {
		auto first = [&](const char* name, char32_t dflt) -> char32_t {
			const char* v = attribute(e, name);
			if (v == NULL)
				return dflt;
			std::u32string t = FromUTF8(trim(v));
			return t.empty() ? 0 : t[0];
		};
		char32_t begin = first("open", '(');
		char32_t end = first("close", ')');
		char32_t separator = first("separators", ',');
		std::vector<Arg> elems;
		for (pugi::xml_node c : elements(e))
			elems.push_back(elem(c, d, budget));
		out.push_back(MakeDelimiter(begin, end, separator, true, false,
			std::move(elems)));
	} else if (is(e, "mtable")) {
		std::vector<pugi::xml_node> rowElements;
		bool labelled = false;
		for (pugi::xml_node r : elements(e)) {
			if (is(r, "mlabeledtr"))
				labelled = true;
			// Check of round 8, N11: the same limits as Office Math
			// (EquationTree.h), so nothing is cut later without a word.
			if (is(r, "mtr") || is(r, "mlabeledtr")) {
				if (rowElements.size() < kMaxMatrixRows)
					rowElements.push_back(r);
				else
					sCut = true;
			}
		}
		std::vector<std::vector<Arg> > rows;
		for (pugi::xml_node r : rowElements) {
			std::vector<Arg> row;
			for (pugi::xml_node c : elements(r)) {
				if (!is(c, "mtd"))
					continue;
				if (row.size() < kMaxMatrixColumns)
					row.push_back(children(c, d, budget));
				else
					sCut = true;
			}
			rows.push_back(std::move(row));
		}
		if (rows.empty())
			return out;
		const char* displayStyle = attribute(e, "displaystyle");
		bool marked = (displayStyle != NULL && trim(displayStyle) == "true")
			|| labelled || has_align_mark(e, 0);
		bool oneColumn = true;
		for (const std::vector<Arg>& row : rows) {
			if (row.size() > 1)
				oneColumn = false;
		}
		if (marked && oneColumn) {
			std::vector<Arg> lines;
			for (std::vector<Arg>& row : rows)
				lines.push_back(row.empty() ? Arg() : std::move(row.back()));
			out.push_back(MakeEquationArray(std::move(lines)));
			return out;
		}
		std::vector<int> columns;
		const char* align = attribute(e, "columnalign");
		if (align != NULL) {
			std::string s(align);
			size_t start = 0;
			while (start < s.size()) {
				size_t end = s.find_first_of(" \t\r\n", start);
				if (end == std::string::npos)
					end = s.size();
				std::string a = s.substr(start, end - start);
				// Check of round 8, N17: one word a column.
				if (!a.empty() && columns.size() < kMaxMatrixColumns) {
					columns.push_back(a == "left" ? kColumnLeft
						: a == "right" ? kColumnRight : kColumnCenter);
				}
				start = end + 1;
			}
		}
		if (columns.empty() && !rowElements.empty()) {
			std::vector<int> cells;
			bool any = false;
			for (pugi::xml_node c : elements(rowElements[0])) {
				if (!is(c, "mtd"))
					continue;
				if (cells.size() >= kMaxMatrixColumns)
					break;
				const char* a = attribute(c, "columnalign");
				int jc = kColumnCenter;
				if (a != NULL && strcmp(a, "left") == 0)
					jc = kColumnLeft;
				else if (a != NULL && strcmp(a, "right") == 0)
					jc = kColumnRight;
				any |= jc != kColumnCenter;
				cells.push_back(jc);
			}
			if (any)
				columns = cells;
		}
		out.push_back(MakeMatrix(std::move(rows), std::move(columns)));
	} else if (is(e, "mpadded")) {
		auto zero = [&](const char* name) {
			const char* v = attribute(e, name);
			return v != NULL && trim(v) == "0";
		};
		bool zeroWidth = zero("width");
		bool zeroAscent = zero("height");
		bool zeroDescent = zero("depth");
		Arg ch = children(e, d, budget);
		if (zeroWidth || zeroAscent || zeroDescent) {
			if (ch.size() == 1 && ch[0].kind == kPhantom) {
				out.push_back(MakePhantom(ch[0].show, zeroWidth, zeroAscent,
					zeroDescent, ch[0].args[0]));
			} else {
				out.push_back(MakePhantom(true, zeroWidth, zeroAscent,
					zeroDescent, std::move(ch)));
			}
		} else
			return ch;
	} else if (is(e, "mphantom")) {
		out.push_back(MakePhantom(false, false, false, false,
			children(e, d, budget)));
	} else if (is(e, "menclose")) {
		const char* notation = attribute(e, "notation");
		if (notation == NULL)
			notation = "longdiv";
		auto has = [&](const char* k) { return has_word(notation, k); };
		if (has("radical")) {
			out.push_back(MakeRadical(Arg(), true, children(e, d, budget)));
			return out;
		}
		bool actuarial = has("actuarial");
		bool isBox = has("box") || has("roundedbox") || has("circle");
		bool top = has("top") || actuarial;
		bool right = has("right") || actuarial;
		bool border = isBox || top || has("bottom") || has("left") || right;
		bool strike[4] = { has("horizontalstrike"), has("verticalstrike"),
			has("updiagonalstrike") || has("cross"),
			has("downdiagonalstrike") || has("cross") };
		bool anyStrike = strike[0] || strike[1] || strike[2] || strike[3];
		if (border || anyStrike) {
			bool hide[4];
			if (isBox) {
				for (int i = 0; i < 4; i++)
					hide[i] = false;
			} else if (border) {
				hide[0] = !top;
				hide[1] = !has("bottom");
				hide[2] = !has("left");
				hide[3] = !right;
			} else {
				for (int i = 0; i < 4; i++)
					hide[i] = true;
			}
			out.push_back(MakeBorderBox(hide, strike, children(e, d, budget)));
			return out;
		}
		return children(e, d, budget);
	} else if (is(e, "semantics")) {
		// The first child is the presentation; annotations aren't content.
		std::vector<pugi::xml_node> els = elements(e);
		return els.empty() ? Arg() : elem(els[0], d, budget);
	} else if (is(e, "annotation") || is(e, "annotation-xml")
		|| is(e, "mspace") || is(e, "none") || is(e, "mprescripts")
		|| is(e, "maligngroup") || is(e, "malignmark")) {
		return out;
	} else
		return children(e, d, budget);
	return out;
}


static pugi::xml_node
find_math(pugi::xml_node root)
{
	struct Finder : pugi::xml_tree_walker {
		pugi::xml_node	found;
		virtual bool for_each(pugi::xml_node& node)
		{
			// The math:math root of an ODF formula, or any <math>; an
			// office:math wrapper isn't it.
			if (node.type() == pugi::node_element
				&& strcasecmp(local(node.name()), "math") == 0
				&& strncmp(node.name(), "office:", 7) != 0) {
				found = node;
				return false;
			}
			return true;
		}
	} finder;
	root.traverse(finder);
	return finder.found;
}


static size_t
count_elements(pugi::xml_node root)
{
	struct Counter : pugi::xml_tree_walker {
		size_t count = 0;
		virtual bool for_each(pugi::xml_node& node)
		{
			if (node.type() == pugi::node_element)
				count++;
			return count <= kMaxElements;
		}
	} counter;
	root.traverse(counter);
	return counter.count;
}


//! The <math> element alone, as raw XML.
struct MathWriter : pugi::xml_writer {
	std::string	text;

	virtual void write(const void* data, size_t size)
	{
		text.append(static_cast<const char*>(data), size);
	}
};


bool
NormalMathML(const std::string& xml, std::string& out)
{
	pugi::xml_document document;
	if (!document.load_buffer(xml.data(), xml.size(),
			pugi::parse_default | pugi::parse_ws_pcdata, pugi::encoding_auto))
		return false;
	if (count_elements(document) > kMaxElements)
		return false;
	// One element, the <math>, and nothing else but an XML declaration,
	// comments and space.
	pugi::xml_node math;
	for (pugi::xml_node n = document.first_child(); n; n = n.next_sibling()) {
		if (n.type() == pugi::node_element) {
			if (math)
				return false;
			math = n;
		} else if (n.type() == pugi::node_pcdata
			|| n.type() == pugi::node_cdata)
			return false;
	}
	if (!math || strcasecmp(local(math.name()), "math") != 0)
		return false;
	MathWriter writer;
	math.print(writer, "", pugi::format_raw, pugi::encoding_utf8);
	out.swap(writer.text);
	return true;
}


bool
ReadMathML(const std::string& xml, Equation& equation)
{
	sCut = false;
	pugi::xml_document document;
	if (!document.load_buffer(xml.data(), xml.size(),
			pugi::parse_default | pugi::parse_ws_pcdata, pugi::encoding_auto))
		return false;
	// Check of round 8, N17: a formula of more elements is not read.
	if (count_elements(document) > kMaxElements)
		return false;
	pugi::xml_node math = find_math(document);
	if (!math)
		return false;
	const char* display = attribute(math, "display");
	const char* mode = attribute(math, "mode");
	equation.display = (display != NULL && strcasecmp(display, "block") == 0)
		|| (mode != NULL && strcasecmp(mode, "display") == 0);
	// Our own copy carries the linear format exactly.
	std::u32string linear;
	for (pugi::xml_node semantics : elements(math)) {
		if (!is(semantics, "semantics"))
			continue;
		for (pugi::xml_node a : elements(semantics)) {
			const char* encoding = attribute(a, "encoding");
			if (is(a, "annotation") && encoding != NULL
				&& strcasecmp(encoding, kUnicodeMath) == 0) {
				std::u32string text = FromUTF8(trim(text_of(a)));
				// Check of round 8, N2 and N17: one that ParseLinear()
				// would cut is not used; the tree is read instead.
				if (!text.empty() && text.size() <= kMaxAnnotation)
					linear = text;
				break;
			}
		}
		break;
	}
	sCut = false;
	if (linear.empty()) {
		// Check of round 8, N2: a formula from another program is read as
		// a tree, so normal text, spaces, alignment, strikes and phantoms
		// stay; only R5's own annotation goes through the linear format.
		size_t budget = kMaxNodes;
		equation.nodes = MergeRuns(children(math, 0, budget));
	} else {
		std::u32string clean;
		for (char32_t c : linear) {
			if (c >= 0x20 && !(c >= 0x7F && c < 0xA0))
				clean += c;
		}
		equation.nodes = ParseLinear(FromUTF8(trim(ToUTF8(clean))));
	}
	if (equation.nodes.empty())
		return false;
	// Check of round 8, N3: the <math> element alone is kept, so a writer
	// that puts its own XML declaration in front makes no second one.
	MathWriter writer;
	math.print(writer, "", pugi::format_raw, pugi::encoding_utf8);
	equation.mathML.swap(writer.text);
	equation.cut = sCut;
	return true;
}


// #pragma mark - formula object size


namespace {


struct Box3 {
	float	w = 0;
	float	ascent = 0;
	float	descent = 0;

	Box3() {}
	Box3(float width, float a, float d) : w(width), ascent(a), descent(d) {}
	float h() const { return ascent + descent; }
	Box3 scaled(float k) const { return Box3(w * k, ascent * k, descent * k); }
};


}	// namespace


static const float kSmall = 0.7f;
static Box3 size_node(const Node& n, size_t depth);


static Box3
size_row(const Arg& nodes, size_t depth)
{
	Box3 box(0, 0.75f, 0.25f);
	if (depth > kMaxDepth)
		return Box3();
	for (const Node& n : nodes) {
		Box3 b = size_node(n, depth + 1);
		box.w += b.w;
		box.ascent = std::max(box.ascent, b.ascent);
		box.descent = std::max(box.descent, b.descent);
	}
	return box;
}


static Box3
size_text(const std::u32string& s)
{
	static const std::u32string kWide = U"+-−=<>≤≥±×÷→←≠≈";
	float w = 0;
	for (char32_t c : s) {
		if (kWide.find(c) != std::u32string::npos)
			w += 1.0f;
		else if (is_whitespace(c))
			w += 0.25f;
		else
			w += 0.55f;
	}
	return Box3(w, 0.75f, 0.25f);
}


static Box3
size_stack(const std::vector<Box3>& rows)
{
	float w = 0;
	float h = 0;
	for (const Box3& b : rows) {
		w = std::max(w, b.w);
		h += b.h();
	}
	if (rows.size() > 1)
		h += 0.2f * (rows.size() - 1);
	return Box3(w, h / 2 + 0.25f, h / 2 - 0.25f);
}


static Box3
size_node(const Node& n, size_t depth)
{
	auto r = [&](const Arg& a) { return size_row(a, depth); };
	switch (n.kind) {
		case kRun:
			return size_text(n.run.text);
		case kFraction:
		{
			Box3 a = r(n.args[0]);
			Box3 b = r(n.args[1]);
			return Box3(std::max(a.w, b.w) + 0.3f, a.h() + 0.35f,
				b.h() - 0.15f);
		}
		case kScripts:
		{
			Box3 b = r(n.args[0]);
			Box3 sb = r(n.args[1]).scaled(kSmall);
			Box3 sp = r(n.args[2]).scaled(kSmall);
			float ascent = n.args[2].empty() ? b.ascent
				: std::max(b.ascent, sp.h() + 0.35f);
			float descent = n.args[1].empty() ? b.descent
				: std::max(b.descent, sb.h() - 0.1f);
			return Box3(b.w + std::max(sb.w, sp.w) + 0.1f, ascent, descent);
		}
		case kRadical:
		{
			Box3 b = r(n.args[1]);
			return Box3(b.w + 0.8f + r(n.args[0]).scaled(0.5f).w,
				b.ascent + 0.2f, b.descent);
		}
		case kNary:
		{
			Box3 b = r(n.args[2]);
			Box3 sb = r(n.args[0]).scaled(kSmall);
			Box3 sp = r(n.args[1]).scaled(kSmall);
			return Box3(1.0f + std::max(sb.w, sp.w) + b.w + 0.2f,
				std::max(b.ascent, 1.0f + (n.args[1].empty() ? 0 : sp.h())),
				std::max(b.descent,
					0.4f + (n.args[0].empty() ? 0 : sb.h())));
		}
		case kDelimiter:
		{
			Box3 inner(0, 0.75f, 0.25f);
			for (const Arg& a : n.args) {
				Box3 b = r(a);
				inner.w += b.w + 0.3f;
				inner.ascent = std::max(inner.ascent, b.ascent);
				inner.descent = std::max(inner.descent, b.descent);
			}
			inner.w += 0.6f;
			return inner;
		}
		case kFunction:
		{
			Box3 a = r(n.args[0]);
			Box3 b = r(n.args[1]);
			return Box3(a.w + b.w + 0.2f, std::max(a.ascent, b.ascent),
				std::max(a.descent, b.descent));
		}
		case kLimit:
		{
			Box3 b = r(n.args[0]);
			Box3 l = r(n.args[1]).scaled(kSmall);
			float w = std::max(b.w, l.w);
			if (n.upper)
				return Box3(w, b.ascent + l.h(), b.descent);
			return Box3(w, b.ascent, b.descent + l.h());
		}
		case kAccent:
		{
			Box3 b = r(n.args[0]);
			b.ascent += 0.3f;
			return b;
		}
		case kBar:
		case kGroupChar:
		{
			Box3 b = r(n.args[0]);
			if (n.top)
				b.ascent += 0.3f;
			else
				b.descent += 0.3f;
			return b;
		}
		case kBorderBox:
		case kBox:
		{
			Box3 b = r(n.args[0]);
			return Box3(b.w + 0.4f, b.ascent + 0.2f, b.descent + 0.2f);
		}
		case kEquationArray:
		{
			std::vector<Box3> rows;
			for (const Arg& a : n.args)
				rows.push_back(r(a));
			return size_stack(rows);
		}
		case kMatrix:
		{
			std::vector<std::vector<Arg> > rows = MatrixRows(n);
			size_t columns = 0;
			for (const std::vector<Arg>& row : rows)
				columns = std::max(columns, row.size());
			float w = 0;
			for (size_t c = 0; c < columns; c++) {
				float widest = 0;
				for (const std::vector<Arg>& row : rows) {
					if (c < row.size())
						widest = std::max(widest, r(row[c]).w);
				}
				w += widest;
			}
			if (columns > 1)
				w += 0.6f * (columns - 1);
			std::vector<Box3> heights;
			for (const std::vector<Arg>& row : rows) {
				Box3 h;
				for (const Arg& cell : row) {
					Box3 b = r(cell);
					h.ascent = std::max(h.ascent, b.ascent);
					h.descent = std::max(h.descent, b.descent);
				}
				heights.push_back(h);
			}
			Box3 s = size_stack(heights);
			s.w = w;
			return s;
		}
		case kPhantom:
		{
			Box3 b = r(n.args[0]);
			if (!n.show && n.zeroWidth && n.zeroAscent && n.zeroDescent)
				return Box3();
			return Box3(n.zeroWidth ? 0 : b.w, n.zeroAscent ? 0 : b.ascent,
				n.zeroDescent ? 0 : b.descent);
		}
	}
	return Box3();
}


void
FormulaSize(const Arg& nodes, float& width, float& height)
{
	Box3 b = size_row(nodes, 0);
	float w = isfinite(b.w) ? b.w : 1;
	float h = isfinite(b.h()) ? b.h() : 1;
	width = std::min(std::max(w * 12 + 2, 4.0f), 1584.0f);
	height = std::min(std::max(h * 12 + 2, 8.0f), 1584.0f);
}


}	// namespace EquationTree
}	// namespace BDocumentKit
