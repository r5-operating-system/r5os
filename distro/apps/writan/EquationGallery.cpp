/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/engine/src/math_gallery.rs at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT): the templates, symbol
 * sets and ready-made equations, converted to C++ by a script. The labels
 * are WordCraft's.
 * SPDX-SnippetEnd
 */


#include "EquationGallery.h"

#include <string.h>

#include <Catalog.h>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Equation"


namespace Writan {


using namespace BDocumentKit::EquationTree;


static const EquationTemplate kFraction0[] = {
	{ "frac.stacked", B_TRANSLATE_MARK("Stacked Fraction"),
		"\xe2\xac\x9a/\xe2\xac\x9a", kLimitDefault },
	{ "frac.skewed", B_TRANSLATE_MARK("Skewed Fraction"),
		"\xe2\xac\x9a\xe2\x81\x84\xe2\xac\x9a", kLimitDefault },
	{ "frac.linear", B_TRANSLATE_MARK("Linear Fraction"),
		"\xe2\xac\x9a\xe2\x88\x95\xe2\xac\x9a", kLimitDefault },
	{ "frac.nobar", B_TRANSLATE_MARK("Stacked, no bar"),
		"\xe2\xac\x9a\xc2\xa6\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFraction1[] = {
	{ "frac.dydx", B_TRANSLATE_MARK("Differential"),
		"dy/dx", kLimitDefault },
	{ "frac.DyDx", B_TRANSLATE_MARK("Change in y over change in x"),
		"\xce\x94y/\xce\x94x", kLimitDefault },
	{ "frac.partial", B_TRANSLATE_MARK("Partial Differential"),
		"\xe2\x88\x82y/\xe2\x88\x82x", kLimitDefault },
	{ "frac.delta", B_TRANSLATE_MARK("Small change"),
		"\xce\xb4y/\xce\xb4x", kLimitDefault },
	{ "frac.pi2", B_TRANSLATE_MARK("Pi Over 2"),
		"\xcf\x80/2", kLimitDefault },
	{ "frac.half", B_TRANSLATE_MARK("One half"),
		"1/2", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kScript0[] = {
	{ "script.sup", B_TRANSLATE_MARK("Superscript"),
		"\xe2\xac\x9a^\xe2\xac\x9a", kLimitDefault },
	{ "script.sub", B_TRANSLATE_MARK("Subscript"),
		"\xe2\xac\x9a_\xe2\xac\x9a", kLimitDefault },
	{ "script.subsup", B_TRANSLATE_MARK("Subscript-Superscript"),
		"\xe2\xac\x9a_\xe2\xac\x9a^\xe2\xac\x9a", kLimitDefault },
	{ "script.pre", B_TRANSLATE_MARK("Left Subscript-Superscript"),
		"_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kScript1[] = {
	{ "script.xy2", B_TRANSLATE_MARK("Subscript-Superscript"),
		"x_y^2", kLimitDefault },
	{ "script.eiwt", B_TRANSLATE_MARK("Exponential"),
		"e^(\xe2\x88\x92i\xcf\x89t)", kLimitDefault },
	{ "script.x2", B_TRANSLATE_MARK("Square"),
		"x^2", kLimitDefault },
	{ "script.pre1n", B_TRANSLATE_MARK("Left Subscript-Superscript"),
		"_1^n\xe2\x96\x92Y", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kRadical0[] = {
	{ "rad.sqrt", B_TRANSLATE_MARK("Square Root"),
		"\xe2\x88\x9a\xe2\xac\x9a", kLimitDefault },
	{ "rad.nth", B_TRANSLATE_MARK("Radical with Degree"),
		"\xe2\x88\x9a(\xe2\xac\x9a&\xe2\xac\x9a)", kLimitDefault },
	{ "rad.sqrt2", B_TRANSLATE_MARK("Square Root with Degree"),
		"\xe2\x88\x9a(2&\xe2\xac\x9a)", kLimitDefault },
	{ "rad.cbrt", B_TRANSLATE_MARK("Cube Root"),
		"\xe2\x88\x9a(3&\xe2\xac\x9a)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kRadical1[] = {
	{ "rad.quadratic", B_TRANSLATE_MARK("Quadratic Root"),
		"(\xe2\x88\x92"
			"b\xc2\xb1\xe2\x88\x9a(b^2\xe2\x88\x92"
			"4ac))/2a", kLimitDefault },
	{ "rad.hyp", B_TRANSLATE_MARK("Hypotenuse"),
		"\xe2\x88\x9a(a^2+b^2)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kIntegral0[] = {
	{ "int.plain", B_TRANSLATE_MARK("Integral"),
		"\xe2\x88\xab\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.limits", B_TRANSLATE_MARK("Integral with Limits"),
		"\xe2\x88\xab_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.stacked", B_TRANSLATE_MARK("Integral with Stacked Limits"),
		"\xe2\x88\xab_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "int.double", B_TRANSLATE_MARK("Double Integral"),
		"\xe2\x88\xac\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.doubleLimits", B_TRANSLATE_MARK("Double Integral with Limits"),
		"\xe2\x88\xac_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.doubleStacked", B_TRANSLATE_MARK("Double Integral with Stacked Limits"),
		"\xe2\x88\xac_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "int.triple", B_TRANSLATE_MARK("Triple Integral"),
		"\xe2\x88\xad\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.tripleLimits", B_TRANSLATE_MARK("Triple Integral with Limits"),
		"\xe2\x88\xad_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.tripleStacked", B_TRANSLATE_MARK("Triple Integral with Stacked Limits"),
		"\xe2\x88\xad_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kIntegral1[] = {
	{ "int.contour", B_TRANSLATE_MARK("Contour Integral"),
		"\xe2\x88\xae\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.contourLimits", B_TRANSLATE_MARK("Contour Integral with Limits"),
		"\xe2\x88\xae_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.contourStacked", B_TRANSLATE_MARK("Contour Integral with Stacked Limits"),
		"\xe2\x88\xae_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "int.surface", B_TRANSLATE_MARK("Surface Integral"),
		"\xe2\x88\xaf\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.surfaceLimits", B_TRANSLATE_MARK("Surface Integral with Limits"),
		"\xe2\x88\xaf_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.surfaceStacked", B_TRANSLATE_MARK("Surface Integral with Stacked Limits"),
		"\xe2\x88\xaf_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "int.volume", B_TRANSLATE_MARK("Volume Integral"),
		"\xe2\x88\xb0\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "int.volumeLimits", B_TRANSLATE_MARK("Volume Integral with Limits"),
		"\xe2\x88\xb0_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "int.volumeStacked", B_TRANSLATE_MARK("Volume Integral with Stacked Limits"),
		"\xe2\x88\xb0_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kIntegral2[] = {
	{ "int.dx", B_TRANSLATE_MARK("Differential x"),
		"dx", kLimitDefault },
	{ "int.dy", B_TRANSLATE_MARK("Differential y"),
		"dy", kLimitDefault },
	{ "int.dtheta", B_TRANSLATE_MARK("Differential theta"),
		"d\xce\xb8", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLargeOperator0[] = {
	{ "nary.sum", B_TRANSLATE_MARK("Summation"),
		"\xe2\x88\x91\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.sumLimits", B_TRANSLATE_MARK("Summation with Limits"),
		"\xe2\x88\x91_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.sumScripts", B_TRANSLATE_MARK("Summation with Subscript-Superscript Limits"),
		"\xe2\x88\x91_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "nary.sumLower", B_TRANSLATE_MARK("Summation with Lower Limit"),
		"\xe2\x88\x91_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.sumSub", B_TRANSLATE_MARK("Summation with Subscript Limit"),
		"\xe2\x88\x91_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLargeOperator1[] = {
	{ "nary.prod", B_TRANSLATE_MARK("Product"),
		"\xe2\x88\x8f\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.prodLimits", B_TRANSLATE_MARK("Product with Limits"),
		"\xe2\x88\x8f_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.prodScripts", B_TRANSLATE_MARK("Product with Subscript-Superscript Limits"),
		"\xe2\x88\x8f_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "nary.prodLower", B_TRANSLATE_MARK("Product with Lower Limit"),
		"\xe2\x88\x8f_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.coprod", B_TRANSLATE_MARK("Coproduct"),
		"\xe2\x88\x90\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.coprodLimits", B_TRANSLATE_MARK("Coproduct with Limits"),
		"\xe2\x88\x90_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.coprodScripts", B_TRANSLATE_MARK("Coproduct with Subscript-Superscript Limits"),
		"\xe2\x88\x90_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "nary.coprodLower", B_TRANSLATE_MARK("Coproduct with Lower Limit"),
		"\xe2\x88\x90_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLargeOperator2[] = {
	{ "nary.union", B_TRANSLATE_MARK("Union"),
		"\xe2\x8b\x83\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.unionLimits", B_TRANSLATE_MARK("Union with Limits"),
		"\xe2\x8b\x83_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.unionScripts", B_TRANSLATE_MARK("Union with Subscript-Superscript Limits"),
		"\xe2\x8b\x83_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "nary.unionLower", B_TRANSLATE_MARK("Union with Lower Limit"),
		"\xe2\x8b\x83_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.intersection", B_TRANSLATE_MARK("Intersection"),
		"\xe2\x8b\x82\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.intersectionLimits", B_TRANSLATE_MARK("Intersection with Limits"),
		"\xe2\x8b\x82_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.intersectionScripts", B_TRANSLATE_MARK("Intersection with Subscript-Superscript Limits"),
		"\xe2\x8b\x82_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitSubSup },
	{ "nary.intersectionLower", B_TRANSLATE_MARK("Intersection with Lower Limit"),
		"\xe2\x8b\x82_\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLargeOperator3[] = {
	{ "nary.or", B_TRANSLATE_MARK("Logical OR"),
		"\xe2\x8b\x81\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.orLimits", B_TRANSLATE_MARK("Logical OR with Limits"),
		"\xe2\x8b\x81_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.and", B_TRANSLATE_MARK("Logical AND"),
		"\xe2\x8b\x80\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.andLimits", B_TRANSLATE_MARK("Logical AND with Limits"),
		"\xe2\x8b\x80_\xe2\xac\x9a^\xe2\xac\x9a\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.oplus", B_TRANSLATE_MARK("Circled Plus"),
		"\xe2\xa8\x81\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.otimes", B_TRANSLATE_MARK("Circled Times"),
		"\xe2\xa8\x82\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.odot", B_TRANSLATE_MARK("Circled Dot"),
		"\xe2\xa8\x80\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.uplus", B_TRANSLATE_MARK("Union with Plus"),
		"\xe2\xa8\x84\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ "nary.sqcup", B_TRANSLATE_MARK("Square Union"),
		"\xe2\xa8\x86\xe2\x96\x92\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLargeOperator4[] = {
	{ "nary.binomial", B_TRANSLATE_MARK("Summation over binomials"),
		"\xe2\x88\x91_k\xe2\x96\x92\xe3\x80\x96(n\xc2\xa6k)\xe3\x80\x97", kLimitUnderOver },
	{ "nary.sum0n", B_TRANSLATE_MARK("Summation from 0 to n"),
		"\xe2\x88\x91_(i=0)^n\xe2\x96\x92\xe2\xac\x9a", kLimitUnderOver },
	{ "nary.double", B_TRANSLATE_MARK("Double summation"),
		"\xe2\x88\x91_(0\xe2\x89\xa4i\xe2\x89\xa4m,0<j<n)\xe2\x96\x92"
			"P(i,j)", kLimitUnderOver },
	{ "nary.prodA", B_TRANSLATE_MARK("Product of A"),
		"\xe2\x88\x8f_(k=1)^n\xe2\x96\x92" "A_k", kLimitUnderOver },
	{ "nary.unionXY", B_TRANSLATE_MARK("Union of intersections"),
		"\xe2\x8b\x83_(n=1)^m\xe2\x96\x92\xe3\x80\x96(X_n\xe2\x88\xa9"
			"Y_n)\xe3\x80\x97", kLimitUnderOver },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kBracket0[] = {
	{ "brk.paren", B_TRANSLATE_MARK("Parentheses"),
		"(\xe2\xac\x9a)", kLimitDefault },
	{ "brk.square", B_TRANSLATE_MARK("Brackets"),
		"[\xe2\xac\x9a]", kLimitDefault },
	{ "brk.brace", B_TRANSLATE_MARK("Braces"),
		"{\xe2\xac\x9a}", kLimitDefault },
	{ "brk.angle", B_TRANSLATE_MARK("Angle Brackets"),
		"\xe2\x9f\xa8\xe2\xac\x9a\xe2\x9f\xa9", kLimitDefault },
	{ "brk.floor", B_TRANSLATE_MARK("Floor"),
		"\xe2\x8c\x8a\xe2\xac\x9a\xe2\x8c\x8b", kLimitDefault },
	{ "brk.ceil", B_TRANSLATE_MARK("Ceiling"),
		"\xe2\x8c\x88\xe2\xac\x9a\xe2\x8c\x89", kLimitDefault },
	{ "brk.abs", B_TRANSLATE_MARK("Vertical Bars"),
		"|\xe2\xac\x9a|", kLimitDefault },
	{ "brk.norm", B_TRANSLATE_MARK("Double Vertical Bars"),
		"\xe2\x80\x96\xe2\xac\x9a\xe2\x80\x96", kLimitDefault },
	{ "brk.dbl", B_TRANSLATE_MARK("Double Square Brackets"),
		"\xe2\x9f\xa6\xe2\xac\x9a\xe2\x9f\xa7", kLimitDefault },
	{ "brk.leftSquare", B_TRANSLATE_MARK("Left Bracket Twice"),
		"\xe2\x94\x9c[\xe2\xac\x9a[\xe2\x94\xa4", kLimitDefault },
	{ "brk.rightSquare", B_TRANSLATE_MARK("Right Bracket Twice"),
		"\xe2\x94\x9c]\xe2\xac\x9a]\xe2\x94\xa4", kLimitDefault },
	{ "brk.outward", B_TRANSLATE_MARK("Outward Brackets"),
		"\xe2\x94\x9c]\xe2\xac\x9a[\xe2\x94\xa4", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kBracket1[] = {
	{ "brk.parenSep", B_TRANSLATE_MARK("Parentheses with Separator"),
		"(\xe2\xac\x9a\xe2\x94\x82\xe2\xac\x9a)", kLimitDefault },
	{ "brk.braceSep", B_TRANSLATE_MARK("Braces with Separator"),
		"{\xe2\xac\x9a\xe2\x94\x82\xe2\xac\x9a}", kLimitDefault },
	{ "brk.angleSep", B_TRANSLATE_MARK("Angle Brackets with Separator"),
		"\xe2\x9f\xa8\xe2\xac\x9a\xe2\x94\x82\xe2\xac\x9a\xe2\x9f\xa9", kLimitDefault },
	{ "brk.angleSep2", B_TRANSLATE_MARK("Angle Brackets with Two Separators"),
		"\xe2\x9f\xa8\xe2\xac\x9a\xe2\x94\x82\xe2\xac\x9a\xe2\x94\x82"
			"\xe2\xac\x9a\xe2\x9f\xa9", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kBracket2[] = {
	{ "brk.leftParen", B_TRANSLATE_MARK("Single Left Parenthesis"),
		"(\xe2\xac\x9a\xe2\x94\xa4", kLimitDefault },
	{ "brk.rightParen", B_TRANSLATE_MARK("Single Right Parenthesis"),
		"\xe2\x94\x9c\xe2\xac\x9a)", kLimitDefault },
	{ "brk.leftSquareOnly", B_TRANSLATE_MARK("Single Left Bracket"),
		"[\xe2\xac\x9a\xe2\x94\xa4", kLimitDefault },
	{ "brk.rightSquareOnly", B_TRANSLATE_MARK("Single Right Bracket"),
		"\xe2\x94\x9c\xe2\xac\x9a]", kLimitDefault },
	{ "brk.leftBrace", B_TRANSLATE_MARK("Single Left Brace"),
		"{\xe2\xac\x9a\xe2\x94\xa4", kLimitDefault },
	{ "brk.rightBrace", B_TRANSLATE_MARK("Single Right Brace"),
		"\xe2\x94\x9c\xe2\xac\x9a}", kLimitDefault },
	{ "brk.leftBar", B_TRANSLATE_MARK("Single Left Bar"),
		"\xe2\x94\x9c|\xe2\xac\x9a\xe2\x94\xa4", kLimitDefault },
	{ "brk.leftAngle", B_TRANSLATE_MARK("Single Left Angle"),
		"\xe2\x9f\xa8\xe2\xac\x9a\xe2\x94\xa4", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kBracket3[] = {
	{ "brk.cases2", B_TRANSLATE_MARK("Cases (Two Conditions)"),
		"{\xe2\x96\x88(\xe2\xac\x9a@\xe2\xac\x9a)\xe2\x94\xa4", kLimitDefault },
	{ "brk.cases3", B_TRANSLATE_MARK("Cases (Three Conditions)"),
		"{\xe2\x96\x88(\xe2\xac\x9a@\xe2\xac\x9a@\xe2\xac\x9a)\xe2\x94\xa4", kLimitDefault },
	{ "brk.stack2", B_TRANSLATE_MARK("Stack Object"),
		"\xe2\x96\x88(\xe2\xac\x9a@\xe2\xac\x9a)", kLimitDefault },
	{ "brk.stack3", B_TRANSLATE_MARK("Stack Object (Three)"),
		"\xe2\x96\x88(\xe2\xac\x9a@\xe2\xac\x9a@\xe2\xac\x9a)", kLimitDefault },
	{ "brk.binom", B_TRANSLATE_MARK("Binomial Coefficient"),
		"(\xe2\xac\x9a\xc2\xa6\xe2\xac\x9a)", kLimitDefault },
	{ "brk.binomAngle", B_TRANSLATE_MARK("Binomial Coefficient with Angle Brackets"),
		"\xe2\x9f\xa8\xe2\xac\x9a\xc2\xa6\xe2\xac\x9a\xe2\x9f\xa9", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kBracket4[] = {
	{ "brk.casesAbs", B_TRANSLATE_MARK("Absolute value cases"),
		"f(x)={\xe2\x96\x88(\xe2\x88\x92x,&x<0@x,&x\xe2\x89\xa5"
			"0)\xe2\x94\xa4", kLimitDefault },
	{ "brk.nk", B_TRANSLATE_MARK("Binomial Coefficient"),
		"(n\xc2\xa6k)", kLimitDefault },
	{ "brk.nk2", B_TRANSLATE_MARK("Binomial Coefficient (angle)"),
		"\xe2\x9f\xa8n\xc2\xa6k\xe2\x9f\xa9", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFunction0[] = {
	{ "fn.sin", B_TRANSLATE_MARK("Sine Function"),
		"sin\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.cos", B_TRANSLATE_MARK("Cosine Function"),
		"cos\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.tan", B_TRANSLATE_MARK("Tangent Function"),
		"tan\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.csc", B_TRANSLATE_MARK("Cosecant Function"),
		"csc\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.sec", B_TRANSLATE_MARK("Secant Function"),
		"sec\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.cot", B_TRANSLATE_MARK("Cotangent Function"),
		"cot\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFunction1[] = {
	{ "fn.asin", B_TRANSLATE_MARK("Inverse Sine Function"),
		"sin^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acos", B_TRANSLATE_MARK("Inverse Cosine Function"),
		"cos^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.atan", B_TRANSLATE_MARK("Inverse Tangent Function"),
		"tan^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acsc", B_TRANSLATE_MARK("Inverse Cosecant Function"),
		"csc^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.asec", B_TRANSLATE_MARK("Inverse Secant Function"),
		"sec^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acot", B_TRANSLATE_MARK("Inverse Cotangent Function"),
		"cot^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFunction2[] = {
	{ "fn.sinh", B_TRANSLATE_MARK("Hyperbolic Sine Function"),
		"sinh\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.cosh", B_TRANSLATE_MARK("Hyperbolic Cosine Function"),
		"cosh\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.tanh", B_TRANSLATE_MARK("Hyperbolic Tangent Function"),
		"tanh\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.csch", B_TRANSLATE_MARK("Hyperbolic Cosecant Function"),
		"csch\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.sech", B_TRANSLATE_MARK("Hyperbolic Secant Function"),
		"sech\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.coth", B_TRANSLATE_MARK("Hyperbolic Cotangent Function"),
		"coth\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFunction3[] = {
	{ "fn.asinh", B_TRANSLATE_MARK("Inverse Hyperbolic Sine Function"),
		"sinh^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acosh", B_TRANSLATE_MARK("Inverse Hyperbolic Cosine Function"),
		"cosh^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.atanh", B_TRANSLATE_MARK("Inverse Hyperbolic Tangent Function"),
		"tanh^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acsch", B_TRANSLATE_MARK("Inverse Hyperbolic Cosecant Function"),
		"csch^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.asech", B_TRANSLATE_MARK("Inverse Hyperbolic Secant Function"),
		"sech^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "fn.acoth", B_TRANSLATE_MARK("Inverse Hyperbolic Cotangent Function"),
		"coth^(\xe2\x88\x92" "1)\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kFunction4[] = {
	{ "fn.sintheta", B_TRANSLATE_MARK("Sine theta"),
		"sin\xe2\x81\xa1\xce\xb8", kLimitDefault },
	{ "fn.cos2x", B_TRANSLATE_MARK("Cosine 2x"),
		"cos\xe2\x81\xa1" "2x", kLimitDefault },
	{ "fn.tanIdentity", B_TRANSLATE_MARK("Tangent formula"),
		"tan\xe2\x81\xa1\xce\xb8=sin\xe2\x81\xa1\xce\xb8/cos\xe2\x81\xa1"
			"\xce\xb8", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kAccent0[] = {
	{ "acc.dot", B_TRANSLATE_MARK("Dot"),
		"\xe2\xac\x9a\xcc\x87", kLimitDefault },
	{ "acc.ddot", B_TRANSLATE_MARK("Double Dot"),
		"\xe2\xac\x9a\xcc\x88", kLimitDefault },
	{ "acc.dddot", B_TRANSLATE_MARK("Triple Dot"),
		"\xe2\xac\x9a\xe2\x83\x9b", kLimitDefault },
	{ "acc.hat", B_TRANSLATE_MARK("Hat"),
		"\xe2\xac\x9a\xcc\x82", kLimitDefault },
	{ "acc.check", B_TRANSLATE_MARK("Check"),
		"\xe2\xac\x9a\xcc\x8c", kLimitDefault },
	{ "acc.acute", B_TRANSLATE_MARK("Acute"),
		"\xe2\xac\x9a\xcc\x81", kLimitDefault },
	{ "acc.grave", B_TRANSLATE_MARK("Grave"),
		"\xe2\xac\x9a\xcc\x80", kLimitDefault },
	{ "acc.breve", B_TRANSLATE_MARK("Breve"),
		"\xe2\xac\x9a\xcc\x86", kLimitDefault },
	{ "acc.tilde", B_TRANSLATE_MARK("Tilde"),
		"\xe2\xac\x9a\xcc\x83", kLimitDefault },
	{ "acc.bar", B_TRANSLATE_MARK("Bar"),
		"\xe2\xac\x9a\xcc\x85", kLimitDefault },
	{ "acc.dbar", B_TRANSLATE_MARK("Double Bar"),
		"\xe2\xac\x9a\xcc\xbf", kLimitDefault },
	{ "acc.overbrace", B_TRANSLATE_MARK("Overbrace"),
		"\xe2\x8f\x9e\xe2\xac\x9a", kLimitDefault },
	{ "acc.underbrace", B_TRANSLATE_MARK("Underbrace"),
		"\xe2\x8f\x9f\xe2\xac\x9a", kLimitDefault },
	{ "acc.braceAbove", B_TRANSLATE_MARK("Grouping Character Above"),
		"\xe2\x8f\x9e(\xe2\xac\x9a)\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "acc.braceBelow", B_TRANSLATE_MARK("Grouping Character Below"),
		"\xe2\x8f\x9f(\xe2\xac\x9a)\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "acc.leftArrow", B_TRANSLATE_MARK("Leftwards Arrow Above"),
		"\xe2\xac\x9a\xe2\x83\x96", kLimitDefault },
	{ "acc.rightArrow", B_TRANSLATE_MARK("Rightwards Arrow Above"),
		"\xe2\xac\x9a\xe2\x83\x97", kLimitDefault },
	{ "acc.bothArrow", B_TRANSLATE_MARK("Left Right Arrow Above"),
		"\xe2\xac\x9a\xe2\x83\xa1", kLimitDefault },
	{ "acc.leftHarpoon", B_TRANSLATE_MARK("Leftwards Harpoon Above"),
		"\xe2\xac\x9a\xe2\x83\x90", kLimitDefault },
	{ "acc.rightHarpoon", B_TRANSLATE_MARK("Rightwards Harpoon Above"),
		"\xe2\xac\x9a\xe2\x83\x91", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kAccent1[] = {
	{ "acc.boxed", B_TRANSLATE_MARK("Boxed Formula"),
		"\xe2\x96\xad(\xe2\xac\x9a)", kLimitDefault },
	{ "acc.boxedPythagoras", B_TRANSLATE_MARK("Boxed Formula (example)"),
		"\xe2\x96\xad(a^2=b^2+c^2)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kAccent2[] = {
	{ "acc.overbar", B_TRANSLATE_MARK("Overbar"),
		"\xc2\xaf(\xe2\xac\x9a)", kLimitDefault },
	{ "acc.underbar", B_TRANSLATE_MARK("Underbar"),
		"\xe2\x96\x81(\xe2\xac\x9a)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kAccent3[] = {
	{ "acc.vecA", B_TRANSLATE_MARK("Vector A"),
		"A\xe2\x83\x97", kLimitDefault },
	{ "acc.vecAB", B_TRANSLATE_MARK("Vector AB"),
		"(AB)\xe2\x83\xa1", kLimitDefault },
	{ "acc.xbar", B_TRANSLATE_MARK("x bar"),
		"x\xcc\x85", kLimitDefault },
	{ "acc.notAxorB", B_TRANSLATE_MARK("A xor B"),
		"\xc2\xaf(A\xe2\x8a\x95" "B)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLimitLog0[] = {
	{ "lim.logBase", B_TRANSLATE_MARK("Logarithm with Base"),
		"log_\xe2\xac\x9a\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "lim.log", B_TRANSLATE_MARK("Logarithm"),
		"log\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "lim.lim", B_TRANSLATE_MARK("Limit"),
		"lim\xe2\x94\xac\xe2\xac\x9a\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "lim.min", B_TRANSLATE_MARK("Minimum"),
		"min\xe2\x94\xac\xe2\xac\x9a\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "lim.max", B_TRANSLATE_MARK("Maximum"),
		"max\xe2\x94\xac\xe2\xac\x9a\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ "lim.ln", B_TRANSLATE_MARK("Natural Logarithm"),
		"ln\xe2\x81\xa1\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kLimitLog1[] = {
	{ "lim.e", B_TRANSLATE_MARK("Limit Example"),
		"lim\xe2\x94\xac(n\xe2\x86\x92\xe2\x88\x9e)\xe2\x81\xa1\xe3\x80\x96"
			"(1+1/n)^n\xe3\x80\x97", kLimitDefault },
	{ "lim.maxExample", B_TRANSLATE_MARK("Maximum Example"),
		"max\xe2\x94\xac(0\xe2\x89\xa4x\xe2\x89\xa4"
			"1)\xe2\x81\xa1\xe3\x80\x96xe^(\xe2\x88\x92x^2)\xe3\x80\x97", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kOperator0[] = {
	{ "op.colonEq", B_TRANSLATE_MARK("Colon Equal"),
		"\xe2\x89\x94", kLimitDefault },
	{ "op.eqeq", B_TRANSLATE_MARK("Equal Equal"),
		"==", kLimitDefault },
	{ "op.plusEq", B_TRANSLATE_MARK("Plus Equal"),
		"+=", kLimitDefault },
	{ "op.minusEq", B_TRANSLATE_MARK("Minus Equal"),
		"\xe2\x88\x92=", kLimitDefault },
	{ "op.defEq", B_TRANSLATE_MARK("Equal by Definition"),
		"\xe2\x89\x9d", kLimitDefault },
	{ "op.measured", B_TRANSLATE_MARK("Measured By"),
		"\xe2\x89\x9e", kLimitDefault },
	{ "op.delta", B_TRANSLATE_MARK("Delta Equal To"),
		"\xe2\x89\x9c", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kOperator1[] = {
	{ "op.leftArrowBelow", B_TRANSLATE_MARK("Left Arrow with Text Below"),
		"\xe2\x9f\xb5\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.rightArrowBelow", B_TRANSLATE_MARK("Right Arrow with Text Below"),
		"\xe2\x9f\xb6\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.leftArrowAbove", B_TRANSLATE_MARK("Left Arrow with Text Above"),
		"\xe2\x9f\xb5\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.rightArrowAbove", B_TRANSLATE_MARK("Right Arrow with Text Above"),
		"\xe2\x9f\xb6\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.LeftArrowBelow", B_TRANSLATE_MARK("Double Left Arrow with Text Below"),
		"\xe2\x9f\xb8\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.RightArrowBelow", B_TRANSLATE_MARK("Double Right Arrow with Text Below"),
		"\xe2\x9f\xb9\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.LeftArrowAbove", B_TRANSLATE_MARK("Double Left Arrow with Text Above"),
		"\xe2\x9f\xb8\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.RightArrowAbove", B_TRANSLATE_MARK("Double Right Arrow with Text Above"),
		"\xe2\x9f\xb9\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.bothArrowBelow", B_TRANSLATE_MARK("Left Right Arrow with Text Below"),
		"\xe2\x9f\xb7\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.bothArrowAbove", B_TRANSLATE_MARK("Left Right Arrow with Text Above"),
		"\xe2\x9f\xb7\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.BothArrowBelow", B_TRANSLATE_MARK("Double Left Right Arrow with Text Below"),
		"\xe2\x9f\xba\xe2\x94\xac\xe2\xac\x9a", kLimitDefault },
	{ "op.BothArrowAbove", B_TRANSLATE_MARK("Double Left Right Arrow with Text Above"),
		"\xe2\x9f\xba\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.colonEqAbove", B_TRANSLATE_MARK("Text over Colon Equal"),
		"\xe2\x89\x94\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ "op.eqAbove", B_TRANSLATE_MARK("Text over Equal"),
		"=\xe2\x94\xb4\xe2\xac\x9a", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kOperator2[] = {
	{ "op.yields", B_TRANSLATE_MARK("Yields"),
		"\xe2\x9f\xb6\xe2\x94\xb4(yields)", kLimitDefault },
	{ "op.deltaArrow", B_TRANSLATE_MARK("Delta over arrow"),
		"\xe2\x9f\xb6\xe2\x94\xb4\xe2\x88\x86", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kMatrix0[] = {
	{ "mat.1x2", B_TRANSLATE_MARK("1\xc3\x97" "2 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a)", kLimitDefault },
	{ "mat.2x1", B_TRANSLATE_MARK("2\xc3\x97" "1 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a@\xe2\xac\x9a)", kLimitDefault },
	{ "mat.1x3", B_TRANSLATE_MARK("1\xc3\x97" "3 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a&\xe2\xac\x9a)", kLimitDefault },
	{ "mat.3x1", B_TRANSLATE_MARK("3\xc3\x97" "1 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a@\xe2\xac\x9a@\xe2\xac\x9a)", kLimitDefault },
	{ "mat.2x2", B_TRANSLATE_MARK("2\xc3\x97" "2 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a"
			")", kLimitDefault },
	{ "mat.2x3", B_TRANSLATE_MARK("2\xc3\x97" "3 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a"
			"&\xe2\xac\x9a&\xe2\xac\x9a)", kLimitDefault },
	{ "mat.3x2", B_TRANSLATE_MARK("3\xc3\x97" "2 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a"
			"@\xe2\xac\x9a&\xe2\xac\x9a)", kLimitDefault },
	{ "mat.3x3", B_TRANSLATE_MARK("3\xc3\x97" "3 Empty Matrix"),
		"\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a"
			"&\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a&\xe2\xac\x9a"
			")", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kMatrix1[] = {
	{ "mat.cdots", B_TRANSLATE_MARK("Midline Dots"),
		"\xe2\x8b\xaf", kLimitDefault },
	{ "mat.ldots", B_TRANSLATE_MARK("Baseline Dots"),
		"\xe2\x80\xa6", kLimitDefault },
	{ "mat.vdots", B_TRANSLATE_MARK("Vertical Dots"),
		"\xe2\x8b\xae", kLimitDefault },
	{ "mat.ddots", B_TRANSLATE_MARK("Diagonal Dots"),
		"\xe2\x8b\xb1", kLimitDefault },
	{ "mat.adots", B_TRANSLATE_MARK("Up Diagonal Dots"),
		"\xe2\x8b\xb0", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kMatrix2[] = {
	{ "mat.id2", B_TRANSLATE_MARK("2\xc3\x97" "2 Identity Matrix"),
		"\xe2\x96\xa0(1&0@0&1)", kLimitDefault },
	{ "mat.id2zeros", B_TRANSLATE_MARK("2\xc3\x97" "2 Identity Matrix (sparse)"),
		"\xe2\x96\xa0(1&\xe2\xac\x9a@\xe2\xac\x9a&1)", kLimitDefault },
	{ "mat.id3", B_TRANSLATE_MARK("3\xc3\x97" "3 Identity Matrix"),
		"\xe2\x96\xa0(1&0&0@0&1&0@0&0&1)", kLimitDefault },
	{ "mat.id3zeros", B_TRANSLATE_MARK("3\xc3\x97" "3 Identity Matrix (sparse)"),
		"\xe2\x96\xa0(1&\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&1&\xe2\xac\x9a"
			"@\xe2\xac\x9a&\xe2\xac\x9a&1)", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kMatrix3[] = {
	{ "mat.paren", B_TRANSLATE_MARK("2\xc3\x97" "2 Matrix in Parentheses"),
		"(\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a"
			"))", kLimitDefault },
	{ "mat.square", B_TRANSLATE_MARK("2\xc3\x97" "2 Matrix in Brackets"),
		"[\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a"
			")]", kLimitDefault },
	{ "mat.det", B_TRANSLATE_MARK("2\xc3\x97" "2 Determinant"),
		"|\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a&\xe2\xac\x9a"
			")|", kLimitDefault },
	{ "mat.norm", B_TRANSLATE_MARK("2\xc3\x97" "2 Matrix in Double Bars"),
		"\xe2\x80\x96\xe2\x96\xa0(\xe2\xac\x9a&\xe2\xac\x9a@\xe2\xac\x9a"
			"&\xe2\xac\x9a)\xe2\x80\x96", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationTemplate kMatrix4[] = {
	{ "mat.sparse", B_TRANSLATE_MARK("n\xc3\x97n Matrix"),
		"(\xe2\x96\xa0(a_11&\xe2\x8b\xaf&a_(1n)@\xe2\x8b\xae&\xe2\x8b\xb1"
			"&\xe2\x8b\xae@a_(m1)&\xe2\x8b\xaf&a_(mn)))", kLimitDefault },
	{ "mat.identityN", B_TRANSLATE_MARK("n\xc3\x97n Identity Matrix"),
		"[\xe2\x96\xa0(1&0&\xe2\x8b\xaf&0@0&1&\xe2\x8b\xaf&0@\xe2\x8b\xae"
			"&\xe2\x8b\xae&\xe2\x8b\xb1&\xe2\x8b\xae@0&0&\xe2\x8b\xaf&"
			"1)]", kLimitDefault },
	{ NULL, NULL, NULL, kLimitDefault }
};

static const EquationSection kFractionSections[] = {
	{ B_TRANSLATE_MARK("Fraction"), kFraction0 },
	{ B_TRANSLATE_MARK("Common Fractions"), kFraction1 },
	{ NULL, NULL }
};

static const EquationSection kScriptSections[] = {
	{ B_TRANSLATE_MARK("Subscripts and Superscripts"), kScript0 },
	{ B_TRANSLATE_MARK("Common Subscripts and Superscripts"), kScript1 },
	{ NULL, NULL }
};

static const EquationSection kRadicalSections[] = {
	{ B_TRANSLATE_MARK("Radicals"), kRadical0 },
	{ B_TRANSLATE_MARK("Common Radicals"), kRadical1 },
	{ NULL, NULL }
};

static const EquationSection kIntegralSections[] = {
	{ B_TRANSLATE_MARK("Integrals"), kIntegral0 },
	{ B_TRANSLATE_MARK("Contour Integrals"), kIntegral1 },
	{ B_TRANSLATE_MARK("Differentials"), kIntegral2 },
	{ NULL, NULL }
};

static const EquationSection kLargeOperatorSections[] = {
	{ B_TRANSLATE_MARK("Summations"), kLargeOperator0 },
	{ B_TRANSLATE_MARK("Products and Coproducts"), kLargeOperator1 },
	{ B_TRANSLATE_MARK("Unions and Intersections"), kLargeOperator2 },
	{ B_TRANSLATE_MARK("Other Large Operators"), kLargeOperator3 },
	{ B_TRANSLATE_MARK("Common Large Operators"), kLargeOperator4 },
	{ NULL, NULL }
};

static const EquationSection kBracketSections[] = {
	{ B_TRANSLATE_MARK("Brackets"), kBracket0 },
	{ B_TRANSLATE_MARK("Brackets with Separators"), kBracket1 },
	{ B_TRANSLATE_MARK("Single Brackets"), kBracket2 },
	{ B_TRANSLATE_MARK("Cases and Stacks"), kBracket3 },
	{ B_TRANSLATE_MARK("Common Brackets"), kBracket4 },
	{ NULL, NULL }
};

static const EquationSection kFunctionSections[] = {
	{ B_TRANSLATE_MARK("Trigonometric Functions"), kFunction0 },
	{ B_TRANSLATE_MARK("Inverse Functions"), kFunction1 },
	{ B_TRANSLATE_MARK("Hyperbolic Functions"), kFunction2 },
	{ B_TRANSLATE_MARK("Inverse Hyperbolic Functions"), kFunction3 },
	{ B_TRANSLATE_MARK("Common Functions"), kFunction4 },
	{ NULL, NULL }
};

static const EquationSection kAccentSections[] = {
	{ B_TRANSLATE_MARK("Accents"), kAccent0 },
	{ B_TRANSLATE_MARK("Boxed Formulas"), kAccent1 },
	{ B_TRANSLATE_MARK("Overbars and Underbars"), kAccent2 },
	{ B_TRANSLATE_MARK("Common Accent Objects"), kAccent3 },
	{ NULL, NULL }
};

static const EquationSection kLimitLogSections[] = {
	{ B_TRANSLATE_MARK("Functions"), kLimitLog0 },
	{ B_TRANSLATE_MARK("Common Functions"), kLimitLog1 },
	{ NULL, NULL }
};

static const EquationSection kOperatorSections[] = {
	{ B_TRANSLATE_MARK("Common Operators"), kOperator0 },
	{ B_TRANSLATE_MARK("Operator Structures"), kOperator1 },
	{ B_TRANSLATE_MARK("Common Operator Structures"), kOperator2 },
	{ NULL, NULL }
};

static const EquationSection kMatrixSections[] = {
	{ B_TRANSLATE_MARK("Empty Matrices"), kMatrix0 },
	{ B_TRANSLATE_MARK("Dots"), kMatrix1 },
	{ B_TRANSLATE_MARK("Identity Matrices"), kMatrix2 },
	{ B_TRANSLATE_MARK("Matrices with Brackets"), kMatrix3 },
	{ B_TRANSLATE_MARK("Sparse Matrices"), kMatrix4 },
	{ NULL, NULL }
};

static const EquationGallery kStructures[] = {
	{ "fraction", B_TRANSLATE_MARK("Fraction"), kFractionSections },
	{ "script", B_TRANSLATE_MARK("Script"), kScriptSections },
	{ "radical", B_TRANSLATE_MARK("Radical"), kRadicalSections },
	{ "integral", B_TRANSLATE_MARK("Integral"), kIntegralSections },
	{ "largeOperator", B_TRANSLATE_MARK("Large Operator"), kLargeOperatorSections },
	{ "bracket", B_TRANSLATE_MARK("Bracket"), kBracketSections },
	{ "function", B_TRANSLATE_MARK("Function"), kFunctionSections },
	{ "accent", B_TRANSLATE_MARK("Accent"), kAccentSections },
	{ "limitLog", B_TRANSLATE_MARK("Limit and Log"), kLimitLogSections },
	{ "operator", B_TRANSLATE_MARK("Operator"), kOperatorSections },
	{ "matrix", B_TRANSLATE_MARK("Matrix"), kMatrixSections },
	{ NULL, NULL, NULL }
};

static const EquationSymbolSet kSymbolSets[] = {
	{ B_TRANSLATE_MARK("Basic Math"),
		"\xc2\xb1\xe2\x88\x9e=\xe2\x89\xa0~\xc3\x97\xc3\xb7!\xe2\x88\x9d"
			"<\xe2\x89\xaa>\xe2\x89\xab\xe2\x89\xa4\xe2\x89\xa5\xe2\x88\x93"
			"\xe2\x89\x85\xe2\x89\x88\xe2\x89\xa1\xe2\x88\x80\xe2\x88\x81"
			"\xe2\x88\x82\xe2\x88\x9a\xe2\x88\x9b\xe2\x88\x9c\xe2\x88\xaa"
			"\xe2\x88\xa9\xe2\x88\x85%\xc2\xb0\xe2\x84\x89\xe2\x84\x83"
			"\xe2\x88\x86\xe2\x88\x87\xe2\x88\x83\xe2\x88\x84\xe2\x88\x88"
			"\xe2\x88\x8b\xe2\x86\x90\xe2\x86\x91\xe2\x86\x92\xe2\x86\x93"
			"\xe2\x86\x94\xe2\x88\xb4+\xe2\x88\x92\xc2\xac\xce\xb1\xce\xb2"
			"\xce\xb3\xce\xb4\xce\xb5\xcf\xb5\xce\xb8\xcf\x91\xce\xbc\xcf\x80"
			"\xcf\x81\xcf\x83\xcf\x84\xcf\x86\xcf\x89\xcf\x89\xe2\x88\x97"
			"\xe2\x88\x99\xe2\x8b\xae\xe2\x8b\xaf\xe2\x8b\xb0\xe2\x8b\xb1"
			"\xe2\x84\xb5\xe2\x84\xb6\xe2\x88\x8e" },
	{ B_TRANSLATE_MARK("Greek Letters"),
		"\xce\xb1\xce\xb2\xce\xb3\xce\xb4\xce\xb5\xcf\xb5\xce\xb6\xce\xb7"
			"\xce\xb8\xcf\x91\xce\xb9\xce\xba\xce\xbb\xce\xbc\xce\xbd\xce\xbe"
			"\xce\xbf\xcf\x80\xcf\x96\xcf\x81\xcf\xb1\xcf\x83\xcf\x82\xcf\x84"
			"\xcf\x85\xcf\x86\xcf\x95\xcf\x87\xcf\x88\xcf\x89\xce\x91\xce\x92"
			"\xce\x93\xce\x94\xce\x95\xce\x96\xce\x97\xce\x98\xce\x99\xce\x9a"
			"\xce\x9b\xce\x9c\xce\x9d\xce\x9e\xce\x9f\xce\xa0\xce\xa1\xce\xa3"
			"\xce\xa4\xce\xa5\xce\xa6\xce\xa7\xce\xa8\xce\xa9" },
	{ B_TRANSLATE_MARK("Letter-Like Symbols"),
		"\xe2\x88\x80\xe2\x88\x81\xe2\x84\x82\xe2\x88\x82\xc3\xb0\xe2\x84\x87"
			"\xcf\x9d\xe2\x84\xb1\xe2\x84\x8a\xe2\x84\x8b\xe2\x84\x8c\xe2\x84\x8d"
			"\xe2\x84\x8e\xe2\x84\x8f\xc4\xb1\xe2\x84\x91\xc8\xb7\xe2\x84\x92"
			"\xe2\x84\x93\xe2\x84\x95\xe2\x84\x98\xe2\x84\x99\xe2\x84\x9a"
			"\xe2\x84\x9b\xe2\x84\x9c\xe2\x84\x9d\xe2\x84\xa4\xe2\x84\xa7"
			"\xc3\x85\xe2\x84\xac\xe2\x84\xad\xe2\x84\xb0\xe2\x84\xaf\xe2\x84\xb3"
			"\xe2\x84\xb4\xe2\x84\xb5\xe2\x84\xb6\xe2\x84\xb7\xe2\x84\xb8"
			"\xe2\x85\x85\xe2\x85\x86\xe2\x85\x87\xe2\x85\x88\xe2\x85\x89" },
	{ B_TRANSLATE_MARK("Operators"),
		"+\xe2\x88\x92\xc3\xb7\xc3\x97\xc2\xb1\xe2\x88\x93\xe2\x88\x9d"
			"\xe2\x88\x95\xe2\x88\x97\xe2\x88\x98\xe2\x88\x99\xe2\x88\x9a"
			"\xe2\x88\x9b\xe2\x88\x9c\xe2\x88\xa9\xe2\x88\xaa\xe2\x8a\x8e"
			"\xe2\x8a\x93\xe2\x8a\x94\xe2\x88\xa7\xe2\x88\xa8\xe2\x8a\x95"
			"\xe2\x8a\x96\xe2\x8a\x97\xe2\x8a\x98\xe2\x8a\x99\xe2\x8a\x9a"
			"\xe2\x8a\x9b\xe2\x8a\x9e\xe2\x8a\x9f\xe2\x8a\xa0\xe2\x8a\xa1"
			"\xe2\x8b\x84\xe2\x8b\x85\xe2\x8b\x86\xe2\x8b\x89\xe2\x8b\x8a"
			"\xe2\x88\x94\xe2\x88\xb8\xe2\x88\x96\xe2\x89\x80=\xe2\x89\xa0"
			"<>\xe2\x89\xa4\xe2\x89\xa5\xe2\x89\xae\xe2\x89\xb0\xe2\x89\xaf"
			"\xe2\x89\xb1\xe2\x89\xa1\xe2\x88\xbc\xe2\x89\x83\xe2\x89\x88"
			"\xe2\x89\x85\xe2\x89\xa2\xe2\x89\x84\xe2\x89\x89\xe2\x89\x87"
			"\xe2\x88\x9d\xe2\x89\xaa\xe2\x89\xab\xe2\x88\x88\xe2\x88\x8b"
			"\xe2\x88\x89\xe2\x8a\x82\xe2\x8a\x83\xe2\x8a\x86\xe2\x8a\x87"
			"\xe2\x89\xba\xe2\x89\xbb\xe2\x89\xbc\xe2\x89\xbd\xe2\x8a\x8f"
			"\xe2\x8a\x90\xe2\x8a\x91\xe2\x8a\x92\xe2\x88\xa5\xe2\x8a\xa5"
			"\xe2\x8a\xa2\xe2\x8a\xa3\xe2\x8b\x88\xe2\x89\x8d\xe2\x88\xb4"
			"\xe2\x88\xb5\xe2\x88\xb7\xe2\x89\x90\xe2\x89\x91\xe2\x89\x92"
			"\xe2\x89\x93\xe2\x89\x94\xe2\x89\x95\xe2\x89\x96\xe2\x89\x97"
			"\xe2\x89\x9c\xe2\x89\x9d\xe2\x89\x9e\xe2\x89\x9f\xe2\x88\x91"
			"\xe2\x88\xab\xe2\x88\xac\xe2\x88\xad\xe2\x88\xae\xe2\x88\xaf"
			"\xe2\x88\xb0\xe2\x88\x8f\xe2\x88\x90\xe2\x8b\x82\xe2\x8b\x83"
			"\xe2\x8b\x80\xe2\x8b\x81\xe2\xa8\x80\xe2\xa8\x81\xe2\xa8\x82"
			"\xe2\xa8\x84\xe2\xa8\x86" },
	{ B_TRANSLATE_MARK("Arrows"),
		"\xe2\x86\x90\xe2\x86\x92\xe2\x86\x91\xe2\x86\x93\xe2\x86\x94"
			"\xe2\x86\x95\xe2\x87\x90\xe2\x87\x92\xe2\x87\x91\xe2\x87\x93"
			"\xe2\x87\x94\xe2\x87\x95\xe2\x9f\xb5\xe2\x9f\xb6\xe2\x9f\xb7"
			"\xe2\x9f\xb8\xe2\x9f\xb9\xe2\x9f\xba\xe2\x86\xa6\xe2\x9f\xbc"
			"\xe2\x86\xa9\xe2\x86\xaa\xe2\x86\xbc\xe2\x86\xbd\xe2\x87\x80"
			"\xe2\x87\x81\xe2\x86\xbf\xe2\x86\xbe\xe2\x87\x83\xe2\x87\x82"
			"\xe2\x87\x8b\xe2\x87\x8c\xe2\x87\x84\xe2\x87\x86\xe2\x87\x87"
			"\xe2\x87\x89\xe2\x87\x88\xe2\x87\x8a\xe2\x86\x96\xe2\x86\x97"
			"\xe2\x86\x98\xe2\x86\x99\xe2\x86\xb6\xe2\x86\xb7\xe2\x86\xba"
			"\xe2\x86\xbb\xe2\x8a\xb8\xe2\x86\x9c\xe2\x86\x9d\xe2\x86\x9e"
			"\xe2\x86\xa0\xe2\x86\xa2\xe2\x86\xa3\xe2\x86\xab\xe2\x86\xac"
			"\xe2\x86\xad\xe2\x87\x9a\xe2\x87\x9b\xe2\x86\xb0\xe2\x86\xb1"
			"\xe2\x87\x9d" },
	{ B_TRANSLATE_MARK("Negated Relations"),
		"\xe2\x89\xa0\xe2\x89\xae\xe2\x89\xaf\xe2\x89\xb0\xe2\x89\xb1"
			"\xe2\x89\xa2\xe2\x89\x81\xe2\x89\x84\xe2\x89\x89\xe2\x89\x87"
			"\xe2\x89\xad\xe2\x89\xa8\xe2\x89\xa9\xe2\x8a\x80\xe2\x8a\x81"
			"\xe2\x8b\xa0\xe2\x8b\xa1\xe2\x88\x89\xe2\x88\x8c\xe2\x8a\x84"
			"\xe2\x8a\x85\xe2\x8a\x88\xe2\x8a\x89\xe2\x8a\x8a\xe2\x8a\x8b"
			"\xe2\x8b\xa2\xe2\x8b\xa3\xe2\x8b\xa6\xe2\x8b\xa7\xe2\x8b\xa8"
			"\xe2\x8b\xa9\xe2\x8b\xaa\xe2\x8b\xab\xe2\x8b\xac\xe2\x8b\xad"
			"\xe2\x88\xa4\xe2\x88\xa6\xe2\x8a\xac\xe2\x8a\xad\xe2\x8a\xae"
			"\xe2\x8a\xaf\xe2\x88\x84" },
	{ B_TRANSLATE_MARK("Scripts"),
		"\xf0\x9d\x92\x9c\xe2\x84\xac\xf0\x9d\x92\x9e\xf0\x9d\x92\x9f"
			"\xe2\x84\xb0\xe2\x84\xb1\xf0\x9d\x92\xa2\xe2\x84\x8b\xe2\x84\x90"
			"\xf0\x9d\x92\xa5\xf0\x9d\x92\xa6\xe2\x84\x92\xe2\x84\xb3\xf0\x9d\x92\xa9"
			"\xf0\x9d\x92\xaa\xf0\x9d\x92\xab\xf0\x9d\x92\xac\xe2\x84\x9b"
			"\xf0\x9d\x92\xae\xf0\x9d\x92\xaf\xf0\x9d\x92\xb0\xf0\x9d\x92\xb1"
			"\xf0\x9d\x92\xb2\xf0\x9d\x92\xb3\xf0\x9d\x92\xb4\xf0\x9d\x92\xb5"
			"\xf0\x9d\x92\xb6\xf0\x9d\x92\xb7\xf0\x9d\x92\xb8\xf0\x9d\x92\xb9"
			"\xe2\x84\xaf\xf0\x9d\x92\xbb\xe2\x84\x8a\xf0\x9d\x92\xbd\xf0\x9d\x92\xbe"
			"\xf0\x9d\x92\xbf\xf0\x9d\x93\x80\xf0\x9d\x93\x81\xf0\x9d\x93\x82"
			"\xf0\x9d\x93\x83\xe2\x84\xb4\xf0\x9d\x93\x85\xf0\x9d\x93\x86"
			"\xf0\x9d\x93\x87\xf0\x9d\x93\x88\xf0\x9d\x93\x89\xf0\x9d\x93\x8a"
			"\xf0\x9d\x93\x8b\xf0\x9d\x93\x8c\xf0\x9d\x93\x8d\xf0\x9d\x93\x8e"
			"\xf0\x9d\x93\x8f\xf0\x9d\x94\x84\xf0\x9d\x94\x85\xe2\x84\xad"
			"\xf0\x9d\x94\x87\xf0\x9d\x94\x88\xf0\x9d\x94\x89\xf0\x9d\x94\x8a"
			"\xe2\x84\x8c\xe2\x84\x91\xf0\x9d\x94\x8d\xf0\x9d\x94\x8e\xf0\x9d\x94\x8f"
			"\xf0\x9d\x94\x90\xf0\x9d\x94\x91\xf0\x9d\x94\x92\xf0\x9d\x94\x93"
			"\xf0\x9d\x94\x94\xe2\x84\x9c\xf0\x9d\x94\x96\xf0\x9d\x94\x97"
			"\xf0\x9d\x94\x98\xf0\x9d\x94\x99\xf0\x9d\x94\x9a\xf0\x9d\x94\x9b"
			"\xf0\x9d\x94\x9c\xe2\x84\xa8\xf0\x9d\x94\xb8\xf0\x9d\x94\xb9"
			"\xe2\x84\x82\xf0\x9d\x94\xbb\xf0\x9d\x94\xbc\xf0\x9d\x94\xbd"
			"\xf0\x9d\x94\xbe\xe2\x84\x8d\xf0\x9d\x95\x80\xf0\x9d\x95\x81"
			"\xf0\x9d\x95\x82\xf0\x9d\x95\x83\xf0\x9d\x95\x84\xe2\x84\x95"
			"\xf0\x9d\x95\x86\xe2\x84\x99\xe2\x84\x9a\xe2\x84\x9d\xf0\x9d\x95\x8a"
			"\xf0\x9d\x95\x8b\xf0\x9d\x95\x8c\xf0\x9d\x95\x8d\xf0\x9d\x95\x8e"
			"\xf0\x9d\x95\x8f\xf0\x9d\x95\x90\xe2\x84\xa4" },
	{ B_TRANSLATE_MARK("Geometry"),
		"\xe2\x88\x9f\xe2\x88\xa0\xe2\x88\xa1\xe2\x88\xa2\xe2\x8a\xbe"
			"\xe2\x8a\xbf\xe2\x8b\x95\xe2\x8a\xa5\xe2\x88\xa4\xe2\x88\xa5"
			"\xe2\x88\xa6\xe2\x88\xb6\xe2\x88\xb7\xe2\x88\xb4\xe2\x88\xb5"
			"\xe2\x88\x8e\xe2\x96\xb3\xe2\x96\xad\xe2\x96\xb1\xe2\x97\x8b"
			"\xe2\x97\x8a\xe2\x96\xa1\xe2\x97\x87\xe2\x8a\xa1\xe2\x8a\x99" },
	{ NULL, NULL }
};

static const EquationBuiltIn kBuiltIns[] = {
	{ "pythagoras", B_TRANSLATE_MARK("Sides of a right triangle"),
		"a^2+b^2=c^2" },
	{ "area", B_TRANSLATE_MARK("Circle area from its radius"),
		"A=\xcf\x80r^2" },
	{ "quadratic", B_TRANSLATE_MARK("Roots of ax\xc2\xb2+bx+c"),
		"x=(\xe2\x88\x92"
			"b\xc2\xb1\xe2\x88\x9a(b^2\xe2\x88\x92"
			"4ac))/2a" },
	{ "binomial", B_TRANSLATE_MARK("Binomial expansion of (x+a)\xe2\x81\xbf"),
		"(x+a)^n=\xe2\x88\x91_(k=0)^n\xe2\x96\x92\xe3\x80\x96(n\xc2\xa6"
			"k) x^k a^(n\xe2\x88\x92k)\xe3\x80\x97" },
	{ "expansion", B_TRANSLATE_MARK("Power series of (1+x)\xe2\x81\xbf"),
		"(1+x)^n=1+nx/1!+(n(n\xe2\x88\x92" "1)x^2)/2!+\xe2\x8b\xaf" },
	{ "euler", B_TRANSLATE_MARK("Euler's identity"),
		"e^(i\xcf\x80)+1=0" },
	{ "derivative", B_TRANSLATE_MARK("Derivative as a limit"),
		"f'(x)=lim\xe2\x94\xac(h\xe2\x86\x92"
			"0)\xe2\x81\xa1\xe3\x80\x96(f(x+h)\xe2\x88\x92"
			"f(x))/h\xe3\x80\x97" },
	{ "taylor", B_TRANSLATE_MARK("Exponential series"),
		"e^x=1+x/1!+x^2/2!+x^3/3!+\xe2\x8b\xaf,  \xe2\x88\x92\xe2\x88\x9e"
			"<x<\xe2\x88\x9e" },
	{ "gaussian", B_TRANSLATE_MARK("Integral of e^(\xe2\x88\x92x\xc2\xb2)"),
		"\xe2\x88\xab_(\xe2\x88\x92\xe2\x88\x9e)^\xe2\x88\x9e\xe2\x96\x92"
			"e^(\xe2\x88\x92x^2) dx=\xe2\x88\x9a\xcf\x80" },
	{ "fourier", B_TRANSLATE_MARK("Sine and cosine series of f(x)"),
		"f(x)=a_0+\xe2\x88\x91_(n=1)^\xe2\x88\x9e\xe2\x96\x92\xe3\x80\x96"
			"(a_n cos\xe2\x81\xa1\xe3\x80\x96n\xcf\x80x/L\xe3\x80\x97+"
			"b_n sin\xe2\x81\xa1\xe3\x80\x96n\xcf\x80x/L\xe3\x80\x97)\xe3\x80\x97" },
	{ "trig1", B_TRANSLATE_MARK("Sum or difference of sines"),
		"sin\xe2\x81\xa1\xce\xb1\xc2\xb1sin\xe2\x81\xa1\xce\xb2=2 "
			"sin\xe2\x81\xa1\xe3\x80\x96"
			"1/2(\xce\xb1\xc2\xb1\xce\xb2)\xe3\x80\x97 cos\xe2\x81\xa1"
			"\xe3\x80\x96"
			"1/2(\xce\xb1\xe2\x88\x93\xce\xb2)\xe3\x80\x97" },
	{ "trig2", B_TRANSLATE_MARK("Sum of cosines"),
		"cos\xe2\x81\xa1\xce\xb1+cos\xe2\x81\xa1\xce\xb2=2 cos\xe2\x81\xa1"
			"\xe3\x80\x96"
			"1/2(\xce\xb1+\xce\xb2)\xe3\x80\x97 cos\xe2\x81\xa1\xe3\x80\x96"
			"1/2(\xce\xb1\xe2\x88\x92\xce\xb2)\xe3\x80\x97" },
	{ "normal", B_TRANSLATE_MARK("Normal probability density"),
		"f(x)=1/(\xcf\x83\xe2\x88\x9a(2\xcf\x80)) e^(\xe2\x88\x92("
			"x\xe2\x88\x92\xce\xbc)^2/(2\xcf\x83^2))" },
	{ "bayes", B_TRANSLATE_MARK("Bayes' rule"),
		"P(A|B)=(P(B|A)P(A))/P(B)" },
	{ NULL, NULL, NULL }
};

// The labels of EquationTree::StructureActions(), for the catalog.
static const char* kActionLabels[] = {
	B_TRANSLATE_MARK("Add Subscript"),
	B_TRANSLATE_MARK("Add Superscript"),
	B_TRANSLATE_MARK("Change Limit Location to Subscript-Superscript"),
	B_TRANSLATE_MARK("Change Limit Location to Under-Over"),
	B_TRANSLATE_MARK("Change to Linear Fraction"),
	B_TRANSLATE_MARK("Change to Overbar"),
	B_TRANSLATE_MARK("Change to Skewed Fraction"),
	B_TRANSLATE_MARK("Change to Stacked Fraction"),
	B_TRANSLATE_MARK("Change to Underbar"),
	B_TRANSLATE_MARK("Delete Argument"),
	B_TRANSLATE_MARK("Delete Column"),
	B_TRANSLATE_MARK("Delete Equation"),
	B_TRANSLATE_MARK("Delete Row"),
	B_TRANSLATE_MARK("Don't Grow with Argument"),
	B_TRANSLATE_MARK("Don't Stretch Brackets"),
	B_TRANSLATE_MARK("Grow with Argument"),
	B_TRANSLATE_MARK("Hide Degree"),
	B_TRANSLATE_MARK("Hide Lower Limit"),
	B_TRANSLATE_MARK("Hide Upper Limit"),
	B_TRANSLATE_MARK("Insert Argument After"),
	B_TRANSLATE_MARK("Insert Column After"),
	B_TRANSLATE_MARK("Insert Column Before"),
	B_TRANSLATE_MARK("Insert Equation After"),
	B_TRANSLATE_MARK("Insert Equation Before"),
	B_TRANSLATE_MARK("Insert Row Above"),
	B_TRANSLATE_MARK("Insert Row Below"),
	B_TRANSLATE_MARK("Move Character Above"),
	B_TRANSLATE_MARK("Move Character Below"),
	B_TRANSLATE_MARK("Remove Accent"),
	B_TRANSLATE_MARK("Remove Brackets"),
	B_TRANSLATE_MARK("Remove Fraction Bar"),
	B_TRANSLATE_MARK("Remove Fraction"),
	B_TRANSLATE_MARK("Remove Matrix"),
	B_TRANSLATE_MARK("Remove Operator"),
	B_TRANSLATE_MARK("Remove Radical"),
	B_TRANSLATE_MARK("Remove Scripts"),
	B_TRANSLATE_MARK("Remove Structure"),
	B_TRANSLATE_MARK("Remove Subscript"),
	B_TRANSLATE_MARK("Remove Superscript"),
	B_TRANSLATE_MARK("Show Degree"),
	B_TRANSLATE_MARK("Show Lower Limit"),
	B_TRANSLATE_MARK("Show Upper Limit"),
	B_TRANSLATE_MARK("Stretch Brackets"),
	NULL
};


const EquationGallery*
EquationStructures()
{
	return kStructures;
}


const EquationSymbolSet*
EquationSymbolSets()
{
	return kSymbolSets;
}


const EquationBuiltIn*
EquationBuiltIns()
{
	return kBuiltIns;
}


const EquationTemplate*
FindEquationTemplate(const char* id)
{
	if (id == NULL)
		return NULL;
	for (const EquationGallery* gallery = kStructures; gallery->id != NULL;
			gallery++) {
		for (const EquationSection* section = gallery->sections;
				section->label != NULL; section++) {
			for (const EquationTemplate* item = section->templates;
					item->id != NULL; item++) {
				if (strcmp(item->id, id) == 0)
					return item;
			}
		}
	}
	return NULL;
}


Arg
TemplateNodes(const EquationTemplate& item)
{
	Arg nodes = ParseLinear(FromUTF8(item.linear));
	if (item.limits != kLimitDefault)
		SetLimits(nodes, item.limits);
	return nodes;
}


const char*
EquationText(const char* label)
{
	(void)kActionLabels;
	return B_TRANSLATE_NOCOLLECT(label);
}


}	// namespace Writan
