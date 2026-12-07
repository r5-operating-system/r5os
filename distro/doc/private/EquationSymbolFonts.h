/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_EQUATION_SYMBOL_FONTS_H
#define _R5_EQUATION_SYMBOL_FONTS_H


// Word's symbol fonts as Unicode (EquationSymbolFonts.cpp). Private.

#include <stdint.h>

#include <string>


namespace BDocumentKit {
namespace EquationTree {


bool			IsSymbolFont(const std::string& family);
// The Unicode character for `c` in a run set in `family`, or 0.
char32_t		SymbolFontChar(const std::string& family, char32_t c);
std::u32string	MapSymbolFontText(const std::string& family,
					const std::u32string& text);


}	// namespace EquationTree
}	// namespace BDocumentKit


#endif	// _R5_EQUATION_SYMBOL_FONTS_H
