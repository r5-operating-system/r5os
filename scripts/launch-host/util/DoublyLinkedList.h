/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
/* Host stand-in for scripts/test-launch-log.cpp: only what Log.cpp uses. */
#pragma once

#include <stddef.h>

template<typename Element>
class DoublyLinkedListLinkImpl {
public:
	Element* fPrevious = NULL;
	Element* fNext = NULL;
};


template<typename Element>
class DoublyLinkedList {
public:
	class Iterator {
	public:
		Iterator(Element* next) : fNext(next) {}
		bool HasNext() const { return fNext != NULL; }
		Element* Next()
		{
			Element* current = fNext;
			fNext = current->fNext;
			return current;
		}

	private:
		Element* fNext;
	};

	Iterator GetIterator() const { return Iterator(fFirst); }
	Element* First() const { return fFirst; }

	void Add(Element* element)
	{
		element->fPrevious = fLast;
		element->fNext = NULL;
		(fLast != NULL ? fLast->fNext : fFirst) = element;
		fLast = element;
	}

	void Remove(Element* element)
	{
		(element->fPrevious != NULL
			? element->fPrevious->fNext : fFirst) = element->fNext;
		(element->fNext != NULL
			? element->fNext->fPrevious : fLast) = element->fPrevious;
	}

private:
	Element* fFirst = NULL;
	Element* fLast = NULL;
};
