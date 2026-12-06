/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include <document/ImageBlock.h>

#include <Message.h>
#include <String.h>

#include <document/DocumentDefs.h>

#include <algorithm>
#include <new>
#include <string.h>
#include <vector>


namespace BDocumentKit {


// A picture larger than this is not kept: the base format is one BMessage.
static const size_t kMaxImageSize = 64 * 1024 * 1024;


void
default_image_format(image_format* format)
{
	*format = image_format();
	format->width = 144;
	format->height = 108;
	format->wrap = B_IMAGE_WRAP_INLINE;
	format->alignment = B_PARAGRAPH_ALIGN_LEFT;
	format->flags = B_IMAGE_KEEP_PROPORTIONS | B_IMAGE_MOVES_WITH_TEXT;
}


struct BImageBlock::Private {
	std::vector<uint8>	data;
	uint64				hash;
	BString				mimeType;
	image_format		format;
	BString				caption;
	BString				altText;

	Private()
		:
		hash(0)
	{
		default_image_format(&format);
	}
};


// FNV-1a over all of `data`, eight bytes at a time, and the size.
static uint64
hash_data(const uint8* data, size_t size)
{
	uint64 hash = 14695981039346656037ULL;
	hash ^= size;
	hash *= 1099511628211ULL;
	size_t i = 0;
	for (; i + 8 <= size; i += 8) {
		uint64 word;
		memcpy(&word, data + i, sizeof(word));
		hash ^= word;
		hash *= 1099511628211ULL;
	}
	for (; i < size; i++) {
		hash ^= data[i];
		hash *= 1099511628211ULL;
	}
	return hash;
}


BImageBlock::BImageBlock()
	:
	BBlock(B_IMAGE_BLOCK),
	fData(new(std::nothrow) Private)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
}


BImageBlock::BImageBlock(const BImageBlock& other)
	:
	BBlock(B_IMAGE_BLOCK),
	fData(NULL)
{
	for (int32 i = 0; i < 4; i++)
		_reserved[i] = 0;
	if (other.fData != NULL) {
		try {
			fData = new Private(*other.fData);
		} catch (...) {
			fData = NULL;
		}
	}
}


BImageBlock::~BImageBlock()
{
	delete fData;
}


status_t
BImageBlock::SetData(const void* data, size_t size, const char* mimeType)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if ((data == NULL && size > 0) || size > kMaxImageSize)
		return B_BAD_VALUE;
	try {
		if (size == 0)
			fData->data.clear();
		else {
			fData->data.assign((const uint8*)data,
				(const uint8*)data + size);
		}
	} catch (...) {
		return B_NO_MEMORY;
	}
	// Review 5.6: hashed once here, not on every layout.
	fData->hash = hash_data(fData->data.empty() ? NULL : &fData->data[0],
		fData->data.size());
	fData->mimeType = mimeType != NULL ? mimeType : "";
	return B_OK;
}


uint64
BImageBlock::DataHash() const
{
	return fData != NULL ? fData->hash : 0;
}


const void*
BImageBlock::Data() const
{
	return fData != NULL && !fData->data.empty() ? &fData->data[0] : NULL;
}


size_t
BImageBlock::DataSize() const
{
	return fData != NULL ? fData->data.size() : 0;
}


const char*
BImageBlock::MimeType() const
{
	return fData != NULL ? fData->mimeType.String() : "";
}


const image_format&
BImageBlock::Format() const
{
	if (fData == NULL) {
		static const image_format sDefault = []() {
			image_format f;
			default_image_format(&f);
			return f;
		}();
		return sDefault;
	}
	return fData->format;
}


void
BImageBlock::SetFormat(const image_format& format)
{
	if (fData == NULL)
		return;
	fData->format = format;
	// Review 2.18: a size that is not a number is the smallest; none is
	// larger than the largest page.
	if (!(fData->format.width >= 1))
		fData->format.width = 1;
	if (!(fData->format.height >= 1))
		fData->format.height = 1;
	fData->format.width = std::min(fData->format.width, 14400.0f);
	fData->format.height = std::min(fData->format.height, 14400.0f);
	if (fData->format.wrap < B_IMAGE_WRAP_INLINE
		|| fData->format.wrap > B_IMAGE_WRAP_IN_FRONT)
		fData->format.wrap = B_IMAGE_WRAP_INLINE;
	image_format& f = fData->format;
	if (f.horizontal < B_IMAGE_RELATIVE_PARAGRAPH
		|| f.horizontal > B_IMAGE_RELATIVE_PAGE)
		f.horizontal = B_IMAGE_RELATIVE_PARAGRAPH;
	if (f.vertical < B_IMAGE_RELATIVE_PARAGRAPH
		|| f.vertical > B_IMAGE_RELATIVE_PAGE)
		f.vertical = B_IMAGE_RELATIVE_PARAGRAPH;
	if (f.side < B_IMAGE_SIDE_BOTH || f.side > B_IMAGE_SIDE_LARGEST)
		f.side = B_IMAGE_SIDE_BOTH;
	// Within the largest page there is, and a bit.
	if (!(f.x >= -14400 && f.x <= 14400))
		f.x = 0;
	if (!(f.y >= -14400 && f.y <= 14400))
		f.y = 0;
}


