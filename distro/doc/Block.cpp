/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/Block.h>

#include <Message.h>

#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/ShapeBlock.h>
#include <document/Table.h>

#include <new>


namespace BDocumentKit {


// A block of a kind this library does not know (a table or an image from a
// newer writer): kept as it was read, written back unchanged.
class UnknownBlock : public BBlock {
public:
	UnknownBlock(const BMessage& archive)
		:
		BBlock(B_UNKNOWN_BLOCK),
		fArchive(archive)
	{
	}

	virtual BBlock* Clone() const
	{
		return new(std::nothrow) UnknownBlock(fArchive);
	}

	virtual status_t Archive(BMessage* archive) const
	{
		*archive = fArchive;
		return B_OK;
	}

private:
	BMessage	fArchive;
};


BBlock::BBlock(block_kind kind)
	:
	fKind(kind)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BBlock::~BBlock()
{
}


block_kind
BBlock::Kind() const
{
	return fKind;
}


/*static*/ BBlock*
BBlock::Instantiate(const BMessage* archive)
{
	if (archive == NULL)
		return NULL;
	int32 kind;
	if (archive->FindInt32("r5:kind", &kind) != B_OK)
		return NULL;
	if (kind == B_PARAGRAPH_BLOCK) {
		character_attributes text;
		default_character_attributes(&text);
		BParagraph* paragraph = new(std::nothrow) BParagraph(text);
		if (paragraph != NULL && paragraph->SetTo(archive) != B_OK) {
			delete paragraph;
			return NULL;
		}
		return paragraph;
	}
	if (kind == B_TABLE_BLOCK) {
		character_attributes text;
		default_character_attributes(&text);
		BTable* table = new(std::nothrow) BTable(1, 1, 72, text);
		if (table != NULL && (table->InitCheck() != B_OK
				|| table->SetTo(archive) != B_OK)) {
			delete table;
			return NULL;
		}
		return table;
	}
	if (kind == B_IMAGE_BLOCK) {
		BImageBlock* image = new(std::nothrow) BImageBlock;
		if (image != NULL && image->SetTo(archive) != B_OK) {
			delete image;
			return NULL;
		}
		return image;
	}
	if (kind == B_SHAPE_BLOCK) {
		character_attributes text;
		default_character_attributes(&text);
		BShapeBlock* shape = new(std::nothrow) BShapeBlock(B_SHAPE_RECTANGLE,
			text);
		if (shape != NULL && (shape->InitCheck() != B_OK
				|| shape->SetTo(archive) != B_OK)) {
			delete shape;
			return NULL;
		}
		return shape;
	}
	if (kind == B_CHART_BLOCK) {
		BChartBlock* chart = new(std::nothrow) BChartBlock;
		if (chart != NULL && (chart->InitCheck() != B_OK
				|| chart->SetTo(archive) != B_OK)) {
			delete chart;
			return NULL;
		}
		return chart;
	}
	if (kind == B_CONTENTS_BLOCK) {
		BContentsBlock* contents = new(std::nothrow) BContentsBlock;
		if (contents != NULL && contents->SetTo(archive) != B_OK) {
			delete contents;
			return NULL;
		}
		return contents;
	}
	return new(std::nothrow) UnknownBlock(*archive);
}


int32
count_block_flows(const BBlock* block)
{
	if (block == NULL)
		return 0;
	if (block->Kind() == B_TABLE_BLOCK)
		return static_cast<const BTable*>(block)->CountCells();
	if (block->Kind() == B_SHAPE_BLOCK) {
		const BShapeBlock* shape = static_cast<const BShapeBlock*>(block);
		return shape->ShapeKind() == B_SHAPE_TEXT_BOX && shape->Flow() != NULL
			? 1 : 0;
	}
	return 0;
}


BFlow*
block_flow_at(const BBlock* block, int32 index)
{
	if (index < 0 || index >= count_block_flows(block))
		return NULL;
	if (block->Kind() == B_TABLE_BLOCK)
		return static_cast<const BTable*>(block)->CellAt(index);
	return static_cast<const BShapeBlock*>(block)->Flow();
}


void BBlock::_ReservedBlock1() {}
void BBlock::_ReservedBlock2() {}
void BBlock::_ReservedBlock3() {}
void BBlock::_ReservedBlock4() {}


}	// namespace BDocumentKit
