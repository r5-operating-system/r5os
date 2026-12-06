/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from craft-libs crates/math/src/omml.rs, omml/read.rs and
 * omml/write.rs at 5299d8d97dc04648dff735d1bd6f60bd18f10b35 (MIT OR
 * Apache-2.0, taken as MIT).
 * SPDX-SnippetEnd
 */


// Office Math Markup (OMML, ECMA-376 Part 1, 22.1) read into and written
// from the tree. Elements are matched by their usual prefixes (`m:` for
// math, `w:` for WordprocessingML, `mc:` for markup compatibility), as the
// DOCX translator reads the rest of a document. The reader keeps the source
// XML, and the writer writes it back unchanged until the equation changes,
// so a saved file carries the equation exactly as Word wrote it.


#include "private/EquationTree.h"
#include "private/EquationSymbolFonts.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pugixml.hpp"


namespace BDocumentKit {
namespace EquationTree {


static const size_t kMaxElements = 250000;

// Check of round 8, N11: set when the source held more than is kept.
static thread_local bool sCut = false;


// #pragma mark - reading


namespace {


struct string_writer : pugi::xml_writer {
	std::string	text;

	virtual void write(const void* data, size_t size)
	{
		text.append((const char*)data, size);
	}
};


}	// namespace


static bool
on_value(const char* value)
{
	std::string v(value);
	while (!v.empty() && isspace((unsigned char)v.back()))
		v.pop_back();
	while (!v.empty() && isspace((unsigned char)v[0]))
		v.erase(0, 1);
	return !(v == "0" || v == "false" || v == "off" || v == "False"
		|| v == "FALSE");
}


// OMML on/off property: absent `m:val` = on.
static bool
on(pugi::xml_node e)
{
	pugi::xml_attribute value = e.attribute("m:val");
	if (!value)
		value = e.attribute("val");
	return !value || on_value(value.value());
}


// WordprocessingML on/off property (`w:b`, `w:i`).
static bool
on_off(pugi::xml_node e)
{
	pugi::xml_attribute value = e.attribute("w:val");
	if (!value)
		value = e.attribute("val");
	return !value || on_value(value.value());
}


static bool
prop(pugi::xml_node pr, const char* name, bool defaultValue)
{
	if (!pr)
		return defaultValue;
	pugi::xml_node child = pr.child(name);
	return child ? on(child) : defaultValue;
}


static const char*
val(pugi::xml_node pr, const char* name)
{
	if (!pr)
		return NULL;
	pugi::xml_node child = pr.child(name);
	if (!child)
		return NULL;
	pugi::xml_attribute value = child.attribute("m:val");
	if (!value)
		value = child.attribute("val");
	return value ? value.value() : NULL;
}


static bool
val_is(pugi::xml_node pr, const char* name, const char* value)
{
	const char* v = val(pr, name);
	return v != NULL && strcmp(v, value) == 0;
}


// A character property (`m:chr`, `m:begChr`...): `present` false when
// absent; 0 when empty.
static char32_t
chr(pugi::xml_node pr, const char* name, bool& present)
{
	present = false;
	if (!pr)
		return 0;
	pugi::xml_node child = pr.child(name);
	if (!child)
		return 0;
	present = true;
	pugi::xml_attribute value = child.attribute("m:val");
	if (!value)
		value = child.attribute("val");
	if (!value)
		return 0;
	std::u32string text = FromUTF8(value.value());
	return text.empty() ? 0 : text[0];
}


static char32_t
chr_or(pugi::xml_node pr, const char* name, char32_t absent,
	char32_t empty)
{
	bool present;
	char32_t c = chr(pr, name, present);
	if (!present)
		return absent;
	return c == 0 ? empty : c;
}


static void node(pugi::xml_node k, size_t depth, Arg& out);


static Arg
arg(pugi::xml_node e, size_t depth)
{
	Arg out;
	if (depth > kMaxDepth) {
		sCut = true;
		return out;
	}
	for (pugi::xml_node k = e.first_child(); k; k = k.next_sibling()) {
		if (k.type() == pugi::node_element)
			node(k, depth, out);
	}
	return out;
}


static Arg
sub_arg(pugi::xml_node e, const char* name, size_t depth)
{
	pugi::xml_node child = e.child(name);
	return child ? arg(child, depth + 1) : Arg();
}


static std::string
run_font(pugi::xml_node r)
{
	pugi::xml_node fonts = r.child("w:rPr").child("w:rFonts");
	const char* font = fonts.attribute("w:ascii").value();
	if (font[0] == '\0')
		font = fonts.attribute("w:hAnsi").value();
	return font;
}


// `m:t` (and `w:t`) text of a run, with symbol characters (`w:sym`) and
// special hyphens. Text in a symbol font becomes its Unicode equivalent.
static std::u32string
run_text(pugi::xml_node r)
{
	std::string font = run_font(r);
	std::u32string s;
	for (pugi::xml_node c = r.first_child(); c; c = c.next_sibling()) {
		if (c.type() != pugi::node_element)
			continue;
		const char* name = c.name();
		if (strcmp(name, "m:t") == 0 || strcmp(name, "w:t") == 0)
			s += MapSymbolFontText(font, FromUTF8(c.child_value()));
		else if (strcmp(name, "w:tab") == 0)
			s += U'\t';
		else if (strcmp(name, "w:noBreakHyphen") == 0)
			s += U'‑';
		else if (strcmp(name, "w:sym") == 0) {
			const char* hex = c.attribute("w:char").value();
			char* end;
			unsigned long code = strtoul(hex, &end, 16);
			// Check of round 8, N23: no surrogate halves and no
			// non-characters U+FFFE and U+FFFF; XML cannot hold them.
			if (end == hex || code < 0x20 || code > 0x10FFFF
				|| (code >= 0xD800 && code <= 0xDFFF) || code == 0xFFFE
				|| code == 0xFFFF)
				continue;
			std::string f = c.attribute("w:font").value();
			if (f.empty())
				f = font;
			char32_t mapped = SymbolFontChar(f, (char32_t)code);
			s += mapped != 0 ? mapped : (char32_t)code;
		}
	}
	return s;
}


static bool
parse_color(const char* value, uint32_t& color)
{
	if (value == NULL || strlen(value) != 6)
		return false;
	char* end;
	unsigned long c = strtoul(value, &end, 16);
	if (*end != '\0')
		return false;
	color = (uint32_t)c;
	return true;
}


// The run formatting a math run takes from `w:rPr`: size, colour,
// normal-text font and weight.
static void
wrpr(pugi::xml_node pr, Run& out)
{
	if (!pr)
		return;
	pugi::xml_node size = pr.child("w:sz");
	if (size) {
		const char* v = size.attribute("w:val").value();
		char* end;
		float halfPoints = strtof(v, &end);
		float pt = halfPoints / 2;
		if (end != v && isfinite(pt) && pt >= 1 && pt <= 1638)
			out.size = pt;
	}
	uint32_t color;
	if (parse_color(pr.child("w:color").attribute("w:val").value(), color)) {
		out.hasColor = true;
		out.color = color;
	}
	if (out.normal) {
		// Symbol-font text was mapped to Unicode: it takes the text font.
		pugi::xml_node fonts = pr.child("w:rFonts");
		std::string font = fonts.attribute("w:ascii").value();
		if (font.empty())
			font = fonts.attribute("w:hAnsi").value();
		if (!font.empty() && !IsSymbolFont(font))
			out.font = font;
		bool bold = pr.child("w:b") && on_off(pr.child("w:b"));
		bool italic = pr.child("w:i") && on_off(pr.child("w:i"));
		if (bold && italic)
			out.style = kStyleBoldItalic;
		else if (bold)
			out.style = kStyleBold;
		else if (italic)
			out.style = kStyleItalic;
	}
}


static bool
read_run(pugi::xml_node r, Run& out)
{
	out.text = run_text(r);
	if (out.text.empty())
		return false;
	pugi::xml_node pr = r.child("m:rPr");
	if (pr) {
		const char* sty = val(pr, "m:sty");
		if (sty != NULL) {
			if (strcmp(sty, "p") == 0)
				out.style = kStylePlain;
			else if (strcmp(sty, "b") == 0)
				out.style = kStyleBold;
			else if (strcmp(sty, "i") == 0)
				out.style = kStyleItalic;
			else if (strcmp(sty, "bi") == 0)
				out.style = kStyleBoldItalic;
		}
		const char* scr = val(pr, "m:scr");
		if (scr != NULL) {
			if (strcmp(scr, "script") == 0)
				out.script = kScriptScript;
			else if (strcmp(scr, "fraktur") == 0)
				out.script = kScriptFraktur;
			else if (strcmp(scr, "double-struck") == 0)
				out.script = kScriptDoubleStruck;
			else if (strcmp(scr, "sans-serif") == 0)
				out.script = kScriptSansSerif;
			else if (strcmp(scr, "monospace") == 0)
				out.script = kScriptMonospace;
		}
		out.normal = pr.child("m:nor") && on(pr.child("m:nor"));
		out.literal = pr.child("m:lit") && on(pr.child("m:lit"));
		pugi::xml_node brk = pr.child("m:brk");
		if (brk) {
			int aln = atoi(brk.attribute("m:alnAt").value());
			out.lineBreak = aln < 0 ? 0 : (aln > 255 ? 255 : aln);
		}
	}
	wrpr(r.child("w:rPr"), out);
	return true;
}


static void
node(pugi::xml_node k, size_t depth, Arg& out)
{
	// Check of round 8, N16: every way in stops at kMaxDepth, w:sdt too.
	if (depth > kMaxDepth) {
		sCut = true;
		return;
	}
	size_t d = depth + 1;
	const char* name = k.name();
	if (strcmp(name, "m:r") == 0) {
		Run run;
		if (read_run(k, run))
			out.push_back(MakeRun(run));
	} else if (strcmp(name, "w:r") == 0) {
		// Word puts ordinary runs in math zones for normal text.
		Run run(run_text(k));
		if (!run.text.empty()) {
			run.normal = true;
			run.style = kStylePlain;
			wrpr(k.child("w:rPr"), run);
			out.push_back(MakeRun(run));
		}
	} else if (strcmp(name, "m:f") == 0) {
		pugi::xml_node pr = k.child("m:fPr");
		int kind = kFractionBar;
		if (val_is(pr, "m:type", "skw"))
			kind = kFractionSkewed;
		else if (val_is(pr, "m:type", "lin"))
			kind = kFractionLinear;
		else if (val_is(pr, "m:type", "noBar"))
			kind = kFractionNoBar;
		out.push_back(MakeFraction(kind, sub_arg(k, "m:num", d),
			sub_arg(k, "m:den", d)));
	} else if (strcmp(name, "m:sSup") == 0) {
		out.push_back(MakeScripts(kSup, sub_arg(k, "m:e", d), Arg(),
			sub_arg(k, "m:sup", d)));
	} else if (strcmp(name, "m:sSub") == 0) {
		out.push_back(MakeScripts(kSub, sub_arg(k, "m:e", d),
			sub_arg(k, "m:sub", d), Arg()));
	} else if (strcmp(name, "m:sSubSup") == 0) {
		out.push_back(MakeScripts(kSubSup, sub_arg(k, "m:e", d),
			sub_arg(k, "m:sub", d), sub_arg(k, "m:sup", d)));
	} else if (strcmp(name, "m:sPre") == 0) {
		out.push_back(MakeScripts(kPre, sub_arg(k, "m:e", d),
			sub_arg(k, "m:sub", d), sub_arg(k, "m:sup", d)));
	} else if (strcmp(name, "m:rad") == 0) {
		pugi::xml_node pr = k.child("m:radPr");
		out.push_back(MakeRadical(sub_arg(k, "m:deg", d),
			prop(pr, "m:degHide", false), sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:nary") == 0) {
		pugi::xml_node pr = k.child("m:naryPr");
		char32_t c = chr_or(pr, "m:chr", U'∫', U'∫');
		int limitPlace = kLimitDefault;
		if (val_is(pr, "m:limLoc", "undOvr"))
			limitPlace = kLimitUnderOver;
		else if (val_is(pr, "m:limLoc", "subSup"))
			limitPlace = kLimitSubSup;
		out.push_back(MakeNary(c, limitPlace, prop(pr, "m:grow", false),
			prop(pr, "m:subHide", false), prop(pr, "m:supHide", false),
			sub_arg(k, "m:sub", d), sub_arg(k, "m:sup", d),
			sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:d") == 0) {
		pugi::xml_node pr = k.child("m:dPr");
		char32_t begin = chr_or(pr, "m:begChr", '(', 0);
		char32_t end = chr_or(pr, "m:endChr", ')', 0);
		char32_t separator = chr_or(pr, "m:sepChr", '|', 0);
		std::vector<Arg> elems;
		for (pugi::xml_node e = k.child("m:e"); e; e = e.next_sibling("m:e"))
			elems.push_back(arg(e, d));
		if (elems.empty())
			elems.push_back(Arg());
		out.push_back(MakeDelimiter(begin, end, separator,
			prop(pr, "m:grow", true), val_is(pr, "m:shp", "match"),
			std::move(elems)));
	} else if (strcmp(name, "m:func") == 0) {
		out.push_back(MakeFunction(sub_arg(k, "m:fName", d),
			sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:limLow") == 0) {
		out.push_back(MakeLimit(false, sub_arg(k, "m:e", d),
			sub_arg(k, "m:lim", d)));
	} else if (strcmp(name, "m:limUpp") == 0) {
		out.push_back(MakeLimit(true, sub_arg(k, "m:e", d),
			sub_arg(k, "m:lim", d)));
	} else if (strcmp(name, "m:acc") == 0) {
		char32_t c = chr_or(k.child("m:accPr"), "m:chr", 0x302, 0x302);
		out.push_back(MakeAccent(c, sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:bar") == 0) {
		out.push_back(MakeBar(val_is(k.child("m:barPr"), "m:pos", "top"),
			sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:borderBox") == 0) {
		pugi::xml_node pr = k.child("m:borderBoxPr");
		bool hide[4] = { prop(pr, "m:hideTop", false),
			prop(pr, "m:hideBot", false), prop(pr, "m:hideLeft", false),
			prop(pr, "m:hideRight", false) };
		bool strike[4] = { prop(pr, "m:strikeH", false),
			prop(pr, "m:strikeV", false), prop(pr, "m:strikeBLTR", false),
			prop(pr, "m:strikeTLBR", false) };
		out.push_back(MakeBorderBox(hide, strike, sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:box") == 0) {
		out.push_back(MakeBox(sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:groupChr") == 0) {
		pugi::xml_node pr = k.child("m:groupChrPr");
		char32_t c = chr_or(pr, "m:chr", 0x23DF, 0x23DF);
		out.push_back(MakeGroupChar(c, val_is(pr, "m:pos", "top"),
			sub_arg(k, "m:e", d)));
	} else if (strcmp(name, "m:eqArr") == 0) {
		std::vector<Arg> rows;
		for (pugi::xml_node e = k.child("m:e"); e; e = e.next_sibling("m:e"))
			rows.push_back(arg(e, d));
		out.push_back(MakeEquationArray(std::move(rows)));
	} else if (strcmp(name, "m:m") == 0) {
		std::vector<int> columns;
		pugi::xml_node mcs = k.child("m:mPr").child("m:mcs");
		for (pugi::xml_node mc = mcs.child("m:mc"); mc;
				mc = mc.next_sibling("m:mc")) {
			pugi::xml_node pr = mc.child("m:mcPr");
			int jc = kColumnCenter;
			if (val_is(pr, "m:mcJc", "left"))
				jc = kColumnLeft;
			else if (val_is(pr, "m:mcJc", "right"))
				jc = kColumnRight;
			const char* countText = val(pr, "m:count");
			long count = countText != NULL ? atol(countText) : 1;
			if (count < 1)
				count = 1;
			if (count > (long)kMaxMatrixColumns)
				count = kMaxMatrixColumns;
			for (long i = 0; i < count
					&& columns.size() < kMaxMatrixColumns; i++)
				columns.push_back(jc);
		}
		std::vector<std::vector<Arg> > rows;
		for (pugi::xml_node mr = k.child("m:mr"); mr;
				mr = mr.next_sibling("m:mr")) {
			// Check of round 8, N11: what is left out is told.
			if (rows.size() >= kMaxMatrixRows) {
				sCut = true;
				break;
			}
			std::vector<Arg> row;
			for (pugi::xml_node e = mr.child("m:e"); e;
					e = e.next_sibling("m:e")) {
				if (row.size() >= kMaxMatrixColumns) {
					sCut = true;
					break;
				}
				row.push_back(arg(e, d));
			}
			rows.push_back(std::move(row));
		}
		out.push_back(MakeMatrix(std::move(rows), std::move(columns)));
	} else if (strcmp(name, "m:phant") == 0) {
		pugi::xml_node pr = k.child("m:phantPr");
		out.push_back(MakePhantom(prop(pr, "m:show", true),
			prop(pr, "m:zeroWid", false), prop(pr, "m:zeroAsc", false),
			prop(pr, "m:zeroDesc", false), sub_arg(k, "m:e", d)));
	} else if ((strcmp(name, "w:ins") == 0 || strcmp(name, "w:moveTo") == 0
			|| strcmp(name, "w:smartTag") == 0
			|| strcmp(name, "w:customXml") == 0
			|| strcmp(name, "w:hyperlink") == 0
			|| strcmp(name, "w:fldSimple") == 0
			|| strcmp(name, "w:dir") == 0 || strcmp(name, "w:bdo") == 0
			|| strcmp(name, "m:oMath") == 0) && depth <= kMaxDepth) {
		// Tracked insertions show; deletions don't. Hyperlinks, simple
		// fields and direction wrappers keep their runs.
		for (pugi::xml_node c = k.first_child(); c; c = c.next_sibling()) {
			if (c.type() == pugi::node_element)
				node(c, d, out);
		}
	} else if (strcmp(name, "mc:AlternateContent") == 0
		&& depth <= kMaxDepth) {
		// Markup compatibility: the math choice, else the fallback.
		pugi::xml_node c = k.child("mc:Choice");
		if (!c)
			c = k.child("mc:Fallback");
		for (pugi::xml_node e = c.first_child(); e; e = e.next_sibling()) {
			if (e.type() == pugi::node_element)
				node(e, d, out);
		}
	} else if (strcmp(name, "w:sdt") == 0) {
		pugi::xml_node c = k.child("w:sdtContent");
		for (pugi::xml_node e = c.first_child(); e; e = e.next_sibling()) {
			if (e.type() == pugi::node_element)
				node(e, d, out);
		}
	}
}


static size_t
count_elements(pugi::xml_node root)
{
	struct Counter : pugi::xml_tree_walker {
		size_t count = 0;
		virtual bool for_each(pugi::xml_node& node)
		{
			count++;
			return count <= kMaxElements;
		}
	} counter;
	root.traverse(counter);
	return counter.count;
}


static pugi::xml_node
find_element(pugi::xml_node root, const char* name)
{
	if (strcmp(root.name(), name) == 0)
		return root;
	struct Finder : pugi::xml_tree_walker {
		const char*		name;
		pugi::xml_node	found;
		virtual bool for_each(pugi::xml_node& node)
		{
			if (node.type() == pugi::node_element
				&& strcmp(node.name(), name) == 0) {
				found = node;
				return false;
			}
			return true;
		}
	} finder;
	finder.name = name;
	root.traverse(finder);
	return finder.found;
}


bool
ReadOfficeMath(const std::string& xml, Equation& equation)
{
	pugi::xml_document document;
	if (!document.load_buffer(xml.data(), xml.size(),
			pugi::parse_default | pugi::parse_ws_pcdata_single,
			pugi::encoding_utf8))
		return false;
	if (count_elements(document) > kMaxElements)
		return false;
	sCut = false;
	pugi::xml_node para = find_element(document, "m:oMathPara");
	pugi::xml_node math;
	equation.display = false;
	equation.justify.clear();
	if (para) {
		math = para.child("m:oMath");
		equation.display = true;
		const char* jc = para.child("m:oMathParaPr").child("m:jc")
			.attribute("m:val").value();
		equation.justify = jc;
	} else
		math = find_element(document, "m:oMath");
	if (!math)
		return false;
	equation.nodes = MergeRuns(arg(math, 0));
	string_writer writer;
	math.print(writer, "", pugi::format_raw, pugi::encoding_utf8);
	equation.officeMath = writer.text;
	equation.cut = sCut;
	return true;
}


// #pragma mark - writing


namespace {


struct W {
	std::string	s;

	static bool xml_char_ok(char32_t c)
	{
		return c == '\t' || c == '\n' || c == '\r'
			|| (c >= 0x20 && c <= 0xD7FF) || (c >= 0xE000 && c <= 0xFFFD)
			|| (c >= 0x10000 && c <= 0x10FFFF);
	}

	static std::string esc(const std::u32string& text)
	{
		std::string o;
		for (char32_t c : text) {
			switch (c) {
				case '&': o += "&amp;"; break;
				case '<': o += "&lt;"; break;
				case '>': o += "&gt;"; break;
				case '"': o += "&quot;"; break;
				case '\'': o += "&apos;"; break;
				case '\t': o += "&#9;"; break;
				case '\n': o += "&#10;"; break;
				case '\r': o += "&#13;"; break;
				default:
					if (xml_char_ok(c))
						o += ToUTF8(c);
			}
		}
		return o;
	}

	static std::string esc(const std::string& text)
	{
		return esc(FromUTF8(text));
	}

	void attrs(const char* const* pairs, size_t count)
	{
		for (size_t i = 0; i + 1 < count * 2; i += 2) {
			s += ' ';
			s += pairs[i];
			s += "=\"";
			s += esc(std::string(pairs[i + 1]));
			s += '"';
		}
	}

	void open(const char* name)
	{
		s += '<';
		s += name;
		s += '>';
	}

	void empty(const char* name)
	{
		s += '<';
		s += name;
		s += "/>";
	}

	void empty(const char* name, const char* attribute, const char* value)
	{
		s += '<';
		s += name;
		const char* pairs[2] = { attribute, value };
		attrs(pairs, 1);
		s += "/>";
	}

	void empty2(const char* name, const char* a1, const char* v1,
		const char* a2, const char* v2)
	{
		s += '<';
		s += name;
		const char* pairs[4] = { a1, v1, a2, v2 };
		attrs(pairs, 2);
		s += "/>";
	}

	void close(const char* name)
	{
		s += "</";
		s += name;
		s += '>';
	}

	void val(const char* name, const char* v)
	{
		empty(name, "m:val", v);
	}
};


}	// namespace


static void arg_inner(W& w, const Arg& a, size_t depth);


static void
arg(W& w, const char* name, const Arg& a, size_t depth)
{
	if (a.empty()) {
		w.empty(name);
		return;
	}
	w.open(name);
	arg_inner(w, a, depth + 1);
	w.close(name);
}


static void
ctrl(W& w)
{
	w.open("m:ctrlPr");
	w.open("w:rPr");
	w.empty2("w:rFonts", "w:ascii", "Cambria Math", "w:hAnsi",
		"Cambria Math");
	w.empty("w:i");
	w.close("w:rPr");
	w.close("m:ctrlPr");
}


static void
char_prop(W& w, const char* name, char32_t c)
{
	std::string s = c != 0 ? ToUTF8(c) : std::string();
	w.val(name, s.c_str());
}


static void
write_run(W& w, const Run& r)
{
	w.open("m:r");
	const char* sty = NULL;
	if (!r.normal) {
		// CT_RPR holds m:nor or m:scr/m:sty, not both; a normal-text run's
		// bold and italic go in the host's run properties.
		switch (r.style) {
			case kStylePlain: sty = "p"; break;
			case kStyleBold: sty = "b"; break;
			case kStyleItalic: sty = "i"; break;
			case kStyleBoldItalic: sty = "bi"; break;
		}
	}
	const char* scr = NULL;
	if (!r.normal) {
		switch (r.script) {
			case kScriptScript: scr = "script"; break;
			case kScriptFraktur: scr = "fraktur"; break;
			case kScriptDoubleStruck: scr = "double-struck"; break;
			case kScriptSansSerif: scr = "sans-serif"; break;
			case kScriptMonospace: scr = "monospace"; break;
		}
	}
	if (sty != NULL || scr != NULL || r.normal || r.literal
		|| r.lineBreak >= 0) {
		w.open("m:rPr");
		if (r.literal)
			w.empty("m:lit");
		if (r.normal)
			w.empty("m:nor");
		if (scr != NULL)
			w.val("m:scr", scr);
		if (sty != NULL)
			w.val("m:sty", sty);
		if (r.lineBreak == 0)
			w.empty("m:brk");
		else if (r.lineBreak > 0) {
			char number[16];
			snprintf(number, sizeof(number), "%d", r.lineBreak);
			w.empty("m:brk", "m:alnAt", number);
		}
		w.close("m:rPr");
	}
	std::string font = r.normal && !r.font.empty() ? r.font : "Cambria Math";
	bool bold = r.normal
		&& (r.style == kStyleBold || r.style == kStyleBoldItalic);
	bool italic = r.normal
		&& (r.style == kStyleItalic || r.style == kStyleBoldItalic);
	w.open("w:rPr");
	w.empty2("w:rFonts", "w:ascii", font.c_str(), "w:hAnsi", font.c_str());
	if (bold)
		w.empty("w:b");
	if (italic)
		w.empty("w:i");
	if (r.hasColor) {
		char hex[8];
		snprintf(hex, sizeof(hex), "%06X", (unsigned)(r.color & 0xFFFFFF));
		w.empty("w:color", "w:val", hex);
	}
	if (r.size > 0) {
		long halfPoints = lroundf(r.size * 2);
		if (halfPoints < 2)
			halfPoints = 2;
		if (halfPoints > 3276)
			halfPoints = 3276;
		char number[16];
		snprintf(number, sizeof(number), "%ld", halfPoints);
		w.empty("w:sz", "w:val", number);
		w.empty("w:szCs", "w:val", number);
	}
	w.close("w:rPr");
	w.s += "<m:t xml:space=\"preserve\">";
	w.s += W::esc(r.text);
	w.s += "</m:t>";
	w.close("m:r");
}


static void
write_matrix(W& w, const Node& n, size_t depth)
{
	std::vector<std::vector<Arg> > rows = MatrixRows(n);
	if (rows.size() > kMaxMatrixRows)
		rows.resize(kMaxMatrixRows);
	// Every row is padded to the widest one.
	size_t columns = 0;
	for (const std::vector<Arg>& row : rows) {
		if (row.size() > columns)
			columns = row.size();
	}
	if (columns < 1)
		columns = 1;
	if (columns > kMaxMatrixColumns)
		columns = kMaxMatrixColumns;
	w.open("m:m");
	w.open("m:mPr");
	w.open("m:mcs");
	for (size_t c = 0; c < columns; c++) {
		int jc = c < n.columnJustify.size() ? n.columnJustify[c]
			: kColumnCenter;
		w.open("m:mc");
		w.open("m:mcPr");
		w.val("m:count", "1");
		w.val("m:mcJc", jc == kColumnLeft ? "left"
			: jc == kColumnRight ? "right" : "center");
		w.close("m:mcPr");
		w.close("m:mc");
	}
	w.close("m:mcs");
	ctrl(w);
	w.close("m:mPr");
	static const Arg kEmpty;
	for (const std::vector<Arg>& row : rows) {
		w.open("m:mr");
		for (size_t c = 0; c < columns; c++)
			arg(w, "m:e", c < row.size() ? row[c] : kEmpty, depth);
		w.close("m:mr");
	}
	w.close("m:m");
}


static void
write_node(W& w, const Node& n, size_t depth)
{
	switch (n.kind) {
		case kRun:
			write_run(w, n.run);
			break;
		case kFraction:
			w.open("m:f");
			w.open("m:fPr");
			if (n.fraction == kFractionSkewed)
				w.val("m:type", "skw");
			else if (n.fraction == kFractionLinear)
				w.val("m:type", "lin");
			else if (n.fraction == kFractionNoBar)
				w.val("m:type", "noBar");
			ctrl(w);
			w.close("m:fPr");
			arg(w, "m:num", n.args[0], depth);
			arg(w, "m:den", n.args[1], depth);
			w.close("m:f");
			break;
		case kScripts:
		{
			const char* element = "m:sSup";
			const char* properties = "m:sSupPr";
			if (n.scripts == kSub) {
				element = "m:sSub";
				properties = "m:sSubPr";
			} else if (n.scripts == kSubSup) {
				element = "m:sSubSup";
				properties = "m:sSubSupPr";
			} else if (n.scripts == kPre) {
				element = "m:sPre";
				properties = "m:sPrePr";
			}
			w.open(element);
			w.open(properties);
			ctrl(w);
			w.close(properties);
			if (n.scripts == kPre) {
				arg(w, "m:sub", n.args[1], depth);
				arg(w, "m:sup", n.args[2], depth);
				arg(w, "m:e", n.args[0], depth);
			} else {
				arg(w, "m:e", n.args[0], depth);
				if (n.scripts == kSub || n.scripts == kSubSup)
					arg(w, "m:sub", n.args[1], depth);
				if (n.scripts == kSup || n.scripts == kSubSup)
					arg(w, "m:sup", n.args[2], depth);
			}
			w.close(element);
			break;
		}
		case kRadical:
			w.open("m:rad");
			w.open("m:radPr");
			if (n.degreeHidden)
				w.val("m:degHide", "1");
			ctrl(w);
			w.close("m:radPr");
			arg(w, "m:deg", n.args[0], depth);
			arg(w, "m:e", n.args[1], depth);
			w.close("m:rad");
			break;
		case kNary:
			w.open("m:nary");
			w.open("m:naryPr");
			if (n.character != U'∫')
				char_prop(w, "m:chr", n.character);
			if (n.limitPlace == kLimitUnderOver)
				w.val("m:limLoc", "undOvr");
			else if (n.limitPlace == kLimitSubSup)
				w.val("m:limLoc", "subSup");
			if (n.grow)
				w.val("m:grow", "1");
			if (n.subHidden)
				w.val("m:subHide", "1");
			if (n.supHidden)
				w.val("m:supHide", "1");
			ctrl(w);
			w.close("m:naryPr");
			arg(w, "m:sub", n.args[0], depth);
			arg(w, "m:sup", n.args[1], depth);
			arg(w, "m:e", n.args[2], depth);
			w.close("m:nary");
			break;
		case kDelimiter:
			w.open("m:d");
			w.open("m:dPr");
			if (n.begin != '(')
				char_prop(w, "m:begChr", n.begin);
			if (n.separator != '|')
				char_prop(w, "m:sepChr", n.separator);
			if (n.end != ')')
				char_prop(w, "m:endChr", n.end);
			if (!n.grow)
				w.val("m:grow", "0");
			if (n.shapeMatch)
				w.val("m:shp", "match");
			ctrl(w);
			w.close("m:dPr");
			for (const Arg& e : n.args)
				arg(w, "m:e", e, depth);
			w.close("m:d");
			break;
		case kFunction:
			w.open("m:func");
			w.open("m:funcPr");
			ctrl(w);
			w.close("m:funcPr");
			arg(w, "m:fName", n.args[0], depth);
			arg(w, "m:e", n.args[1], depth);
			w.close("m:func");
			break;
		case kLimit:
		{
			const char* element = n.upper ? "m:limUpp" : "m:limLow";
			const char* properties = n.upper ? "m:limUppPr" : "m:limLowPr";
			w.open(element);
			w.open(properties);
			ctrl(w);
			w.close(properties);
			arg(w, "m:e", n.args[0], depth);
			arg(w, "m:lim", n.args[1], depth);
			w.close(element);
			break;
		}
		case kAccent:
			w.open("m:acc");
			w.open("m:accPr");
			char_prop(w, "m:chr", n.character);
			ctrl(w);
			w.close("m:accPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:acc");
			break;
		case kBar:
			w.open("m:bar");
			w.open("m:barPr");
			w.val("m:pos", n.top ? "top" : "bot");
			ctrl(w);
			w.close("m:barPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:bar");
			break;
		case kBorderBox:
		{
			static const char* const kHide[] = { "m:hideTop", "m:hideBot",
				"m:hideLeft", "m:hideRight" };
			static const char* const kStrike[] = { "m:strikeH", "m:strikeV",
				"m:strikeBLTR", "m:strikeTLBR" };
			w.open("m:borderBox");
			w.open("m:borderBoxPr");
			for (int i = 0; i < 4; i++) {
				if (n.hide[i])
					w.val(kHide[i], "1");
			}
			for (int i = 0; i < 4; i++) {
				if (n.strike[i])
					w.val(kStrike[i], "1");
			}
			ctrl(w);
			w.close("m:borderBoxPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:borderBox");
			break;
		}
		case kBox:
			w.open("m:box");
			w.open("m:boxPr");
			ctrl(w);
			w.close("m:boxPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:box");
			break;
		case kGroupChar:
			w.open("m:groupChr");
			w.open("m:groupChrPr");
			char_prop(w, "m:chr", n.character);
			w.val("m:pos", n.top ? "top" : "bot");
			w.val("m:vertJc", n.top ? "bot" : "top");
			ctrl(w);
			w.close("m:groupChrPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:groupChr");
			break;
		case kEquationArray:
		{
			w.open("m:eqArr");
			w.open("m:eqArrPr");
			// Numbered rows stretch across the line.
			bool numbered = false;
			for (const Arg& row : n.args) {
				if (HasNumberMark(row))
					numbered = true;
			}
			if (numbered)
				w.val("m:maxDist", "1");
			ctrl(w);
			w.close("m:eqArrPr");
			for (const Arg& row : n.args)
				arg(w, "m:e", row, depth);
			w.close("m:eqArr");
			break;
		}
		case kMatrix:
			write_matrix(w, n, depth);
			break;
		case kPhantom:
			w.open("m:phant");
			w.open("m:phantPr");
			w.val("m:show", n.show ? "1" : "0");
			if (n.zeroWidth)
				w.val("m:zeroWid", "1");
			if (n.zeroAscent)
				w.val("m:zeroAsc", "1");
			if (n.zeroDescent)
				w.val("m:zeroDesc", "1");
			ctrl(w);
			w.close("m:phantPr");
			arg(w, "m:e", n.args[0], depth);
			w.close("m:phant");
			break;
	}
}


static void
arg_inner(W& w, const Arg& a, size_t depth)
{
	if (depth > kMaxDepth)
		return;
	for (const Node& n : a)
		write_node(w, n, depth);
}


// Whether kept OMML can be written back as it is: exactly one well-formed
// m:oMath, nothing around it.
static bool
is_well_formed(const std::string& xml)
{
	if (xml.compare(0, 8, "<m:oMath") != 0 || xml.size() < 9)
		return false;
	char next = xml[8];
	if (next != '>' && next != ' ' && next != '\t' && next != '\r'
		&& next != '\n')
		return false;
	pugi::xml_document document;
	if (!document.load_buffer(xml.data(), xml.size(), pugi::parse_default,
			pugi::encoding_utf8))
		return false;
	if (count_elements(document) > kMaxElements)
		return false;
	// Check of round 8, N1: the markup is copied into word/document.xml,
	// which declares m, w and r only, and has its own relationships. A
	// name with another prefix (mc, w14, ...) or a relationship (r:id) is
	// not copied; the tree is written instead.
	struct Prefixes : pugi::xml_tree_walker {
		bool	ok = true;

		static bool Allowed(const char* name, bool attribute)
		{
			const char* colon = strchr(name, ':');
			if (colon == NULL)
				return false;
			size_t length = colon - name;
			if ((length == 1 && (name[0] == 'm' || name[0] == 'w'))
				|| (attribute && length == 3 && strncmp(name, "xml", 3) == 0))
				return true;
			return false;
		}

		virtual bool for_each(pugi::xml_node& node)
		{
			if (node.type() != pugi::node_element)
				return true;
			if (!Allowed(node.name(), false)) {
				ok = false;
				return false;
			}
			for (pugi::xml_attribute a = node.first_attribute(); a;
					a = a.next_attribute()) {
				if (!Allowed(a.name(), true)) {
					ok = false;
					return false;
				}
			}
			return true;
		}
	} prefixes;
	document.traverse(prefixes);
	if (!prefixes.ok)
		return false;
	int elements = 0;
	for (pugi::xml_node n = document.first_child(); n; n = n.next_sibling()) {
		if (n.type() == pugi::node_element)
			elements++;
		else if (n.type() == pugi::node_pcdata)
			return false;
	}
	return elements == 1
		&& strcmp(document.first_element_by_path("m:oMath").name(),
			"m:oMath") == 0;
}


std::string
WriteOfficeMath(const Equation& equation)
{
	W w;
	if (equation.display) {
		w.open("m:oMathPara");
		const std::string& jc = equation.justify;
		// Check of round 8, N10: centerGroup, which the reader keeps, is
		// written back too.
		if (jc == "center" || jc == "left" || jc == "right"
			|| jc == "centerGroup") {
			w.open("m:oMathParaPr");
			w.val("m:jc", jc.c_str());
			w.close("m:oMathParaPr");
		}
	}
	if (!equation.officeMath.empty() && is_well_formed(equation.officeMath))
		w.s += equation.officeMath;
	else {
		w.open("m:oMath");
		arg_inner(w, equation.nodes, 0);
		w.close("m:oMath");
	}
	if (equation.display)
		w.close("m:oMathPara");
	return w.s;
}


}	// namespace EquationTree
}	// namespace BDocumentKit
