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
#ifndef _R5_EQUATION_TREE_H
#define _R5_EQUATION_TREE_H


// The tree of an equation (BDocumentKit::BEquation), modelled on the Office
// Math object model (ECMA-376 Part 1, 22.1). A private header: R5's own
// programs and translators use it; it may change between builds. Other
// programs use BEquation and its three text syntaxes.
//
// Text is UTF-32 (one unit per character), as the editor counts it.

#include <stdint.h>

#include <string>
#include <vector>


namespace BDocumentKit {
namespace EquationTree {


static const size_t kMaxDepth = 64;
static const size_t kWrapDepth = kMaxDepth / 2;
static const size_t kMaxMatrixColumns = 64;
static const size_t kMaxMatrixRows = 1000;
static const char32_t kPlaceholder = U'⬚';	// ⬚, an empty argument


struct Node;
typedef std::vector<Node> Arg;


// m:sty; kStyleDefault: letters italic, the rest upright.
enum Style {
	kStyleDefault = -1,
	kStylePlain = 0,
	kStyleBold,
	kStyleItalic,
	kStyleBoldItalic
};


// m:scr
enum Script {
	kScriptRoman = 0,
	kScriptScript,
	kScriptFraktur,
	kScriptDoubleStruck,
	kScriptSansSerif,
	kScriptMonospace
};


// A run of math text (m:r).
struct Run {
	std::u32string	text;
	int				style = kStyleDefault;
	int				script = kScriptRoman;
	bool			normal = false;		// normal (non-math) text
	bool			literal = false;	// no automatic operator handling
	float			size = -1;			// points, < 0: none
	bool			hasColor = false;
	uint32_t		color = 0;			// 0xRRGGBB
	std::string		font;				// for normal text; empty: none
	int				lineBreak = -1;		// m:brk; -1 none, else m:alnAt

	Run() {}
	explicit Run(const std::u32string& t) : text(t) {}
	static Run Plain(const std::u32string& t)
	{
		Run run(t);
		run.style = kStylePlain;
		return run;
	}
	bool SameLook(const Run& other) const
	{
		return style == other.style && script == other.script
			&& normal == other.normal && literal == other.literal
			&& size == other.size && hasColor == other.hasColor
			&& (!hasColor || color == other.color) && font == other.font;
	}
	bool operator==(const Run& o) const
	{
		return text == o.text && SameLook(o) && lineBreak == o.lineBreak;
	}
};


enum Kind {
	kRun = 0,
	kFraction,		// m:f: num 0, den 1
	kScripts,		// m:sSup, m:sSub, m:sSubSup, m:sPre: base 0, sub 1, sup 2
	kRadical,		// m:rad: degree 0, base 1
	kNary,			// m:nary: sub 0, sup 1, operand 2
	kDelimiter,		// m:d: its elements
	kFunction,		// m:func: name 0, argument 1
	kLimit,			// m:limLow, m:limUpp: base 0, limit 1
	kAccent,		// m:acc: base 0
	kBar,			// m:bar: base 0
	kBorderBox,		// m:borderBox: base 0
	kBox,			// m:box: base 0
	kGroupChar,		// m:groupChr: base 0
	kEquationArray,	// m:eqArr: its rows
	kMatrix,		// m:m: its cells row by row
	kPhantom		// m:phant: base 0
};


enum FractionKind {
	kFractionBar = 0,	// stacked with a rule
	kFractionSkewed,	// num / den, slanted
	kFractionLinear,	// num/den
	kFractionNoBar		// stacked, no rule
};


enum ScriptKind {
	kSup = 0,
	kSub,
	kSubSup,
	kPre
};


enum LimitPlace {
	kLimitDefault = -1,	// Word: integrals sub/sup, the rest under/over
	kLimitUnderOver = 0,
	kLimitSubSup
};


enum ColumnJustify {
	kColumnCenter = 0,
	kColumnLeft,
	kColumnRight
};


// One node. Its arguments are in `args`, numbered as math_tree.rs numbers
// them; a matrix keeps its cells row by row and the cells per row in
// `rowLengths`. Fields a kind does not use keep their defaults.
struct Node {
	Kind			kind = kRun;
	Run				run;				// kRun

	int				fraction = kFractionBar;
	int				scripts = kSup;
	bool			degreeHidden = false;	// kRadical
	char32_t		character = 0;		// kNary, kAccent, kGroupChar
	int				limitPlace = kLimitDefault;	// kNary
	bool			grow = false;		// kNary; kDelimiter (default true)
	bool			subHidden = false;	// kNary
	bool			supHidden = false;
	char32_t		begin = 0;			// kDelimiter, 0: none
	char32_t		end = 0;
	char32_t		separator = 0;
	bool			shapeMatch = false;	// kDelimiter
	bool			upper = false;		// kLimit
	bool			top = false;		// kBar, kGroupChar
	bool			hide[4] = { false, false, false, false };
										// kBorderBox: top, bottom, left, right
	bool			strike[4] = { false, false, false, false };
										// horizontal, vertical, BLTR, TLBR
	bool			show = true;		// kPhantom
	bool			zeroWidth = false;
	bool			zeroAscent = false;
	bool			zeroDescent = false;
	std::vector<int>	columnJustify;	// kMatrix
	std::vector<size_t>	rowLengths;		// kMatrix

	std::vector<Arg>	args;

