/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Flow.h>

#include <Message.h>

#include <document/Block.h>
#include <document/DocumentLimits.h>
#include <document/Paragraph.h>

#include <new>
#include <vector>


namespace BDocumentKit {


struct BFlow::Data {
	std::vector<BBlock*>	blocks;
};


BFlow::BFlow()
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BFlow::BFlow(const BFlow& other)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	*this = other;
}


BFlow::~BFlow()
{
	if (fData != NULL)
		MakeEmpty();
	delete fData;
}


BFlow&
BFlow::operator=(const BFlow& other)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (this == &other || fData == NULL || other.fData == NULL)
			return *this;
		MakeEmpty();
		for (size_t i = 0; i < other.fData->blocks.size(); i++) {
			BBlock* block = other.fData->blocks[i]->Clone();
			if (block != NULL)
				fData->blocks.push_back(block);
		}
		return *this;
	} catch (const std::bad_alloc&) {
		return *this;
	}
}


int32
BFlow::CountBlocks() const
{
	return fData != NULL ? (int32)fData->blocks.size() : 0;
}


BBlock*
BFlow::BlockAt(int32 index) const
{
	if (index < 0 || index >= CountBlocks())
		return NULL;
	return fData->blocks[index];
}


status_t
BFlow::AddBlock(BBlock* block, int32 index)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (block == NULL || fData == NULL)
			return B_BAD_VALUE;
		if (index < 0 || index > CountBlocks())
			index = CountBlocks();
		fData->blocks.insert(fData->blocks.begin() + index, block);
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


BBlock*
BFlow::RemoveBlock(int32 index)
{
	if (index < 0 || index >= CountBlocks())
		return NULL;
	BBlock* block = fData->blocks[index];
	fData->blocks.erase(fData->blocks.begin() + index);
	return block;
}


void
BFlow::MakeEmpty()
{
	if (fData == NULL)
		return;
	for (size_t i = 0; i < fData->blocks.size(); i++)
		delete fData->blocks[i];
	fData->blocks.clear();
}


bool
BFlow::IsEmpty() const
{
	for (int32 i = 0; i < CountBlocks(); i++) {
		BBlock* block = BlockAt(i);
		if (block->Kind() != B_PARAGRAPH_BLOCK
			|| static_cast<BParagraph*>(block)->Length() > 0)
			return false;
	}
	return true;
}


status_t
BFlow::Archive(BMessage* archive) const
{
	status_t status = B_OK;
	for (int32 i = 0; status == B_OK && i < CountBlocks(); i++) {
		BMessage block;
		status = BlockAt(i)->Archive(&block);
		if (status == B_OK)
			status = archive->AddMessage("block", &block);
	}
	return status;
}


namespace {

// How deep SetTo is on this thread. A table cell and a text box call it
// again. A hostile file of nested tables stops here instead of in the stack.
thread_local int32 sFlowDepth = 0;


struct FlowDepth {
	bool entered;

	FlowDepth()
		:
		entered(false)
	{
		if (sFlowDepth >= kMaxFlowDepth)
			return;
		sFlowDepth++;
		entered = true;
	}

	~FlowDepth()
	{
		if (entered)
			sFlowDepth--;
	}
};

}	// namespace


status_t
BFlow::SetTo(const BMessage* archive)
{
	// Review 6.1: out of memory does not leave the library as an exception.
	try {
		if (fData == NULL)
			return B_NO_MEMORY;
		if (archive == NULL)
			return B_BAD_VALUE;
		FlowDepth depth;
		if (!depth.entered)
			return B_BAD_DATA;
		MakeEmpty();
		BMessage item;
		for (int32 i = 0; archive->FindMessage("block", i, &item) == B_OK; i++) {
			BBlock* block = BBlock::Instantiate(&item);
			if (block != NULL)
				fData->blocks.push_back(block);
		}
		return B_OK;
	} catch (const std::bad_alloc&) {
		return B_NO_MEMORY;
	}
}


}	// namespace BDocumentKit
