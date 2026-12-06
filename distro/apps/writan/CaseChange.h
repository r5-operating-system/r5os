/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Format, Change case: Word's five cases on the paragraphs of a fragment,
 * in the language of each run (ICU), keeping the look of every run.
 */
#ifndef WRITAN_CASE_CHANGE_H
#define WRITAN_CASE_CHANGE_H


#include <SupportDefs.h>

#include <document/Document.h>


enum writan_case {
	WRITAN_CASE_SENTENCE	= 0,	// Sentence case.
	WRITAN_CASE_LOWER		= 1,	// lowercase
	WRITAN_CASE_UPPER		= 2,	// UPPERCASE
	WRITAN_CASE_WORDS		= 3,	// Capitalize Each Word
	WRITAN_CASE_TOGGLE		= 4		// tOGGLE cASE
};


// Changes the case of every paragraph of `fragment`, in table cells and
// text boxes too. `language` is the document's, for runs that
// name none. Fields (a run of U+FFFC) are left as they are.
void	writan_change_case(BDocumentKit::BDocument& fragment, int32 kind,
			const char* language);


#endif	// WRITAN_CASE_CHANGE_H
