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
	BFlow					headerFirst;
	BFlow					footerFirst;
	BFlow					headerEven;
	BFlow					footerEven;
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
	// Review 3.11: a copy of a section without memory is an empty one.
	if (other.fData == NULL) {
		default_page_setup(&fData->setup, false);
		return;
	}
	fData->setup = other.fData->setup;
	fData->body = other.fData->body;
	fData->header = other.fData->header;
	fData->footer = other.fData->footer;
	fData->headerFirst = other.fData->headerFirst;
	fData->footerFirst = other.fData->footerFirst;
	fData->headerEven = other.fData->headerEven;
	fData->footerEven = other.fData->footerEven;
}


BSection::~BSection()
{
	delete fData;
}


const page_setup&
BSection::PageSetup() const
{
	if (fData == NULL) {
		static const page_setup sDefault = []() {
			page_setup s;
			default_page_setup(&s, false);
			return s;
		}();
		return sDefault;
	}
	return fData->setup;
}


void
BSection::SetPageSetup(const page_setup& setup)
{
	// As SetTo() reads it: a translator gives what its file says.
	page_setup s = setup;
	if (s.orientation != B_PAGE_PORTRAIT && s.orientation != B_PAGE_LANDSCAPE)
		s.orientation = B_PAGE_PORTRAIT;
	s.top_margin = finite_or(s.top_margin, 0, 14400, 72);
	s.left_margin = finite_or(s.left_margin, 0, 14400, 72);
	s.bottom_margin = finite_or(s.bottom_margin, 0, 14400, 72);
	s.right_margin = finite_or(s.right_margin, 0, 14400, 72);
	if (s.first_page_number < 0 || s.first_page_number > 100000)
		s.first_page_number = 0;
	s.columns = std::max<int32>(1, std::min<int32>(4, s.columns));
	s.column_spacing = finite_or(s.column_spacing, 0, 144, 36);
	if (!finite_in(s.width, 72, 14400) || !finite_in(s.height, 72, 14400)) {
		page_setup defaults;
		default_page_setup(&defaults, false);
		s.width = defaults.width;
		s.height = defaults.height;
	}
	// Room for the text between the margins.
	if (s.left_margin + s.right_margin > s.width - 36)
		s.left_margin = s.right_margin = 36;
	if (s.top_margin + s.bottom_margin > s.height - 36)
		s.top_margin = s.bottom_margin = 36;
	if (fData != NULL)
		fData->setup = s;
}


int32
BSection::CountBlocks() const
{
	return fData != NULL ? fData->body.CountBlocks() : 0;
}


BBlock*
BSection::BlockAt(int32 index) const
{
	return fData != NULL ? fData->body.BlockAt(index) : NULL;
}


status_t
BSection::AddBlock(BBlock* block, int32 index)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	return fData->body.AddBlock(block, index);
}


BBlock*
BSection::RemoveBlock(int32 index)
{
	return fData != NULL ? fData->body.RemoveBlock(index) : NULL;
}


BFlow*
BSection::Flow(int32 flow) const
{
	if (fData == NULL)
		return NULL;
	switch (flow) {
		case B_BODY_FLOW:
			return &fData->body;
		case B_HEADER_FLOW:
			return &fData->header;
		case B_FOOTER_FLOW:
			return &fData->footer;
		case B_HEADER_FIRST_FLOW:
			return &fData->headerFirst;
		case B_FOOTER_FIRST_FLOW:
			return &fData->footerFirst;
		case B_HEADER_EVEN_FLOW:
			return &fData->headerEven;
		case B_FOOTER_EVEN_FLOW:
			return &fData->footerEven;
	}
	return NULL;
}


status_t
BSection::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL)
		return B_BAD_VALUE;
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
	// Version 5: the first page, and the even pages.
	if (status == B_OK && !fData->headerFirst.IsEmpty()) {
		BMessage header;
		status = fData->headerFirst.Archive(&header);
		if (status == B_OK)
			status = archive->AddMessage("header first", &header);
	}
	if (status == B_OK && !fData->footerFirst.IsEmpty()) {
		BMessage footer;
		status = fData->footerFirst.Archive(&footer);
		if (status == B_OK)
			status = archive->AddMessage("footer first", &footer);
	}
	if (status == B_OK && !fData->headerEven.IsEmpty()) {
		BMessage header;
		status = fData->headerEven.Archive(&header);
		if (status == B_OK)
			status = archive->AddMessage("header even", &header);
	}
	if (status == B_OK && !fData->footerEven.IsEmpty()) {
		BMessage footer;
		status = fData->footerEven.Archive(&footer);
		if (status == B_OK)
			status = archive->AddMessage("footer even", &footer);
	}
	return status;
}


status_t
BSection::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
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
			& (B_PAGE_HEADER | B_PAGE_FOOTER | B_PAGE_TITLE | B_PAGE_EVEN);
		s.columns = std::max<int32>(1, std::min<int32>(4,
			page.GetInt32("columns", 1)));
		s.column_spacing = finite_or(page.GetFloat("column spacing",
			s.column_spacing), 0, 144, s.column_spacing);
	}
	if (!finite_in(s.width, 72, 14400) || !finite_in(s.height, 72, 14400))
		default_page_setup(&s, false);
	// Review 2.15: the margins and orientation as SetPageSetup() checks
	// them, so the text keeps room on the page.
	SetPageSetup(s);

	// Review 2.15: a flow that cannot be read makes the section fail.
	status_t status = fData->body.SetTo(archive);
	struct Part {
		const char*	name;
		BFlow*		flow;
	} parts[] = {
		{ "header", &fData->header },
		{ "footer", &fData->footer },
		{ "header first", &fData->headerFirst },
		{ "footer first", &fData->footerFirst },
		{ "header even", &fData->headerEven },
		{ "footer even", &fData->footerEven },
	};
	BMessage flow;
	for (size_t i = 0; status == B_OK && i < sizeof(parts) / sizeof(parts[0]);
			i++) {
		if (archive->FindMessage(parts[i].name, &flow) == B_OK)
			status = parts[i].flow->SetTo(&flow);
		else
			parts[i].flow->MakeEmpty();
	}
	// Review 4.6: B_PAGE_HEADER and B_PAGE_FOOTER turn every header or
	// footer of the section on or off. A file from before, with only a
	// first or even page one, keeps showing it.
	page_setup& setup = fData->setup;
	if (status == B_OK && (setup.flags & B_PAGE_TITLE) != 0) {
		if (!fData->headerFirst.IsEmpty())
			setup.flags |= B_PAGE_HEADER;
		if (!fData->footerFirst.IsEmpty())
			setup.flags |= B_PAGE_FOOTER;
	}
	if (status == B_OK && (setup.flags & B_PAGE_EVEN) != 0) {
		if (!fData->headerEven.IsEmpty())
			setup.flags |= B_PAGE_HEADER;
		if (!fData->footerEven.IsEmpty())
			setup.flags |= B_PAGE_FOOTER;
	}
	return status;
}



status_t
BSection::InitCheck() const
{
	return fData != NULL ? B_OK : B_NO_MEMORY;
}


}	// namespace BDocumentKit
