/* Stack - a template stack class (plus some handy methods)
 *
 * Copyright 2001-2005, Axel Dörfler, axeld@pinc-software.de.
 * This file may be used under the terms of the MIT License.
 */
#ifndef _FSSH_STACK_H
#define _FSSH_STACK_H

/*
 * R5 changes in this file are MIT, like the original work. They are wrapped
 * in SPDX-Snippet markers. The copyright and license notice above still cover
 * the original work.
 */


#include "fssh_defs.h"
#include "fssh_errors.h"


namespace FSShell {


template<class T> class Stack {
	public:
		Stack()
			:
			fArray(NULL),
			fUsed(0),
			fMax(0)
		{
		}

		~Stack()
		{
			free(fArray);
		}

		bool IsEmpty() const
		{
			return fUsed == 0;
		}

		void MakeEmpty()
		{
			// could also free the memory
			fUsed = 0;
		}

		fssh_status_t Push(T value)
		{
			// SPDX-SnippetBegin
			// SPDX-License-Identifier: MIT
			// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
			// fMax only grows with the array: a push after one that failed
			// would otherwise write past the end.
			if (fUsed >= fMax) {
				int32_t newMax = fMax + 16;
				// T is often a pointer, and its size is what is meant.
				// NOLINTNEXTLINE(bugprone-sizeof-expression)
				T* newArray = (T*)realloc(fArray, newMax * sizeof(T));
				if (newArray == NULL)
					return FSSH_B_NO_MEMORY;

				fArray = newArray;
				fMax = newMax;
			}
			// SPDX-SnippetEnd
			fArray[fUsed++] = value;
			return FSSH_B_OK;
		}

		bool Pop(T *value)
		{
			if (fUsed == 0)
				return false;

			*value = fArray[--fUsed];
			return true;
		}

		T *Array()
		{
			return fArray;
		}

		int32_t CountItems() const
		{
			return fUsed;
		}

	private:
		T		*fArray;
		int32_t	fUsed;
		int32_t	fMax;
};

}	// namespace FSShell

using FSShell::Stack;


#endif	/* _FSSH_STACK_H */
