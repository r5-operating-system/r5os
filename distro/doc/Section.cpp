/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Section.h>

#include <Message.h>

#include <document/Block.h>
#include <document/DocumentLimits.h>
#include <document/Flow.h>

#include <algorithm>
#include <new>


namespace BDocumentKit {


struct BSection::Data {
	page_setup				setup;
	BFlow					body;
	BFlow					header;
	BFlow					footer;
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
	fData->body = other.fData->body;
	fData->header = other.fData->header;
	fData->footer = other.fData->footer;
}


BSection::~BSection()
{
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
	return fData->body.CountBlocks();
}


BBlock*
BSection::BlockAt(int32 index) const
{
	return fData->body.BlockAt(index);
}


status_t
BSection::AddBlock(BBlock* block, int32 index)
{
	return fData->body.AddBlock(block, index);
}


BBlock*
BSection::RemoveBlock(int32 index)
{
	return fData->body.RemoveBlock(index);
}


BFlow*
BSection::Flow(int32 flow) const
{
	switch (flow) {
		case B_BODY_FLOW:
			return &fData->body;
		case B_HEADER_FLOW:
			return &fData->header;
		case B_FOOTER_FLOW:
			return &fData->footer;
	}
	return NULL;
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
	if (status == B_OK && s.first_page_number != 0)
		status = page.AddInt32("first number", s.first_page_number);
	if (status == B_OK && s.flags != 0)
		status = page.AddInt32("flags", (int32)s.flags);
	// Version 3: only more than one column.
	if (status == B_OK && s.columns > 1) {
		status = page.AddInt32("columns", s.columns);
		if (status == B_OK)
			status = page.AddFloat("column spacing", s.column_spacing);
	}
	if (status == B_OK)
		status = archive->AddMessage("page", &page);
	if (status == B_OK)
		status = fData->body.Archive(archive);
	// Version 2: only a header or footer with something in it.
	if (status == B_OK && !fData->header.IsEmpty()) {
		BMessage header;
		status = fData->header.Archive(&header);
		if (status == B_OK)
			status = archive->AddMessage("header", &header);
	}
	if (status == B_OK && !fData->footer.IsEmpty()) {
		BMessage footer;
		status = fData->footer.Archive(&footer);
		if (status == B_OK)
			status = archive->AddMessage("footer", &footer);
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
		s.top_margin = finite_or(page.GetFloat("top", s.top_margin),
			0, 14400, s.top_margin);
		s.left_margin = finite_or(page.GetFloat("left", s.left_margin),
			0, 14400, s.left_margin);
		s.bottom_margin = finite_or(page.GetFloat("bottom", s.bottom_margin),
			0, 14400, s.bottom_margin);
		s.right_margin = finite_or(page.GetFloat("right", s.right_margin),
			0, 14400, s.right_margin);
		s.first_page_number = page.GetInt32("first number", 0);
		if (s.first_page_number < 0 || s.first_page_number > 100000)
			s.first_page_number = 0;
		s.flags = (uint32)page.GetInt32("flags", 0)
			& (B_PAGE_HEADER | B_PAGE_FOOTER);
		s.columns = std::max<int32>(1, std::min<int32>(4,
			page.GetInt32("columns", 1)));
		s.column_spacing = finite_or(page.GetFloat("column spacing",
			s.column_spacing), 0, 144, s.column_spacing);
	}
	if (!finite_in(s.width, 72, 14400) || !finite_in(s.height, 72, 14400))
		default_page_setup(&s, false);
	fData->setup = s;

	fData->body.SetTo(archive);
	BMessage flow;
	if (archive->FindMessage("header", &flow) == B_OK)
		fData->header.SetTo(&flow);
	else
		fData->header.MakeEmpty();
	if (archive->FindMessage("footer", &flow) == B_OK)
		fData->footer.SetTo(&flow);
	else
		fData->footer.MakeEmpty();
	return B_OK;
}


}	// namespace BDocumentKit