	bool operator==(const Node& o) const;
	bool operator!=(const Node& o) const { return !(*this == o); }
};


// Builders, as the Rust enum variants.
Node	MakeRun(const Run& run);
Node	MakeRun(const std::u32string& text);
Node	MakeText(char32_t c);
Node	MakeFraction(int kind, Arg num, Arg den);
Node	MakeScripts(int kind, Arg base, Arg sub, Arg sup);
Node	MakeRadical(Arg degree, bool degreeHidden, Arg base);
Node	MakeNary(char32_t c, int limitPlace, bool grow, bool subHidden,
			bool supHidden, Arg sub, Arg sup, Arg operand);
Node	MakeDelimiter(char32_t begin, char32_t end, char32_t separator,
			bool grow, bool shapeMatch, std::vector<Arg> elements);
Node	MakeFunction(Arg name, Arg argument);
Node	MakeLimit(bool upper, Arg base, Arg limit);
Node	MakeAccent(char32_t c, Arg base);
Node	MakeBar(bool top, Arg base);
Node	MakeBorderBox(const bool hide[4], const bool strike[4], Arg base);
Node	MakeBox(Arg base);
Node	MakeGroupChar(char32_t c, bool top, Arg base);
Node	MakeEquationArray(std::vector<Arg> rows);
Node	MakeMatrix(std::vector<std::vector<Arg> > rows,
			std::vector<int> columnJustify);
Node	MakePhantom(bool show, bool zeroWidth, bool zeroAscent,
			bool zeroDescent, Arg base);

// The rows of a matrix, and back.
std::vector<std::vector<Arg> >	MatrixRows(const Node& matrix);
void	SetMatrixRows(Node& matrix, std::vector<std::vector<Arg> > rows);

// Number of arguments and one by number (NULL past the end).
size_t			ChildCount(const Node& node);
const Arg*		Child(const Node& node, size_t index);
Arg*			Child(Node& node, size_t index);

// An equation: the tree and what's needed to write it back.
struct Equation {
	Arg				nodes;
	std::string		officeMath;		// the source m:oMath, written back
									// unchanged while nothing changed
	std::string		mathML;			// the same for a MathML source
	bool			linear = false;	// shown as its linear text
	bool			display = false;	// read from an m:oMathPara (a
										// display equation); written back
										// as one
	std::string		justify;		// m:oMathParaPr/m:jc, as read
	bool			cut = false;	// check of round 8, N11: the source
										// held more than the tree keeps
										// (rows, columns, nesting, size)

	bool IsEmpty() const { return nodes.empty(); }
};

// Helpers of math.rs.
bool			HasNumberMark(const Arg& row);
bool			IsIntegral(char32_t c);
bool			IsNaryChar(char32_t c);
char32_t		MathAlphanumeric(char32_t c, bool bold, bool italic,
					int script);

enum Class {
	kClassOrd = 0,
	kClassOp,
	kClassBin,
	kClassRel,
	kClassOpen,
	kClassClose,
	kClassPunct,
	kClassInner
};
Class			MathClass(char32_t c);

Arg				MergeRuns(Arg arg);
bool			TooDeep(const Node& node);
bool			AnyTooDeep(const Arg& arg);
Node			MapArgs(Node node, Arg (*function)(Arg));

// The linear format (UnicodeMath).
std::u32string	ToLinear(const Arg& nodes);
Arg				ParseLinear(const std::u32string& text);
extern const char* const kFunctionNames[];
bool			IsFunctionName(const std::u32string& name);
char32_t		Closer(char32_t c);			// 0: none
bool			IsCombining(char32_t c);
bool			IsBoundary(char32_t c);
Arg				StripParens(Arg arg);

// Named symbols (Math AutoCorrect).
// The character for a symbol name without its backslash ("alpha"), or 0.
char32_t		SymbolForName(const std::u32string& name);
// A name for a character ("alpha" for U+03B1), or NULL.
const char*		NameForSymbol(char32_t c);

// Office Math (OMML): an m:oMath element (with its m: prefix declared or
// not) in and out. ReadOfficeMath() returns false when the text holds no
// m:oMath.
bool			ReadOfficeMath(const std::string& xml, Equation& equation);
std::string		WriteOfficeMath(const Equation& equation);

// Presentation MathML, a <math> element.
bool			ReadMathML(const std::string& xml, Equation& equation);
// Check of round 8, N3 and N21: `xml` as one <math> element, well formed
// and within the element limit, without an XML declaration around it;
// false when it is not that.
bool			NormalMathML(const std::string& xml, std::string& out);
std::string		WriteMathML(const Arg& nodes, bool display);
// The frame of a formula object, points, for the equation set in 12 pt
// text (LibreOffice scales a formula to its frame).
void			FormulaSize(const Arg& nodes, float& width, float& height);

// UTF-8 and UTF-32.
std::u32string	FromUTF8(const char* text, size_t length);
std::u32string	FromUTF8(const std::string& text);
std::string		ToUTF8(const std::u32string& text);
std::string		ToUTF8(char32_t c);


// The source markup no longer matches the tree: an edit clears it, so the
// writers write the tree.
inline void
TreeChanged(Equation& equation)
{
	equation.officeMath.clear();
	equation.mathML.clear();
}


}	// namespace EquationTree


class BEquation;


// The tree of a BEquation, for R5's own programs and translators.
struct EquationAccess {
	static	EquationTree::Equation&			Tree(BEquation& equation);
	static	const EquationTree::Equation&	Tree(const BEquation& equation);
};


}	// namespace BDocumentKit


#endif	// _R5_EQUATION_TREE_H
