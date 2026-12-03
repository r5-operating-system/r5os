/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/ContentsBlock.h>

#include <Message.h>
#include <String.h>

#include <algorithm>
#include <new>


namespace BDocumentKit {


void
default_contents_format(contents_format* format)
{
	*format = contents_format();
	format->levels = 3;
	format->flags = B_CONTENTS_PAGE_NUMBERS | B_CONTENTS_DOT_LEADERS
		| B_CONTENTS_LINKS;
}


struct BContentsBlock::Private {
	BString				title;
	contents_format		format;

	Private()
	{
		default_contents_format(&format);
	}
};


BContentsBlock::BContentsBlock()
	:
	BBlock(B_CONTENTS_BLOCK),
	fData(new(std::nothrow) Private)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BContentsBlock::BContentsBlock(const BContentsBlock& other)
	:
	BBlock(B_CONTENTS_BLOCK),
	fData(new(std::nothrow) Private)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData != NULL && other.fData != NULL)
		*fData = *other.fData;
}


BContentsBlock::~BContentsBlock()
{
	delete fData;
}


const char*
BContentsBlock::Title() const
{
	return fData != NULL ? fData->title.String() : "";
}


void
BContentsBlock::SetTitle(const char* title)
{
	if (fData != NULL)
		fData->title = title;
}


const contents_format&
BContentsBlock::Format() const
{
	static contents_format sEmpty;
	return fData != NULL ? fData->format : sEmpty;
}


void
BContentsBlock::SetFormat(const contents_format& format)
{
	if (fData == NULL)
		return;
	fData->format = format;
	fData->format.levels = std::max<int32>(1, std::min<int32>(3,
		format.levels));
	fData->format.flags &= B_CONTENTS_PAGE_NUMBERS | B_CONTENTS_DOT_LEADERS
		| B_CONTENTS_LINKS;
}


BBlock*
BContentsBlock::Clone() const
{
	BContentsBlock* copy = new(std::nothrow) BContentsBlock(*this);
	if (copy != NULL && copy->fData == NULL) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BContentsBlock::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	status_t status = archive->AddInt32("r5:kind", B_CONTENTS_BLOCK);
	if (status == B_OK && !fData->title.IsEmpty())
		status = archive->AddString("title", fData->title);
	if (status == B_OK)
		status = archive->AddInt32("levels", fData->format.levels);
	if (status == B_OK)
		status = archive->AddInt32("flags", (int32)fData->format.flags);
	return status;
}


status_t
BContentsBlock::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL
		|| archive->GetInt32("r5:kind", 0) != B_CONTENTS_BLOCK)
		return B_BAD_VALUE;
	contents_format format;
	default_contents_format(&format);
	format.levels = archive->GetInt32("levels", format.levels);
	format.flags = (uint32)archive->GetInt32("flags", (int32)format.flags);
	SetFormat(format);
	fData->title = archive->GetString("title", "");
	return B_OK;
}


}	// namespace BDocumentKit
