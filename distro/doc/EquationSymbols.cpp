/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from craft-libs crates/math/src/math_symbols.rs at
 * 5299d8d97dc04648dff735d1bd6f60bd18f10b35 (MIT OR Apache-2.0, taken as MIT).
 * SPDX-SnippetEnd
 */


// Named math characters: Math AutoCorrect while typing in an equation
// (`\alpha` and a space give the Greek letter) and LaTeX conversion. Names
// are the usual TeX names plus the linear-format operators (`\sqrt`,
// `\above`, `\matrix`...). When a character has several names, the first
// one listed is the one LaTeX output uses.


#include "private/EquationTree.h"

#include <string.h>


namespace BDocumentKit {
namespace EquationTree {


struct symbol_name {
	const char*	name;
	char32_t	character;
};


static const symbol_name kSymbols[] = {
	// Greek.
	{ "alpha", 0x03B1 },
	{ "beta", 0x03B2 },
	{ "gamma", 0x03B3 },
	{ "delta", 0x03B4 },
	{ "epsilon", 0x03F5 },
	{ "varepsilon", 0x03B5 },
	{ "zeta", 0x03B6 },
	{ "eta", 0x03B7 },
	{ "theta", 0x03B8 },
	{ "vartheta", 0x03D1 },
	{ "iota", 0x03B9 },
	{ "kappa", 0x03BA },
	{ "varkappa", 0x03F0 },
	{ "lambda", 0x03BB },
	{ "mu", 0x03BC },
	{ "nu", 0x03BD },
	{ "xi", 0x03BE },
	{ "omicron", 0x03BF },
	{ "pi", 0x03C0 },
	{ "varpi", 0x03D6 },
	{ "rho", 0x03C1 },
	{ "varrho", 0x03F1 },
	{ "sigma", 0x03C3 },
	{ "varsigma", 0x03C2 },
	{ "tau", 0x03C4 },
	{ "upsilon", 0x03C5 },
	{ "phi", 0x03D5 },
	{ "varphi", 0x03C6 },
	{ "chi", 0x03C7 },
	{ "psi", 0x03C8 },
	{ "omega", 0x03C9 },
	{ "Alpha", 0x0391 },
	{ "Beta", 0x0392 },
	{ "Gamma", 0x0393 },
	{ "Delta", 0x0394 },
	{ "Epsilon", 0x0395 },
	{ "Zeta", 0x0396 },
	{ "Eta", 0x0397 },
	{ "Theta", 0x0398 },
	{ "Iota", 0x0399 },
	{ "Kappa", 0x039A },
	{ "Lambda", 0x039B },
	{ "Mu", 0x039C },
	{ "Nu", 0x039D },
	{ "Xi", 0x039E },
	{ "Omicron", 0x039F },
	{ "Pi", 0x03A0 },
	{ "Rho", 0x03A1 },
	{ "Sigma", 0x03A3 },
	{ "Tau", 0x03A4 },
	{ "Upsilon", 0x03A5 },
	{ "Phi", 0x03A6 },
	{ "Chi", 0x03A7 },
	{ "Psi", 0x03A8 },
	{ "Omega", 0x03A9 },
	{ "digamma", 0x03DD },
	// Binary operators.
	{ "pm", 0x00B1 },
	{ "mp", 0x2213 },
	{ "times", 0x00D7 },
	{ "div", 0x00F7 },
	{ "cdot", 0x22C5 },
	{ "bullet", 0x2219 },
	{ "ast", 0x2217 },
	{ "star", 0x22C6 },
	{ "circ", 0x2218 },
	{ "oplus", 0x2295 },
	{ "ominus", 0x2296 },
	{ "otimes", 0x2297 },
	{ "oslash", 0x2298 },
	{ "odot", 0x2299 },
	{ "cup", 0x222A },
	{ "cap", 0x2229 },
	{ "uplus", 0x228E },
	{ "sqcup", 0x2294 },
	{ "sqcap", 0x2293 },
	{ "vee", 0x2228 },
	{ "wedge", 0x2227 },
	{ "setminus", 0x2216 },
	{ "backslash", 0x005C },
	{ "wr", 0x2240 },
	{ "diamond", 0x22C4 },
	{ "dagger", 0x2020 },
	{ "ddagger", 0x2021 },
	{ "amalg", 0x2A3F },
	{ "dotplus", 0x2214 },
	{ "ltimes", 0x22C9 },
	{ "rtimes", 0x22CA },
	// Relations.
	{ "le", 0x2264 },
	{ "leq", 0x2264 },
	{ "ge", 0x2265 },
	{ "geq", 0x2265 },
	{ "ne", 0x2260 },
	{ "neq", 0x2260 },
	{ "approx", 0x2248 },
	{ "equiv", 0x2261 },
	{ "sim", 0x223C },
	{ "simeq", 0x2243 },
	{ "cong", 0x2245 },
	{ "propto", 0x221D },
	{ "ll", 0x226A },
	{ "gg", 0x226B },
	{ "prec", 0x227A },
	{ "succ", 0x227B },
	{ "preceq", 0x227C },
	{ "succeq", 0x227D },
	{ "subset", 0x2282 },
	{ "supset", 0x2283 },
	{ "subseteq", 0x2286 },
	{ "supseteq", 0x2287 },
	{ "sqsubseteq", 0x2291 },
	{ "sqsupseteq", 0x2292 },
	{ "in", 0x2208 },
	{ "ni", 0x220B },
	{ "notin", 0x2209 },
	{ "perp", 0x22A5 },
	{ "parallel", 0x2225 },
	{ "mid", 0x2223 },
	{ "nmid", 0x2224 },
	{ "asymp", 0x224D },
	{ "doteq", 0x2250 },
	{ "models", 0x22A8 },
	{ "vdash", 0x22A2 },
	{ "dashv", 0x22A3 },
	{ "bowtie", 0x22C8 },
	{ "coloneq", 0x2254 },
	{ "defeq", 0x225D },
	{ "triangleq", 0x225C },
	{ "nless", 0x226E },
	{ "ngtr", 0x226F },
	{ "nleq", 0x2270 },
	{ "ngeq", 0x2271 },
	{ "nsim", 0x2241 },
	{ "ncong", 0x2247 },
	{ "nequiv", 0x2262 },
	{ "nsubset", 0x2284 },
	{ "nsupset", 0x2285 },
	{ "nsubseteq", 0x2288 },
	{ "nsupseteq", 0x2289 },
	{ "subsetneq", 0x228A },
	{ "supsetneq", 0x228B },
	{ "lesssim", 0x2272 },
	{ "gtrsim", 0x2273 },
	{ "therefore", 0x2234 },
	{ "because", 0x2235 },
	// Arrows.
	{ "rightarrow", 0x2192 },
	{ "to", 0x2192 },
	{ "leftarrow", 0x2190 },
	{ "gets", 0x2190 },
	{ "leftrightarrow", 0x2194 },
	{ "uparrow", 0x2191 },
	{ "downarrow", 0x2193 },
	{ "updownarrow", 0x2195 },
	{ "Rightarrow", 0x21D2 },
	{ "Leftarrow", 0x21D0 },
	{ "Leftrightarrow", 0x21D4 },
	{ "Uparrow", 0x21D1 },
	{ "Downarrow", 0x21D3 },
	{ "Updownarrow", 0x21D5 },
	{ "longrightarrow", 0x27F6 },
	{ "longleftarrow", 0x27F5 },
	{ "longleftrightarrow", 0x27F7 },
	{ "Longrightarrow", 0x27F9 },
	{ "Longleftarrow", 0x27F8 },
	{ "Longleftrightarrow", 0x27FA },
	{ "implies", 0x27F9 },
	{ "iff", 0x27FA },
	{ "mapsto", 0x21A6 },
	{ "longmapsto", 0x27FC },
	{ "nearrow", 0x2197 },
	{ "searrow", 0x2198 },
	{ "swarrow", 0x2199 },
	{ "nwarrow", 0x2196 },
	{ "hookleftarrow", 0x21A9 },
	{ "hookrightarrow", 0x21AA },
	{ "leftharpoonup", 0x21BC },
	{ "leftharpoondown", 0x21BD },
	{ "rightharpoonup", 0x21C0 },
	{ "rightharpoondown", 0x21C1 },
	{ "rightleftharpoons", 0x21CC },
	{ "leftrightharpoons", 0x21CB },
	{ "circlearrowleft", 0x21BA },
	{ "circlearrowright", 0x21BB },
	// Big operators.
	{ "sum", 0x2211 },
	{ "prod", 0x220F },
	{ "coprod", 0x2210 },
	{ "int", 0x222B },
	{ "iint", 0x222C },
	{ "iiint", 0x222D },
	{ "oint", 0x222E },
	{ "oiint", 0x222F },
	{ "oiiint", 0x2230 },
	{ "bigcup", 0x22C3 },
	{ "bigcap", 0x22C2 },
	{ "bigvee", 0x22C1 },
	{ "bigwedge", 0x22C0 },
	{ "bigoplus", 0x2A01 },
	{ "bigotimes", 0x2A02 },
	{ "bigodot", 0x2A00 },
	{ "biguplus", 0x2A04 },
	{ "bigsqcup", 0x2A06 },
	// Brackets.
	{ "langle", 0x27E8 },
	{ "rangle", 0x27E9 },
	{ "lceil", 0x2308 },
	{ "rceil", 0x2309 },
	{ "lfloor", 0x230A },
	{ "rfloor", 0x230B },
	{ "lbrack", 0x005B },
	{ "rbrack", 0x005D },
	{ "lbrace", 0x007B },
	{ "rbrace", 0x007D },
	{ "Vert", 0x2016 },
	{ "norm", 0x2016 },
	{ "vert", 0x007C },
	{ "lbbrack", 0x27E6 },
	{ "rbbrack", 0x27E7 },
	// Miscellaneous.
	{ "infty", 0x221E },
	{ "partial", 0x2202 },
	{ "nabla", 0x2207 },
	{ "forall", 0x2200 },
	{ "exists", 0x2203 },
	{ "nexists", 0x2204 },
	{ "neg", 0x00AC },
	{ "lnot", 0x00AC },
	{ "emptyset", 0x2205 },
	{ "varnothing", 0x2205 },
	{ "hbar", 0x210F },
	{ "ell", 0x2113 },
	{ "Re", 0x211C },
	{ "Im", 0x2111 },
	{ "wp", 0x2118 },
	{ "aleph", 0x2135 },
	{ "beth", 0x2136 },
	{ "gimel", 0x2137 },
	{ "daleth", 0x2138 },
	{ "degree", 0x00B0 },
	{ "angle", 0x2220 },
	{ "measuredangle", 0x2221 },
	{ "sphericalangle", 0x2222 },
	{ "rightangle", 0x221F },
	{ "triangle", 0x25B3 },
	{ "square", 0x25A1 },
	{ "blacksquare", 0x25A0 },
	{ "qed", 0x220E },
	{ "top", 0x22A4 },
	{ "bot", 0x22A5 },
	{ "cdots", 0x22EF },
	{ "ldots", 0x2026 },
	{ "dots", 0x2026 },
	{ "vdots", 0x22EE },
	{ "ddots", 0x22F1 },
	{ "adots", 0x22F0 },
	{ "prime", 0x2032 },
	{ "dprime", 0x2033 },
	{ "trprime", 0x2034 },
	{ "dd", 0x2146 },
	{ "Dd", 0x2145 },
	{ "ee", 0x2147 },
	{ "ii", 0x2148 },
	{ "jj", 0x2149 },
	{ "imath", 0x0131 },
	{ "jmath", 0x0237 },
	{ "complement", 0x2201 },
	{ "Angstrom", 0x00C5 },
	{ "mho", 0x2127 },
	{ "eth", 0x00F0 },
	{ "flat", 0x266D },
	{ "natural", 0x266E },
	{ "sharp", 0x266F },
	{ "clubsuit", 0x2663 },
	{ "diamondsuit", 0x2662 },
	{ "heartsuit", 0x2661 },
	{ "spadesuit", 0x2660 },
	// Spaces.
	{ "quad", 0x2003 },
	{ "emsp", 0x2003 },
	{ "ensp", 0x2002 },
	{ "thicksp", 0x2005 },
	{ "medsp", 0x205F },
	{ "thinsp", 0x2009 },
	{ "hairsp", 0x200A },
	{ "nbsp", 0x00A0 },
	{ "zwsp", 0x200B },
	// Linear-format operators (build-up).
	{ "sqrt", 0x221A },
	{ "cbrt", 0x221B },
	{ "qdrt", 0x221C },
	{ "matrix", 0x25A0 },
	{ "eqarray", 0x2588 },
	{ "above", 0x2534 },
	{ "below", 0x252C },
	{ "of", 0x2592 },
	{ "naryand", 0x2592 },
	{ "funcapply", 0x2061 },
	{ "box", 0x25A1 },
	{ "rect", 0x25AD },
	{ "overbar", 0x00AF },
	{ "underbar", 0x2581 },
	{ "phantom", 0x27E1 },
	{ "overbrace", 0x23DE },
	{ "underbrace", 0x23DF },
	{ "overparen", 0x23DC },
	{ "underparen", 0x23DD },
	{ "atop", 0x00A6 },
	{ "over", 0x002F },
	{ "ldiv", 0x2215 },
	{ "sdiv", 0x2044 },
	{ "begin", 0x3016 },
	{ "end", 0x3017 },
	{ "left", 0x251C },
	{ "right", 0x2524 },
	{ "eqno", 0x0023 },
	{ "placeholder", 0x2B1A },
	// Accents (combining, typed after the base).
	{ "hat", 0x0302 },
	{ "check", 0x030C },
	{ "tilde", 0x0303 },
	{ "acute", 0x0301 },
	{ "grave", 0x0300 },
	{ "dot", 0x0307 },
	{ "ddot", 0x0308 },
	{ "dddot", 0x20DB },
	{ "breve", 0x0306 },
	{ "bar", 0x0305 },
	{ "Bar", 0x033F },
	{ "vec", 0x20D7 },
	{ "tvec", 0x20E1 },
	{ "lhvec", 0x20D0 },
	{ "hvec", 0x20D1 },
	// Other spellings (after the names the writer uses, which come first).
	{ "nparallel", 0x2226 },
	{ "backprime", 0x2035 },
	{ "lvert", 0x007C },
	{ "rvert", 0x007C },
	{ "lVert", 0x2016 },
	{ "rVert", 0x2016 },
	{ "infinity", 0x221E },
	{ "cross", 0x00D7 },
	{ NULL, 0 }
};


static bool
equals(const std::u32string& a, const char* b)
{
	size_t length = strlen(b);
	if (a.size() != length)
		return false;
	for (size_t i = 0; i < length; i++) {
		if (a[i] != (unsigned char)b[i])
			return false;
	}
	return true;
}


// The character for a name (`alpha`), including `doubleR`, `scriptL`,
// `frakturg`.
char32_t
SymbolForName(const std::u32string& name)
{
	for (size_t i = 0; kSymbols[i].name != NULL; i++) {
		if (equals(name, kSymbols[i].name))
			return kSymbols[i].character;
	}
	static const struct {
		const char*	prefix;
		int			script;
	} kPrefixes[] = {
		{ "double", kScriptDoubleStruck },
		{ "script", kScriptScript },
		{ "fraktur", kScriptFraktur }
	};
	for (size_t i = 0; i < 3; i++) {
		size_t length = strlen(kPrefixes[i].prefix);
		if (name.size() != length + 1
			|| !equals(name.substr(0, length), kPrefixes[i].prefix))
			continue;
		char32_t c = name[length];
		bool alphanumeric = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z')
			|| (c >= '0' && c <= '9');
		if (!alphanumeric)
			continue;
		char32_t m = MathAlphanumeric(c, false, false, kPrefixes[i].script);
		if (m != c)
			return m;
	}
	return 0;
}


// The (first) name of a character.
const char*
NameForSymbol(char32_t c)
{
	for (size_t i = 0; kSymbols[i].name != NULL; i++) {
		if (kSymbols[i].character == c)
			return kSymbols[i].name;
	}
	return NULL;
}


}	// namespace EquationTree
}	// namespace BDocumentKit