const char*
BImageBlock::Caption() const
{
	return fData != NULL ? fData->caption.String() : "";
}


void
BImageBlock::SetCaption(const char* caption)
{
	if (fData != NULL)
		fData->caption = caption;
}


const char*
BImageBlock::AltText() const
{
	return fData != NULL ? fData->altText.String() : "";
}


void
BImageBlock::SetAltText(const char* text)
{
	if (fData != NULL)
		fData->altText = text;
}


BBlock*
BImageBlock::Clone() const
{
	BImageBlock* copy = new(std::nothrow) BImageBlock(*this);
	if (copy != NULL && copy->fData == NULL) {
		delete copy;
		return NULL;
	}
	return copy;
}


status_t
BImageBlock::Archive(BMessage* archive) const
{
	if (fData == NULL)
		return B_NO_MEMORY;
	const image_format& f = fData->format;
	status_t status = archive->AddInt32("r5:kind", B_IMAGE_BLOCK);
	if (status == B_OK && DataSize() > 0)
		status = archive->AddData("data", B_RAW_TYPE, Data(), DataSize());
	if (status == B_OK)
		status = archive->AddString("mime", fData->mimeType);
	if (status == B_OK)
		status = archive->AddFloat("width", f.width);
	if (status == B_OK)
		status = archive->AddFloat("height", f.height);
	if (status == B_OK && f.wrap != B_IMAGE_WRAP_INLINE)
		status = archive->AddInt32("wrap", f.wrap);
	if (status == B_OK && f.alignment != B_PARAGRAPH_ALIGN_LEFT)
		status = archive->AddInt32("align", f.alignment);
	if (status == B_OK)
		status = archive->AddInt32("flags", (int32)f.flags);
	// Format version 6.
	if (status == B_OK && f.horizontal != B_IMAGE_RELATIVE_PARAGRAPH)
		status = archive->AddInt32("horizontal", f.horizontal);
	if (status == B_OK && f.vertical != B_IMAGE_RELATIVE_PARAGRAPH)
		status = archive->AddInt32("vertical", f.vertical);
	if (status == B_OK && (f.flags & B_IMAGE_POSITIONED) != 0)
		status = archive->AddFloat("x", f.x);
	if (status == B_OK && (f.flags & B_IMAGE_POSITIONED) != 0)
		status = archive->AddFloat("y", f.y);
	if (status == B_OK && f.side != B_IMAGE_SIDE_BOTH)
		status = archive->AddInt32("side", f.side);
	if (status == B_OK && !fData->caption.IsEmpty())
		status = archive->AddString("caption", fData->caption);
	if (status == B_OK && !fData->altText.IsEmpty())
		status = archive->AddString("alt", fData->altText);
	return status;
}


status_t
BImageBlock::SetTo(const BMessage* archive)
{
	if (fData == NULL)
		return B_NO_MEMORY;
	if (archive == NULL
		|| archive->GetInt32("r5:kind", 0) != B_IMAGE_BLOCK)
		return B_BAD_VALUE;
	const void* data = NULL;
	ssize_t size = 0;
	if (archive->FindData("data", B_RAW_TYPE, &data, &size) != B_OK)
		size = 0;
	status_t status = SetData(data, size, archive->GetString("mime", ""));
	if (status != B_OK)
		return status;
	image_format f;
	default_image_format(&f);
	f.width = archive->GetFloat("width", f.width);
	f.height = archive->GetFloat("height", f.height);
	if (!(f.width >= 1 && f.width <= 14400))
		f.width = 144;
	if (!(f.height >= 1 && f.height <= 14400))
		f.height = 108;
	f.wrap = archive->GetInt32("wrap", B_IMAGE_WRAP_INLINE);
	f.alignment = archive->GetInt32("align", B_PARAGRAPH_ALIGN_LEFT);
	if (f.alignment < B_PARAGRAPH_ALIGN_LEFT
		|| f.alignment > B_PARAGRAPH_ALIGN_JUSTIFY)
		f.alignment = B_PARAGRAPH_ALIGN_LEFT;
	f.flags = (uint32)archive->GetInt32("flags", (int32)f.flags)
		& (B_IMAGE_KEEP_PROPORTIONS | B_IMAGE_MOVES_WITH_TEXT
			| B_IMAGE_POSITIONED | B_IMAGE_ALIGNED);
	f.horizontal = archive->GetInt32("horizontal",
		B_IMAGE_RELATIVE_PARAGRAPH);
	f.vertical = archive->GetInt32("vertical", B_IMAGE_RELATIVE_PARAGRAPH);
	f.x = archive->GetFloat("x", 0);
	f.y = archive->GetFloat("y", 0);
	f.side = archive->GetInt32("side", B_IMAGE_SIDE_BOTH);
	SetFormat(f);
	fData->caption = archive->GetString("caption", "");
	fData->altText = archive->GetString("alt", "");
	return B_OK;
}


}	// namespace BDocumentKit
