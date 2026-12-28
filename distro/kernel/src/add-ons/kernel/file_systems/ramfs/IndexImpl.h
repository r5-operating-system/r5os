/*
 * Copyright 2007, Ingo Weinhold, ingo_weinhold@gmx.de.
 * All rights reserved. Distributed under the terms of the MIT license.
 */
#ifndef INDEX_IMPL_H
#define INDEX_IMPL_H

#include "Index.h"
#include "Node.h"

// AbstractIndexEntryIterator
class AbstractIndexEntryIterator {
public:
	AbstractIndexEntryIterator();
	virtual ~AbstractIndexEntryIterator();

	virtual Entry *GetCurrent() = 0;
	virtual Entry *GetCurrent(uint8 *buffer, size_t *keyLength) = 0;
	virtual Entry *GetPrevious() = 0;
	virtual Entry *GetNext() = 0;
};


// NodeEntryIterator
template<typename NodeIterator>
class NodeEntryIterator : public AbstractIndexEntryIterator {
public:
	NodeEntryIterator();
	virtual ~NodeEntryIterator();

	void Unset();

	virtual Entry *GetCurrent();
	virtual Entry *GetCurrent(uint8 *buffer, size_t *keyLength) = 0;
	virtual Entry *GetPrevious();
	virtual Entry *GetNext();

	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	// The index calls these for each of its open iterators, before the entry
	// or the node goes away. What was next becomes the current entry.
	void EntryRemoved(Entry* entry);
	void NodeRemoved(Node* node);
	// SPDX-SnippetEnd

	Node *GetCurrentNode() const			{ return fNode; }

protected:
	NodeIterator	fIterator;
	Node			*fNode;
	Entry			*fEntry;
	bool			fInitialized;
};

// constructor
template<typename NodeIterator>
NodeEntryIterator<NodeIterator>::NodeEntryIterator()
	: AbstractIndexEntryIterator(),
	  fIterator(),
	  fNode(NULL),
	  fEntry(NULL),
	  fInitialized(false)
{
}

// destructor
template<typename NodeIterator>
NodeEntryIterator<NodeIterator>::~NodeEntryIterator()
{
}

// Unset
template<typename NodeIterator>
void
NodeEntryIterator<NodeIterator>::Unset()
{
	fNode = NULL;
	fEntry = NULL;
	fInitialized = false;
}

// GetCurrent
template<typename NodeIterator>
Entry *
NodeEntryIterator<NodeIterator>::GetCurrent()
{
	return fEntry;
}

// GetPrevious
template<typename NodeIterator>
Entry *
NodeEntryIterator<NodeIterator>::GetPrevious()
{
	return NULL;	// backwards iteration not implemented
}

// GetNext
template<typename NodeIterator>
Entry *
NodeEntryIterator<NodeIterator>::GetNext()
{
	// SPDX-SnippetBegin
	// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
	// SPDX-License-Identifier: MIT
	if (!fInitialized || !fNode)
		return NULL;
	if (fEntry)
		fEntry = fNode->GetNextReferrer(fEntry);
	while (fNode && !fEntry) {
		fNode = NULL;
		if (Node **nodeP = fIterator.GetNext()) {
			fNode = *nodeP;
			fEntry = fNode->GetFirstReferrer();
		}
	}
	// SPDX-SnippetEnd
	return fEntry;
}

// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
// EntryRemoved
template<typename NodeIterator>
void
NodeEntryIterator<NodeIterator>::EntryRemoved(Entry* entry)
{
	if (fEntry == entry)
		NodeEntryIterator::GetNext();
}

// NodeRemoved
template<typename NodeIterator>
void
NodeEntryIterator<NodeIterator>::NodeRemoved(Node* node)
{
	if (fNode == node) {
		fEntry = NULL;
		NodeEntryIterator::GetNext();
	}
}
// SPDX-SnippetEnd

#endif	// INDEX_IMPL_H
