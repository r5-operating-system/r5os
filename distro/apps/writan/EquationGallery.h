/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * SPDX-SnippetBegin
 * SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
 * SPDX-License-Identifier: MIT
 * Ported from WordCraft crates/engine/src/math_gallery.rs at
 * 2d9790c3743bd565f8708f85b448b69c93a739bd (MIT).
 * SPDX-SnippetEnd
 */
#ifndef WRITAN_EQUATION_GALLERY_H
#define WRITAN_EQUATION_GALLERY_H


// The galleries of the Equation tab (round 8): structure templates in
// linear format (U+2B1A marks an empty argument), symbol sets and
// ready-made equations. Every list ends with an entry of NULLs.

#include "EquationEdit.h"


namespace Writan {


struct EquationTemplate {
	const char*		id;
	const char*		label;
	const char*		linear;		// UTF-8
	int				limits;		// EquationTree::LimitPlace
};


struct EquationSection {
	const char*		label;
	const EquationTemplate* templates;
};


struct EquationGallery {
	const char*		id;
	const char*		label;
	const EquationSection* sections;
};


struct EquationSymbolSet {
	const char*		label;
	const char*		symbols;	// UTF-8
};


struct EquationBuiltIn {
	const char*		id;
	const char*		label;
	const char*		linear;
};


const EquationGallery*		EquationStructures();
const EquationSymbolSet*	EquationSymbolSets();
const EquationBuiltIn*		EquationBuiltIns();

const EquationTemplate*		FindEquationTemplate(const char* id);
// The nodes of a template, its limits placed.
BDocumentKit::EquationTree::Arg	TemplateNodes(
								const EquationTemplate& item);

// A label of these lists, or of EquationTree::StructureActions(), in the
// language of the program.
const char*					EquationText(const char* label);


}	// namespace Writan


#endif	// WRITAN_EQUATION_GALLERY_H
