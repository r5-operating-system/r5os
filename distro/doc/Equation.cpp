/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Equation.h>

#include <new>

#include "private/EquationTree.h"


namespace BDocumentKit {


using namespace EquationTree;


struct BEquation::Data {
	Equation	equation;
	status_t	status = B_OK;
};


BEquation::BEquation()
	:
	fData(new(std::nothrow) Data)
{
}


BEquation::BEquation(const char* text, equation_syntax syntax)
	:
	fData(new(std::nothrow) Data)
{
	SetTo(text, syntax);
}


BEquation::BEquation(const BEquation& other)
	:
	fData(new(std::nothrow) Data)
{
	if (fData != NULL && other.fData != NULL)
		*fData = *other.fData;
}


BEquation::~BEquation()
{
	delete fData;
}


BEquation&
BEquation::operator=(const BEquation& other)
{
	if (this != &other && fData != NULL && other.fData != NULL)
		*fData = *other.fData;
	return *this;
}


bool
BEquation::operator==(const BEquation& other) const
{
	if (fData == NULL || other.fData == NULL)
		return fData == other.fData;
	const Equation& a = fData->equation;
	const Equation& b = other.fData->equation;
	return a.nodes == b.nodes && a.display == b.display
		&& a.justify == b.justify && a.linear == b.linear
		&& a.officeMath == b.officeMath
		&& a.mathML == b.mathML;
}


bool
BEquation::operator!=(const BEquation& other) const
{
	return !(*this == other);
}


status_t
BEquation::InitCheck() const
{
	return fData == NULL ? B_NO_MEMORY : fData->status;
}


status_t
BEquation::SetTo(const char* text, equation_syntax syntax)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (text == NULL)
		text = "";
	Equation equation;
	bool found = true;
	try {
		switch (syntax) {
			case B_EQUATION_LINEAR:
				equation.nodes = ParseLinear(FromUTF8(text));
				break;
			case B_EQUATION_OFFICE_MATH:
				found = ReadOfficeMath(text, equation);
				break;
			case B_EQUATION_MATHML:
				found = ReadMathML(text, equation);
				break;
			default:
				fData->status = B_BAD_VALUE;
				return B_BAD_VALUE;
		}
	} catch (const std::bad_alloc&) {
		fData->status = B_NO_MEMORY;
		return B_NO_MEMORY;
	}
	if (!found)
		equation = Equation();
	fData->equation = equation;
	fData->status = found ? B_OK : B_BAD_DATA;
	return fData->status;
}


status_t
BEquation::GetText(BString* text, equation_syntax syntax) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (text == NULL)
		return B_BAD_VALUE;
	const Equation& equation = fData->equation;
	std::string out;
	try {
		switch (syntax) {
			case B_EQUATION_LINEAR:
				out = ToUTF8(ToLinear(equation.nodes));
				break;
			case B_EQUATION_OFFICE_MATH:
				out = WriteOfficeMath(equation);
				break;
			case B_EQUATION_MATHML:
				out = !equation.mathML.empty() ? equation.mathML
					: WriteMathML(equation.nodes, equation.display);
				break;
			default:
				return B_BAD_VALUE;
		}
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
	text->SetTo(out.c_str(), (int32)out.size());
	if (text->Length() != (int32)out.size())
		return B_NO_MEMORY;
	return B_OK;
}


bool
BEquation::IsEmpty() const
{
	return fData == NULL || fData->equation.IsEmpty();
}


void
BEquation::MakeEmpty()
{
	if (fData == NULL)
		return;
	fData->equation = Equation();
	fData->status = B_OK;
}


bool
BEquation::IsDisplay() const
{
	return fData != NULL && fData->equation.display;
}


void
BEquation::SetDisplay(bool display)
{
	if (fData == NULL || fData->equation.display == display)
		return;
	fData->equation.display = display;
	// The markup as read was for the other form.
	TreeChanged(fData->equation);
}


void
BEquation::GetFrameSize(float fontSize, float* width, float* height) const
{
	float w = 4;
	float h = 8;
	if (fData != NULL)
		FormulaSize(fData->equation.nodes, w, h);
	// FormulaSize() gives the frame for 12 pt text: 2 points of padding
	// around the equation.
	if (!(fontSize > 0 && fontSize < 1639))
		fontSize = 12;
	if (width != NULL)
		*width = (w - 2) / 12 * fontSize + 2;
	if (height != NULL)
		*height = (h - 2) / 12 * fontSize + 2;
}


// #pragma mark - EquationAccess


static Equation sEmpty;


/*static*/ Equation&
EquationAccess::Tree(BEquation& equation)
{
	if (equation.fData == NULL) {
		sEmpty = Equation();
		return sEmpty;
	}
	return equation.fData->equation;
}


/*static*/ const Equation&
EquationAccess::Tree(const BEquation& equation)
{
	if (equation.fData == NULL)
		return sEmpty;
	return equation.fData->equation;
}


}	// namespace BDocumentKit
