/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/ShapeBlock.h>

#include <Message.h>
#include <String.h>

#include <document/Flow.h>
#include <document/Paragraph.h>

#include <algorithm>
#include <new>


namespace BDocumentKit {


void
default_shape_format(shape_kind kind, shape_format* format)
{
	*format = shape_format();
	format->width = kind == B_SHAPE_TEXT_BOX ? 216 : 144;
	format->height = kind == B_SHAPE_LINE || kind == B_SHAPE_ARROW ? 36
		: kind == B_SHAPE_TEXT_BOX ? 72 : 96;
	format->line_color = make_color(0x33, 0x33, 0x33, 255);
	format->fill_color = kind == B_SHAPE_RECTANGLE || kind == B_SHAPE_ELLIPSE
		? make_color(0xdc, 0xe8, 0xf6, 255) : make_color(255, 255, 255, 0);
	format->line_width = 1;
	format->alignment = B_PARAGRAPH_ALIGN_LEFT;
	format->flags = 0;
}


struct BShapeBlock::Private {
	shape_kind		kind;
	shape_format	format;
	BFlow			flow;
	BString			altText;
};


static void
ensure_paragraph(BFlow& flow, const character_attributes& text)
{
	if (flow.CountBlocks() > 0)
		return;
	BParagraph* paragraph = new(std::nothrow) BParagraph(text);
	if (paragraph != NULL && flow.AddBlock(paragraph) != B_OK)
		delete paragraph;
}


static rgb_color
archived_color(const BMessage* archive, const char* name, rgb_color fallback)
{
	int32 value;
	if (archive->FindInt32(name, &value) != B_OK)
		return fallback;
	return make_color((value >> 24) & 0xff, (value >> 16) & 0xff,
		(value >> 8) & 0xff, value & 0xff);
}


static int32
packed_color(rgb_color color)
{
	return (int32)(((uint32)color.red << 24) | ((uint32)color.green << 16)
		| ((uint32)color.blue << 8) | color.alpha);
}


BShapeBlock::BShapeBlock(shape_kind kind, const character_attributes& text)
	:
	BBlock(B_SHAPE_BLOCK),
	fData(new(std::nothrow) Private)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (fData == NULL)
		return;
	if (kind < B_SHAPE_RECTANGLE || kind > B_SHAPE_TEXT_BOX)
		kind = B_SHAPE_RECTANGLE;
	fData->kind = kind;
	default_shape_format(kind, &fData->format);
	ensure_paragraph(fData->flow, text);
	if (fData->flow.CountBlocks() == 0) {
		delete fData;
		fData = NULL;
	}
}


BShapeBlock::BShapeBlock(const BShapeBlock& other)
	:
	BBlock(B_SHAPE_BLOCK),
	fData(NULL)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (other.fData == NULL)
		return;
	fData = new(std::nothrow) Private;
	if (fData == NULL)
		return;
	fData->kind = other.fData->kind;
	fData->format = other.fData->format;
	fData->flow = other.fData->flow;
	fData->altText = other.fData->altText;
	if (fData->flow.CountBlocks() != other.fData->flow.CountBlocks()) {
		delete fData;
		fData = NULL;
	}
}


BShapeBlock::~BShapeBlock()
{
	delete fData;
}


status_t
BShapeBlock::InitCheck() const
{
	return fData != NULL ? B_OK : B_NO_MEMORY;
}


shape_kind
BShapeBlock::ShapeKind() const
{
	return fData != NULL ? fData->kind : B_SHAPE_RECTANGLE;
}


void
BShapeBlock::SetShapeKind(shape_kind kind)
{
	if (fData != NULL && kind >= B_SHAPE_RECTANGLE
		&& kind <= B_SHAPE_TEXT_BOX)
		fData->kind = kind;
}


const shape_format&
BShapeBlock::Format() const
{
	static shape_format sEmpty;
	return fData != NULL ? fData->format : sEmpty;
}


