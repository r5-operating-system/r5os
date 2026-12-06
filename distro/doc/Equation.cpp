/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Equation.h>

#include <new>
#include <utility>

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
	// Check of round 8, N28 and N45: out of memory does not leave the
	// library as an exception, and a copy of a failed equation fails too.
	if (fData == NULL)
		return;
	if (other.fData == NULL) {
		fData->status = B_NO_MEMORY;
		return;
	}
	try {
		*fData = *other.fData;
	} catch (const std::bad_alloc&) {
		delete fData;
		fData = NULL;
	}
}


BEquation::~BEquation()
{
	delete fData;
}


BEquation&
BEquation::operator=(const BEquation& other)
{
	// Check of round 8, N28 and N45.
	if (this == &other || fData == NULL)
		return *this;
	if (other.fData == NULL) {
		fData->equation = Equation();
		fData->status = B_NO_MEMORY;
		return *this;
	}
	try {
		*fData = *other.fData;
	} catch (const std::bad_alloc&) {
		fData->equation = Equation();
		fData->status = B_NO_MEMORY;
	}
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
		// Check of round 8, N28: the new tree goes in without copying.
		if (!found)
			equation = Equation();
		fData->equation = std::move(equation);
	} catch (const std::bad_alloc&) {
		fData->status = B_NO_MEMORY;
		return B_NO_MEMORY;
	}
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
BEquation::WasCut() const
{
	return fData != NULL && fData->equation.cut;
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
	try {
		TreeChanged(fData->equation);
	} catch (const std::bad_alloc&) {
		// Check of round 8, N28.
		fData->status = B_NO_MEMORY;
	}
}


void
BEquation::GetFrameSize(float fontSize, float* width, float* height) const
{
	float w = 4;
	float h = 8;
	if (fData != NULL) {
		// Check of round 8, N28: out of memory gives the empty frame.
		try {
			FormulaSize(fData->equation.nodes, w, h);
		} catch (const std::bad_alloc&) {
			w = 4;
			h = 8;
		}
	}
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


// Check of round 8, N29: a tree of its own for each thread to write to,
// and one that nobody writes for reading.
static thread_local Equation sScratch;
static const Equation sEmpty;


/*static*/ Equation&
EquationAccess::Tree(BEquation& equation)
{
	if (equation.fData == NULL) {
		sScratch = Equation();
		return sScratch;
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
