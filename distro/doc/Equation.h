/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef _R5_EQUATION_H
#define _R5_EQUATION_H


#include <String.h>
#include <SupportDefs.h>


namespace BDocumentKit {


struct EquationAccess;


// The text forms of an equation.
enum equation_syntax {
	B_EQUATION_LINEAR		= 0,	// the linear format (UnicodeMath), as
									// Word's Linear view shows it
	B_EQUATION_OFFICE_MATH	= 1,	// an m:oMath element (ECMA-376 Office
									// Math), as a .docx file has it
	B_EQUATION_MATHML		= 2		// a <math> element (presentation
									// MathML), as an ODF formula has it
};


// An equation of the Document Kit (format version 7): fractions, scripts,
// radicals, large operators, brackets, functions, accents, matrices and
// the other structures of Office Math. A document keeps its equations by
// ID (BDocument::AddEquation()); the text holds a B_FIELD_EQUATION run.
// An equation read from Office Math or MathML is written back as it was
// read until it changes.
class BEquation {
public:
								BEquation();
								// SetTo(text, syntax).
								BEquation(const char* text,
									equation_syntax syntax
										= B_EQUATION_LINEAR);
								BEquation(const BEquation& other);
								~BEquation();

			BEquation&			operator=(const BEquation& other);
			bool				operator==(const BEquation& other) const;
			bool				operator!=(const BEquation& other) const;

			// B_OK, or B_NO_MEMORY, or B_BAD_DATA when the last SetTo()
			// found no equation in its text.
			status_t			InitCheck() const;

			// B_BAD_DATA: no m:oMath or <math> element in the text (the
			// equation is then empty). Linear text always reads: what is
			// not a structure stays as text.
			status_t			SetTo(const char* text,
									equation_syntax syntax
										= B_EQUATION_LINEAR);
			status_t			GetText(BString* text,
									equation_syntax syntax
										= B_EQUATION_LINEAR) const;

			bool				IsEmpty() const;
			void				MakeEmpty();

			// Read from an m:oMathPara (Word's display equation, on a line
			// of its own); written back as one.
			bool				IsDisplay() const;
			void				SetDisplay(bool display);

			// The size of its frame in points for text of `fontSize`
			// points, as an ODF formula object needs it. The layout of a
			// program measures the equation as it draws it.
			void				GetFrameSize(float fontSize, float* width,
									float* height) const;

			// Added 6 Dec 2026 (check of round 8, N11). True when the text
			// given to SetTo() held more than an equation keeps: more than
			// 1000 rows or 64 columns in a matrix, nesting past the limit,
			// or more elements than are read. The rest was left out; a
			// reader tells the person so.
			bool				WasCut() const;

private:
	friend struct EquationAccess;

			struct Data;

			Data*				fData;
			uint32				_reserved[2];
};


}	// namespace BDocumentKit


#endif	// _R5_EQUATION_H
