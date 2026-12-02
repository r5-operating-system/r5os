/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Section.h>

#include <Message.h>

#include <document/Block.h>

#include <new>
#include <vector>


namespace BDocumentKit {


struct BSection::Data {
	page_setup				setup;
	std::vector<BBlock*>	blocks;
};


BSection::BSection(const page_setup& setup)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData != NULL)
		fData->setup = setup;
}


BSection::BSection(const BSection& other)
	:
	fData(new(std::nothrow) Data)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL)
		return;
	fData->setup = other.fData->setup;
	for (size_t i = 0; i < other.fData->blocks.size(); i++) {
		BBlock* block = other.fData->blocks[i]->Clone();
		if (block != NULL)
			fData->blocks.push_back(block);
	}
}


BSection::~BSection()
{
	if (fData != NULL) {
		for (size_t i = 0; i < fData->blocks.size(); i++)
			delete fData->blocks[i];
	}
	delete fData;
}


const page_setup&
BSection::PageSetup() const
{
	return fData->setup;
}


void
BSection::SetPageSetup(const page_setup& setup)
{
	fData->setup = setup;
}


int32
BSection::CountBlocks() const
{
	return (int32)fData->blocks.size();
}


BBlock*
BSection::BlockAt(int32 index) const
{
	if (index < 0 || index >= CountBlocks())
		return NULL;
	return fData->blocks[index];
}


status_t
BSection::AddBlock(BBlock* block, int32 index)
{
	if (block == NULL)
		return B_BAD_VALUE;
	if (index < 0 || index > CountBlocks())
		index = CountBlocks();
	fData->blocks.insert(fData->blocks.begin() + index, block);
	return B_OK;
}


BBlock*
BSection::RemoveBlock(int32 index)
{
	if (index < 0 || index >= CountBlocks())
		return NULL;
	BBlock* block = fData->blocks[index];
	fData->blocks.erase(fData->blocks.begin() + index);
	return block;
}


status_t
BSection::Archive(BMessage* archive) const
{
	const page_setup& s = fData->setup;
	BMessage page;
	status_t status = page.AddFloat("width", s.width);
	if (status == B_OK)
		status = page.AddFloat("height", s.height);
	if (status == B_OK)
		status = page.AddInt32("orientation", s.orientation);
	if (status == B_OK)
		status = page.AddFloat("top", s.top_margin);
	if (status == B_OK)
		status = page.AddFloat("left", s.left_margin);
	if (status == B_OK)
		status = page.AddFloat("bottom", s.bottom_margin);
	if (status == B_OK)
		status = page.AddFloat("right", s.right_margin);
	if (status == B_OK)
		status = archive->AddMessage("page", &page);
	for (size_t i = 0; status == B_OK && i < fData->blocks.size(); i++) {
		BMessage block;
		status = fData->blocks[i]->Archive(&block);
		if (status == B_OK)
			status = archive->AddMessage("block", &block);
	}
	return status;
}


status_t
BSection::SetTo(const BMessage* archive)
{
	if (archive == NULL)
		return B_BAD_VALUE;
	page_setup s;
	default_page_setup(&s, false);
	BMessage page;
	if (archive->FindMessage("page", &page) == B_OK) {
		s.width = page.GetFloat("width", s.width);
		s.height = page.GetFloat("height", s.height);
		s.orientation = page.GetInt32("orientation", s.orientation);
		s.top_margin = page.GetFloat("top", s.top_margin);
		s.left_margin = page.GetFloat("left", s.left_margin);
		s.bottom_margin = page.GetFloat("bottom", s.bottom_margin);
		s.right_margin = page.GetFloat("right", s.right_margin);
	}
	if (s.width < 72 || s.height < 72 || s.width > 14400 || s.height > 14400)
		default_page_setup(&s, false);
	fData->setup = s;

	for (size_t i = 0; i < fData->blocks.size(); i++)
		delete fData->blocks[i];
	fData->blocks.clear();
	BMessage item;
	for (int32 i = 0; archive->FindMessage("block", i, &item) == B_OK; i++) {
		BBlock* block = BBlock::Instantiate(&item);
		if (block != NULL)
			fData->blocks.push_back(block);
	}
	return B_OK;
}


}	// namespace BDocumentKit