void
BShapeBlock::SetFormat(const shape_format& format)
{
	if (fData == NULL)
		return;
	shape_format f = format;
	f.width = std::max(4.0f, std::min(14400.0f, f.width));
	f.height = std::max(4.0f, std::min(14400.0f, f.height));
	f.line_width = std::max(0.0f, std::min(72.0f, f.line_width));
	if (f.alignment < B_PARAGRAPH_ALIGN_LEFT
		|| f.alignment > B_PARAGRAPH_ALIGN_JUSTIFY)
		f.alignment = B_PARAGRAPH_ALIGN_LEFT;
	f.flags &= B_SHAPE_FLIP_LINE;
	fData->format = f;
}


BFlow*
BShapeBlock::Flow() const
{
	return fData != NULL ? &fData->flow : NULL;
}


const char*
BShapeBlock::AltText() const
{
	return fData != NULL ? fData->altText.String() : "";
}


void
BShapeBlock::SetAltText(const char* text)
{
	if (fData != NULL)
		fData->altText = text != NULL ? text : "";
}


BBlock*
BShapeBlock::Clone() const
{
	BShapeBlock* copy = new(std::nothrow) BShapeBlock(*this);
	if (copy != NULL && copy->InitCheck() != B_OK) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BShapeBlock::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	const shape_format& f = fData->format;
	status_t status = archive->AddInt32("r5:kind", B_SHAPE_BLOCK);
	if (status == B_OK)
		status = archive->AddInt32("shape", fData->kind);
	if (status == B_OK)
		status = archive->AddFloat("width", f.width);
	if (status == B_OK)
		status = archive->AddFloat("height", f.height);
	if (status == B_OK)
		status = archive->AddInt32("line color", packed_color(f.line_color));
	if (status == B_OK)
		status = archive->AddInt32("fill color", packed_color(f.fill_color));
	if (status == B_OK)
		status = archive->AddFloat("line width", f.line_width);
	if (status == B_OK && f.alignment != B_PARAGRAPH_ALIGN_LEFT)
		status = archive->AddInt32("align", f.alignment);
	if (status == B_OK && f.flags != 0)
		status = archive->AddInt32("flags", (int32)f.flags);
	if (status == B_OK && fData->kind == B_SHAPE_TEXT_BOX) {
		BMessage flow;
		status = fData->flow.Archive(&flow);
		if (status == B_OK)
			status = archive->AddMessage("text", &flow);
	}
	if (status == B_OK && !fData->altText.IsEmpty())
		status = archive->AddString("alt", fData->altText);
	return status;
}


status_t
BShapeBlock::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL
		|| archive->GetInt32("r5:kind", 0) != B_SHAPE_BLOCK)
		return B_BAD_VALUE;
	int32 kind = archive->GetInt32("shape", B_SHAPE_RECTANGLE);
	if (kind < B_SHAPE_RECTANGLE || kind > B_SHAPE_TEXT_BOX)
		kind = B_SHAPE_RECTANGLE;
	fData->kind = (shape_kind)kind;
	shape_format f;
	default_shape_format(fData->kind, &f);
	f.width = archive->GetFloat("width", f.width);
	f.height = archive->GetFloat("height", f.height);
	if (!(f.width >= 1 && f.width <= 14400))
		f.width = 144;
	if (!(f.height >= 1 && f.height <= 14400))
		f.height = 96;
	f.line_color = archived_color(archive, "line color", f.line_color);
	f.fill_color = archived_color(archive, "fill color", f.fill_color);
	f.line_width = archive->GetFloat("line width", f.line_width);
	if (!(f.line_width >= 0 && f.line_width <= 72))
		f.line_width = 1;
	f.alignment = archive->GetInt32("align", B_PARAGRAPH_ALIGN_LEFT);
	f.flags = (uint32)archive->GetInt32("flags", 0);
	SetFormat(f);
	BMessage flow;
	if (archive->FindMessage("text", &flow) == B_OK) {
		status_t status = fData->flow.SetTo(&flow);
		if (status != B_OK)
			return status;
	}
	if (fData->flow.CountBlocks() == 0) {
		character_attributes text;
		default_character_attributes(&text);
		ensure_paragraph(fData->flow, text);
		if (fData->flow.CountBlocks() == 0)
			return B_NO_MEMORY;
	}
	fData->altText = archive->GetString("alt", "");
	return B_OK;
}


}	// namespace BDocumentKit
