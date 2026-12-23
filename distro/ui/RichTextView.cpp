/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Permission is hereby granted, free of charge, to any person obtaining a copy
 * of this software and associated documentation files (the "Software"), to deal
 * in the Software without restriction, including without limitation the rights
 * to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
 * copies of the Software, and to permit persons to whom the Software is
 * furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
 * AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
 * LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
 * OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
 * THE SOFTWARE.
 */
#include "RichTextView.h"

#include <Bitmap.h>
#include <ByteOrder.h>
#include <Clipboard.h>
#include <DataIO.h>
#include <Font.h>
#include <Message.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <String.h>
#include <Window.h>

#include <R5Spelling.h>
#include <document/Document.h>

#include <algorithm>
#include <map>
#include <math.h>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>


namespace BAppearanceKit {


static const uint32 kMsgReplaceWord = 'rtRw';

static const char* kBulletLabel = "\xE2\x80\xA2\t";
static const int32 kBulletLabelLength = 4;

// A picture is a group of spaces in the text: em spaces, then hair spaces
// for the last bit of its width. Their run has the picture's height as its
// line height, and a colour that names the picture: its number in red,
// green and blue, with this alpha, which no text colour has.
static const char* kEmSpace = "\xE2\x80\x83";
static const char* kHairSpace = "\xE2\x80\x8A";
static const int32 kImageCharLength = 3;
static const uint8 kImageAlpha = 7;
static const int32 kMaxImageID = 0xffffff;
static const float kMaxImageSide = 8192;

// What the view puts on the clipboard and in a drag next to the plain text
// and Be's runs, which give a picture as its name in brackets: the text
// with its pictures, highlights and links, as a flattened BMessage.
static const char* kRichTextType = "application/x-vnd.R5-rich-text";
static const char* kRunArrayType = "application/x-vnd.Be-text_run_array";

// One number for every picture in the program, so two views never give
// the same number to different pictures.
static int32 sLastImage = 0;


namespace {

//! BMessage::Unflatten(const char*) believes the size in the data.
static status_t
unflatten_bounded(BMessage* message, const void* data, ssize_t size)
{
	BMemoryIO io(data, size);
	return message->Unflatten(&io);
}


struct HighlightSpan {
	int32		start;
	int32		end;
	rgb_color	color;
};


struct LinkSpan {
	int32		start;
	int32		end;
	BString		url;
	rgb_color	color;		// the text colour before the link was made
};


template<typename Span>
void
shift_on_insert(std::vector<Span>& spans, int32 offset, int32 length)
{
	for (size_t i = 0; i < spans.size(); i++) {
		Span& span = spans[i];
		if (span.start >= offset) {
			span.start += length;
			span.end += length;
		} else if (span.end > offset)
			span.end += length;
	}
}


template<typename Span>
void
shift_on_delete(std::vector<Span>& spans, int32 from, int32 to)
{
	int32 length = to - from;
	for (size_t i = 0; i < spans.size();) {
		Span& span = spans[i];
		int32 start = span.start < from ? span.start
			: (span.start < to ? from : span.start - length);
		int32 end = span.end < from ? span.end
			: (span.end < to ? from : span.end - length);
		if (end <= start) {
			spans.erase(spans.begin() + i);
			continue;
		}
		span.start = start;
		span.end = end;
		i++;
	}
}


//! Takes [from, to) out of every span, splitting one that holds it.
template<typename Span>
void
cut_range(std::vector<Span>& spans, int32 from, int32 to)
{
	std::vector<Span> added;
	for (size_t i = 0; i < spans.size();) {
		Span& span = spans[i];
		if (span.end <= from || span.start >= to) {
			i++;
			continue;
		}
		if (span.start < from && span.end > to) {
			Span tail = span;
			tail.start = to;
			added.push_back(tail);
			span.end = from;
			i++;
		} else if (span.start < from) {
			span.end = from;
			i++;
		} else if (span.end > to) {
			span.start = to;
			i++;
		} else
			spans.erase(spans.begin() + i);
	}
	spans.insert(spans.end(), added.begin(), added.end());
}


bool
same_color(rgb_color a, rgb_color b)
{
	return a.red == b.red && a.green == b.green && a.blue == b.blue
		&& a.alpha == b.alpha;
}


bool
span_order(const HighlightSpan& a, const HighlightSpan& b)
{
	return a.start < b.start;
}


//! Sorts the highlights and joins those of one colour that touch.
void
join_highlights(std::vector<HighlightSpan>& spans)
{
	std::sort(spans.begin(), spans.end(), span_order);
	for (size_t i = 1; i < spans.size();) {
		HighlightSpan& last = spans[i - 1];
		if (spans[i].start <= last.end && same_color(spans[i].color,
				last.color)) {
			last.end = std::max(last.end, spans[i].end);
			spans.erase(spans.begin() + i);
		} else
			i++;
	}
}


//! The highlights and links in [from, to), counted from \a from.
status_t
add_spans(BMessage* message, const std::vector<HighlightSpan>& highlights,
	const std::vector<LinkSpan>& links, int32 from, int32 to)
{
	status_t status = B_OK;
	for (size_t i = 0; status == B_OK && i < highlights.size(); i++) {
		const HighlightSpan& span = highlights[i];
		int32 start = std::max(span.start, from);
		int32 end = std::min(span.end, to);
		if (start >= end)
			continue;
		status = message->AddInt32("highlight:start", start - from);
		if (status == B_OK)
			status = message->AddInt32("highlight:end", end - from);
		if (status == B_OK)
			status = message->AddColor("highlight:color", span.color);
	}
	for (size_t i = 0; status == B_OK && i < links.size(); i++) {
		const LinkSpan& link = links[i];
		int32 start = std::max(link.start, from);
		int32 end = std::min(link.end, to);
		if (start >= end)
			continue;
		status = message->AddInt32("link:start", start - from);
		if (status == B_OK)
			status = message->AddInt32("link:end", end - from);
		if (status == B_OK)
			status = message->AddString("link:url", link.url);
		if (status == B_OK)
			status = message->AddColor("link:color", link.color);
	}
	return status;
}


/*!	The highlights and links of add_spans() for a text of \a length bytes, in
	place of what the lists hold.
*/
void
take_spans(const BMessage* message, int32 length,
	std::vector<HighlightSpan>& highlights, std::vector<LinkSpan>& links)
{
	highlights.clear();
	links.clear();
	int32 start;
	int32 end;
	rgb_color color;
	for (int32 i = 0; message->FindInt32("highlight:start", i, &start) == B_OK
			&& message->FindInt32("highlight:end", i, &end) == B_OK
			&& message->FindColor("highlight:color", i, &color) == B_OK;
		i++) {
		start = std::max(start, (int32)0);
		end = std::min(end, length);
		if (start < end) {
			HighlightSpan span = { start, end, color };
			highlights.push_back(span);
		}
	}
	join_highlights(highlights);
	const char* url;
	for (int32 i = 0; message->FindInt32("link:start", i, &start) == B_OK
			&& message->FindInt32("link:end", i, &end) == B_OK
			&& message->FindString("link:url", i, &url) == B_OK
			&& message->FindColor("link:color", i, &color) == B_OK;
		i++) {
		start = std::max(start, (int32)0);
		end = std::min(end, length);
		if (start < end) {
			LinkSpan link;
			link.start = start;
			link.end = end;
			link.url = url;
			link.color = color;
			links.push_back(link);
		}
	}
}


//! Puts \a added, counted from \a offset, in place of what is there.
template<typename Span>
void
put_spans(std::vector<Span>& spans, const std::vector<Span>& added,
	int32 offset, int32 length)
{
	cut_range(spans, offset, offset + length);
	for (size_t i = 0; i < added.size(); i++) {
		Span span = added[i];
		span.start += offset;
		span.end += offset;
		spans.push_back(span);
	}
}


uint16
with_face(uint16 face, uint16 flag, bool on)
{
	face &= ~B_REGULAR_FACE;
	if (on)
		face |= flag;
	else
		face &= ~flag;
	return face == 0 ? B_REGULAR_FACE : face;
}


void
append_escaped(BString& html, const char* text, int32 length)
{
	bool lastSpace = true;
	for (int32 i = 0; i < length; i++) {
		char c = text[i];
		switch (c) {
			case '&':
				html << "&amp;";
				break;
			case '<':
				html << "&lt;";
				break;
			case '>':
				html << "&gt;";
				break;
			case '"':
				html << "&quot;";
				break;
			case '\t':
				html << "&#9;";
				break;
			case ' ':
				// Spaces after a space stay as the person typed them.
				if (lastSpace)
					html << "&nbsp;";
				else
					html << ' ';
				lastSpace = true;
				continue;
			default:
				html << c;
				break;
		}
		lastSpace = false;
	}
}


void
append_color(BString& html, rgb_color color)
{
	char buffer[8];
	snprintf(buffer, sizeof(buffer), "#%02x%02x%02x", color.red,
		color.green, color.blue);
	html << buffer;
}


bool
is_dark(rgb_color color)
{
	return color.red * 299 + color.green * 587 + color.blue * 114
		< 128 * 1000;
}

rgb_color
image_color(int32 id)
{
	return make_color((id >> 16) & 0xff, (id >> 8) & 0xff, id & 0xff,
		kImageAlpha);
}


int32
image_id(rgb_color color)
{
	if (color.alpha != kImageAlpha)
		return -1;
	return ((int32)color.red << 16) | ((int32)color.green << 8) | color.blue;
}


int32
next_image_id()
{
	int32 id = atomic_add(&sLastImage, 1) + 1;
	return id <= kMaxImageID ? id : -1;
}


size_t
run_array_size(int32 count)
{
	return sizeof(text_run_array) + sizeof(text_run) * (count - 1);
}


//! A copy of `source` at `width` by `height` pixels, smoothed.
BBitmap*
scaled_copy(const BBitmap* source, float width, float height)
{
	BRect bounds(0, 0, ceilf(width) - 1, ceilf(height) - 1);
	BBitmap* result = new(std::nothrow) BBitmap(bounds,
		B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (result == NULL || result->InitCheck() != B_OK) {
		delete result;
		return NULL;
	}
	memset(result->Bits(), 0, result->BitsLength());
	BView* view = new(std::nothrow) BView(bounds, "scale", B_FOLLOW_NONE,
		B_WILL_DRAW);
	if (view == NULL) {
		delete result;
		return NULL;
	}
	result->AddChild(view);
	if (result->Lock()) {
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		view->DrawBitmap(source, source->Bounds(), bounds,
			B_FILTER_BITMAP_BILINEAR);
		view->Sync();
		result->RemoveChild(view);
		result->Unlock();
	}
	delete view;
	return result;
}


struct ImageInfo {
	ImageInfo()
		:
		bitmap(NULL),
		width(0),
		height(0)
	{
	}

	BBitmap*	bitmap;
	BString		source;
	BString		name;
	BFont		font;
	float		width;
	float		height;
};

}	// namespace


struct BRichTextView::Data {
	std::vector<HighlightSpan>		highlights;
	std::vector<LinkSpan>			links;
	rgb_color						typingHighlight;
	BSpellingKit::BSpellChecker*	checker;
	// Every picture the view has had, also one that was deleted, so Undo
	// can bring it back.
	std::map<int32, ImageInfo>		images;
	int32							lastCaret;
	// The highlights and links of the text that BTextView is about to
	// insert from the clipboard or a drop, and that text's length; -1 when
	// there is none.
	std::vector<HighlightSpan>		pastedHighlights;
	std::vector<LinkSpan>			pastedLinks;
	int32							pastedLength;

	Data()
		:
		checker(NULL),
		lastCaret(0),
		pastedLength(-1)
	{
		typingHighlight = make_color(0, 0, 0, 0);
	}

	~Data()
	{
		delete checker;
		ClearImages();
	}

	void ClearImages()
	{
		std::map<int32, ImageInfo>::iterator it;
		for (it = images.begin(); it != images.end(); it++)
			delete it->second.bitmap;
		images.clear();
	}
};


BRichTextView::BRichTextView(const char* name, uint32 flags)
	:
	BTextView(name, flags),
	fData(NULL)
{
	_Init();
}


BRichTextView::BRichTextView(BMessage* archive)
	:
	BTextView(archive),
	fData(NULL)
{
	_Init();
	BMessage content;
	if (archive != NULL
		&& archive->FindMessage("r5:content", &content) == B_OK) {
		SetContent(&content);
	}
}


BRichTextView::~BRichTextView()
{
	delete fData;
}


BArchivable*
BRichTextView::Instantiate(BMessage* archive)
{
	if (!validate_instantiation(archive, "BAppearanceKit::BRichTextView"))
		return NULL;
	return new(std::nothrow) BRichTextView(archive);
}


status_t
BRichTextView::Archive(BMessage* archive, bool deep) const
{
	status_t status = BTextView::Archive(archive, deep);
	if (status == B_OK) {
		archive->RemoveName("class");
		status = archive->AddString("class",
			"BAppearanceKit::BRichTextView");
	}
	if (status == B_OK)
		status = archive->AddString("add_on", "application/x-vnd.R5OS-libr5ui");
	BMessage content;
	if (status == B_OK)
		status = GetContent(&content);
	if (status == B_OK)
		status = archive->AddMessage("r5:content", &content);
	return status;
}


void
BRichTextView::_Init()
{
	fData = new Data;
	SetStylable(true);
	SetWordWrap(true);
}


// #pragma mark - Character look


void
BRichTextView::SetTextFace(uint16 face, bool on)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start == end) {
		BFont font;
		uint32 mode;
		GetFontAndColor(&font, &mode);
		font.SetFace(with_face(font.Face(), face, on));
		SetFontAndColor(&font, B_FONT_FACE);
		_Changed();
		return;
	}

	// Run by run, so a bold word stays bold when italic is added.
	int32 count = 0;
	text_run_array* runs = RunArray(start, end, &count);
	if (runs == NULL)
		return;
	BMessage images;
	_KeepImages(start, end, &images);
	for (int32 i = 0; i < runs->count; i++) {
		int32 runStart = start + runs->runs[i].offset;
		int32 runEnd = i + 1 < runs->count
			? start + runs->runs[i + 1].offset : end;
		BFont font(runs->runs[i].font);
		font.SetFace(with_face(font.Face(), face, on));
		SetFontAndColor(runStart, runEnd, &font, B_FONT_FACE);
	}
	FreeRunArray(runs);
	_RestoreImages(&images);
	_Changed();
}


void
BRichTextView::SetTextFamily(const char* family)
{
	if (family == NULL)
		return;
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start == end) {
		BFont font;
		uint32 mode;
		GetFontAndColor(&font, &mode);
		font.SetFamilyAndFace(family, font.Face());
		SetFontAndColor(&font, B_FONT_FAMILY_AND_STYLE);
		_Changed();
		return;
	}

	// Run by run, so bold and italic stay.
	int32 count = 0;
	text_run_array* runs = RunArray(start, end, &count);
	if (runs == NULL)
		return;
	BMessage images;
	_KeepImages(start, end, &images);
	for (int32 i = 0; i < runs->count; i++) {
		int32 runStart = start + runs->runs[i].offset;
		int32 runEnd = i + 1 < runs->count
			? start + runs->runs[i + 1].offset : end;
		BFont font(runs->runs[i].font);
		font.SetFamilyAndFace(family, font.Face());
		SetFontAndColor(runStart, runEnd, &font, B_FONT_FAMILY_AND_STYLE);
	}
	FreeRunArray(runs);
	_RestoreImages(&images);
	_Changed();
}


void
BRichTextView::SetTextSize(float size)
{
	if (size <= 0)
		return;
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	BMessage images;
	_KeepImages(start, end, &images);
	BFont font;
	font.SetSize(size);
	SetFontAndColor(&font, B_FONT_SIZE);
	_RestoreImages(&images);
	_Changed();
}


void
BRichTextView::SetTextColor(rgb_color color)
{
	color.alpha = 255;
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	BMessage images;
	_KeepImages(start, end, &images);
	BFont font;
	SetFontAndColor(&font, 0, &color);
	_RestoreImages(&images);
	_Changed();
}


void
BRichTextView::SetTextHighlight(rgb_color color)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start == end) {
		fData->typingHighlight = color;
		_Changed();
		return;
	}
	cut_range(fData->highlights, start, end);
	if (color.alpha != 0) {
		HighlightSpan span = { start, end, color };
		fData->highlights.push_back(span);
	}
	join_highlights(fData->highlights);
	Invalidate();
	_Changed();
}


// #pragma mark - Links


status_t
BRichTextView::SetLink(const char* url)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start == end && !GetLinkRange(start, &start, &end))
		return B_BAD_VALUE;

	BMessage images;
	_KeepImages(start, end, &images);

	// Give the text of the old links its colour back and take the
	// underline off, then make the new link.
	std::vector<LinkSpan>& links = fData->links;
	for (size_t i = 0; i < links.size(); i++) {
		int32 from = std::max(links[i].start, start);
		int32 to = std::min(links[i].end, end);
		if (from >= to)
			continue;
		int32 count = 0;
		text_run_array* runs = RunArray(from, to, &count);
		if (runs == NULL)
			continue;
		for (int32 r = 0; r < runs->count; r++) {
			int32 runStart = from + runs->runs[r].offset;
			int32 runEnd = r + 1 < runs->count
				? from + runs->runs[r + 1].offset : to;
			BFont font(runs->runs[r].font);
			font.SetFace(with_face(font.Face(), B_UNDERSCORE_FACE, false));
			SetFontAndColor(runStart, runEnd, &font, B_FONT_FACE,
				&links[i].color);
		}
		FreeRunArray(runs);
	}
	cut_range(fData->links, start, end);

	if (url != NULL && url[0] != '\0') {
		BFont font;
		rgb_color color;
		GetFontAndColor(start, &font, &color);
		if (image_id(color) >= 0)
			_PlainLook(start, &font, &color);
		LinkSpan link;
		link.start = start;
		link.end = end;
		link.url = url;
		link.color = color;
		fData->links.push_back(link);

		rgb_color linkColor = ui_color(B_LINK_TEXT_COLOR);
		int32 count = 0;
		text_run_array* runs = RunArray(start, end, &count);
		if (runs != NULL) {
			for (int32 r = 0; r < runs->count; r++) {
				int32 runStart = start + runs->runs[r].offset;
				int32 runEnd = r + 1 < runs->count
					? start + runs->runs[r + 1].offset : end;
				BFont runFont(runs->runs[r].font);
				runFont.SetFace(with_face(runFont.Face(), B_UNDERSCORE_FACE,
					true));
				SetFontAndColor(runStart, runEnd, &runFont, B_FONT_FACE,
					&linkColor);
			}
			FreeRunArray(runs);
		}
	}
	_RestoreImages(&images);
	_Changed();
	return B_OK;
}


const char*
BRichTextView::LinkAt(int32 offset) const
{
	int32 start;
	int32 end;
	for (size_t i = 0; i < fData->links.size(); i++) {
		start = fData->links[i].start;
		end = fData->links[i].end;
		if (offset >= start && offset < end)
			return fData->links[i].url.String();
	}
	return NULL;
}


bool
BRichTextView::GetLinkRange(int32 offset, int32* _start, int32* _end) const
{
	for (size_t i = 0; i < fData->links.size(); i++) {
		const LinkSpan& link = fData->links[i];
		// The caret right after a link is still on it.
		if (offset >= link.start && offset <= link.end) {
			if (_start != NULL)
				*_start = link.start;
			if (_end != NULL)
				*_end = link.end;
			return true;
		}
	}
	return false;
}


// #pragma mark - Paragraphs


int32
BRichTextView::_ParagraphStart(int32 offset) const
{
	offset = std::min(std::max(offset, (int32)0), TextLength());
	while (offset > 0 && ByteAt(offset - 1) != '\n')
		offset--;
	return offset;
}


int32
BRichTextView::_ParagraphEnd(int32 offset) const
{
	int32 length = TextLength();
	offset = std::min(std::max(offset, (int32)0), length);
	while (offset < length && ByteAt(offset) != '\n')
		offset++;
	return offset;
}


/*!	The length of the list label at the start of the paragraph that starts
	at `paragraph`: "•\t" for a bulleted item, digits, a full stop and a
	tab for a numbered one; 0 when it is no list item.
*/
int32
BRichTextView::_LabelLength(int32 paragraph, rich_text_list* _list,
	int32* _number) const
{
	const char* text = Text() + paragraph;
	int32 left = TextLength() - paragraph;
	if (left >= kBulletLabelLength
		&& strncmp(text, kBulletLabel, kBulletLabelLength) == 0) {
		if (_list != NULL)
			*_list = B_RICH_TEXT_BULLETS;
		return kBulletLabelLength;
	}
	int32 digits = 0;
	while (digits < left && digits < 4 && text[digits] >= '0'
		&& text[digits] <= '9') {
		digits++;
	}
	if (digits > 0 && digits + 2 <= left && text[digits] == '.'
		&& text[digits + 1] == '\t') {
		if (_list != NULL)
			*_list = B_RICH_TEXT_NUMBERS;
		if (_number != NULL)
			*_number = atoi(text);
		return digits + 2;
	}
	if (_list != NULL)
		*_list = B_RICH_TEXT_NO_LIST;
	return 0;
}


rich_text_list
BRichTextView::ListAt(int32 offset) const
{
	rich_text_list list;
	_LabelLength(_ParagraphStart(offset), &list);
	return list;
}


void
BRichTextView::SetList(rich_text_list list)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);

	std::vector<int32> paragraphs;
	int32 paragraph = _ParagraphStart(start);
	while (true) {
		paragraphs.push_back(paragraph);
		int32 next = _ParagraphEnd(paragraph);
		if (next >= end || next >= TextLength())
			break;
		paragraph = next + 1;
	}

	// A numbered list goes on from a numbered paragraph right before it.
	int32 number = 1;
	if (paragraphs[0] > 0) {
		rich_text_list before;
		int32 beforeNumber = 0;
		_LabelLength(_ParagraphStart(paragraphs[0] - 1), &before,
			&beforeNumber);
		if (before == B_RICH_TEXT_NUMBERS)
			number = beforeNumber + 1;
	}

	std::vector<BString> labels;
	for (size_t i = 0; i < paragraphs.size(); i++) {
		BString label;
		if (list == B_RICH_TEXT_BULLETS)
			label = kBulletLabel;
		else if (list == B_RICH_TEXT_NUMBERS)
			label << number + (int32)i << ".\t";
		labels.push_back(label);
	}

	// From the last paragraph back, so the offsets before stay right.
	int32 delta = 0;
	int32 firstDelta = 0;
	for (size_t i = paragraphs.size(); i-- > 0;) {
		int32 at = paragraphs[i];
		int32 old = _LabelLength(at);
		BFont font;
		rgb_color color;
		GetFontAndColor(std::min(at + old, TextLength()), &font, &color);
		if (old > 0)
			Delete(at, at + old);
		if (labels[i].Length() > 0) {
			text_run_array run;
			run.count = 1;
			run.runs[0].offset = 0;
			run.runs[0].font = font;
			run.runs[0].color = color;
			Insert(at, labels[i].String(), labels[i].Length(), &run);
		}
		int32 change = labels[i].Length() - old;
		delta += change;
		if (i == 0)
			firstDelta = change;
	}

	start = std::max(paragraphs[0], start + firstDelta);
	Select(start, std::max(start, end + delta));
	_ResetUndo();
	_Changed();
}


void
BRichTextView::SetTextAlignment(alignment align)
{
	SetAlignment(align);
	_Changed();
}


void
BRichTextView::GetFormat(rich_text_format* format) const
{
	if (format == NULL)
		return;
	*format = rich_text_format();

	int32 start;
	int32 end;
	GetSelection(&start, &end);
	BFont font;
	uint32 mode = 0;
	rgb_color color;
	bool sameColor;
	GetFontAndColor(&font, &mode, &color, &sameColor);
	if (image_id(color) >= 0) {
		uint16 face = font.Face();
		_PlainLook(start, &font, &color);
		if (start == end)
			font.SetFace(face);
	}
	font.GetFamilyAndStyle(&format->family, NULL);
	format->face = font.Face();
	format->size = font.Size();
	format->color = color;

	format->highlight = make_color(0, 0, 0, 0);
	if (start == end)
		format->highlight = fData->typingHighlight;
	else {
		for (size_t i = 0; i < fData->highlights.size(); i++) {
			const HighlightSpan& span = fData->highlights[i];
			if (start >= span.start && start < span.end) {
				format->highlight = span.color;
				break;
			}
		}
	}
	format->list = ListAt(start);
	format->align = Alignment();
	format->link = LinkAt(start) != NULL
		|| (start > 0 && start == end && LinkAt(start - 1) != NULL);
}


// #pragma mark - Export


status_t
BRichTextView::GetHTML(BString* html) const
{
	if (html == NULL)
		return B_BAD_VALUE;
	html->Truncate(0);

	font_family baseFamily;
	be_plain_font->GetFamilyAndStyle(&baseFamily, NULL);
	float baseSize = be_plain_font->Size();
	rgb_color baseColor = ui_color(B_DOCUMENT_TEXT_COLOR);

	*html << "<!DOCTYPE html>\n<html><head><meta charset=\"utf-8\">"
		"</head>\n<body>\n<div style=\"font-family: '" << baseFamily
		<< "', sans-serif; font-size: " << (int32)(baseSize + 0.5f)
		<< "pt\">\n";
	// The alignment on every paragraph, as a reader that aligns each
	// paragraph expects it.
	const char* align = "";
	if (Alignment() == B_ALIGN_CENTER)
		align = " style=\"text-align: center\"";
	else if (Alignment() == B_ALIGN_RIGHT)
		align = " style=\"text-align: right\"";

	const char* text = Text();
	int32 length = TextLength();
	rich_text_list open = B_RICH_TEXT_NO_LIST;
	int32 paragraph = 0;
	while (paragraph <= length) {
		int32 paragraphEnd = _ParagraphEnd(paragraph);
		rich_text_list list;
		int32 label = _LabelLength(paragraph, &list);

		if (list != open) {
			if (open == B_RICH_TEXT_BULLETS)
				*html << "</ul>\n";
			else if (open == B_RICH_TEXT_NUMBERS)
				*html << "</ol>\n";
			if (list == B_RICH_TEXT_BULLETS)
				*html << "<ul>\n";
			else if (list == B_RICH_TEXT_NUMBERS)
				*html << "<ol>\n";
			open = list;
		}
		*html << (list != B_RICH_TEXT_NO_LIST ? "<li" : "<div") << align
			<< ">";

		int32 offset = paragraph + label;
		if (offset >= paragraphEnd && list == B_RICH_TEXT_NO_LIST)
			*html << "<br>";
		const LinkSpan* openLink = NULL;
		while (offset < paragraphEnd) {
			// The piece up to the next change of run, highlight or link.
			int32 next = paragraphEnd;
			int32 count = 0;
			text_run_array* runs = RunArray(offset, paragraphEnd, &count);
			if (runs != NULL) {
				if (runs->count > 1)
					next = std::min(next, offset + runs->runs[1].offset);
				FreeRunArray(runs);
			}
			const HighlightSpan* highlight = NULL;
			for (size_t i = 0; i < fData->highlights.size(); i++) {
				const HighlightSpan& span = fData->highlights[i];
				if (span.start > offset)
					next = std::min(next, span.start);
				else if (span.end > offset) {
					highlight = &span;
					next = std::min(next, span.end);
				}
			}
			const LinkSpan* link = NULL;
			for (size_t i = 0; i < fData->links.size(); i++) {
				const LinkSpan& span = fData->links[i];
				if (span.start > offset)
					next = std::min(next, span.start);
				else if (span.end > offset) {
					link = &span;
					next = std::min(next, span.end);
				}
			}

			if (link != openLink) {
				if (openLink != NULL)
					*html << "</a>";
				if (link != NULL) {
					*html << "<a href=\"";
					append_escaped(*html, link->url.String(),
						link->url.Length());
					*html << "\">";
				}
				openLink = link;
			}

			int32 imageStart;
			int32 imageEnd;
			int32 image = _ImageAt(offset);
			if (image >= 0 && _ImageGroup(offset, &imageStart, &imageEnd)) {
				const ImageInfo& info = fData->images[image];
				*html << "<img src=\"";
				append_escaped(*html, info.source.String(),
					info.source.Length());
				*html << "\" alt=\"";
				append_escaped(*html, info.name.String(), info.name.Length());
				*html << "\" width=\"" << (int32)info.width << "\" height=\""
					<< (int32)info.height << "\">";
				offset = std::min(imageEnd, paragraphEnd);
				continue;
			}

			BFont font;
			rgb_color color;
			GetFontAndColor(offset, &font, &color);
			font_family family;
			font.GetFamilyAndStyle(&family, NULL);
			BString style;
			if (strcmp(family, baseFamily) != 0)
				style << "font-family: '" << family << "'; ";
			if (font.Size() != baseSize)
				style << "font-size: " << (int32)(font.Size() + 0.5f)
					<< "pt; ";
			if (link == NULL && !same_color(color, baseColor)) {
				style << "color: ";
				append_color(style, color);
				style << "; ";
			}
			if (highlight != NULL) {
				style << "background-color: ";
				append_color(style, highlight->color);
				style << "; ";
			}
			style.Trim();
			uint16 face = font.Face();
			bool bold = (face & B_BOLD_FACE) != 0;
			bool italic = (face & B_ITALIC_FACE) != 0;
			bool underline = link == NULL && (face & B_UNDERSCORE_FACE) != 0;

			if (!style.IsEmpty())
				*html << "<span style=\"" << style << "\">";
			if (bold)
				*html << "<b>";
			if (italic)
				*html << "<i>";
			if (underline)
				*html << "<u>";
			append_escaped(*html, text + offset, next - offset);
			if (underline)
				*html << "</u>";
			if (italic)
				*html << "</i>";
			if (bold)
				*html << "</b>";
			if (!style.IsEmpty())
				*html << "</span>";
			offset = next;
		}
		if (openLink != NULL)
			*html << "</a>";
		*html << (list != B_RICH_TEXT_NO_LIST ? "</li>\n" : "</div>\n");

		paragraph = paragraphEnd + 1;
	}
	if (open == B_RICH_TEXT_BULLETS)
		*html << "</ul>\n";
	else if (open == B_RICH_TEXT_NUMBERS)
		*html << "</ol>\n";
	*html << "</div>\n</body></html>\n";
	return B_OK;
}


status_t
BRichTextView::GetPlainText(BString* plain) const
{
	if (plain == NULL)
		return B_BAD_VALUE;
	plain->Truncate(0);

	const char* text = Text();
	int32 length = TextLength();
	int32 paragraph = 0;
	while (paragraph <= length) {
		int32 paragraphEnd = _ParagraphEnd(paragraph);
		int32 label = _LabelLength(paragraph);
		int32 offset = paragraph;
		if (label > 0) {
			// The label with a space for the tab.
			plain->Append(text + paragraph, label - 1);
			*plain << ' ';
			offset += label;
		}
		while (offset < paragraphEnd) {
			int32 next = paragraphEnd;
			const LinkSpan* link = NULL;
			for (size_t i = 0; i < fData->links.size(); i++) {
				const LinkSpan& span = fData->links[i];
				if (span.start > offset)
					next = std::min(next, span.start);
				else if (span.end > offset) {
					link = &span;
					next = std::min(next, span.end);
				}
			}
			int32 imageStart;
			int32 imageEnd;
			int32 image = _ImageAt(offset);
			if (image >= 0 && _ImageGroup(offset, &imageStart, &imageEnd)) {
				const BString& name = fData->images[image].name;
				*plain << '[' << (name.IsEmpty() ? "image" : name.String())
					<< ']';
				offset = std::min(imageEnd, paragraphEnd);
				continue;
			}
			if (_FindImage(offset, &imageStart, &imageEnd) >= 0)
				next = std::min(next, imageStart);
			plain->Append(text + offset, next - offset);
			if (link != NULL && next == link->end) {
				BString shown(text + link->start, link->end - link->start);
				if (shown != link->url)
					*plain << " <" << link->url << ">";
			}
			offset = next;
		}
		if (paragraphEnd < length)
			*plain << '\n';
		paragraph = paragraphEnd + 1;
	}
	return B_OK;
}


// #pragma mark - Content


status_t
BRichTextView::GetContent(BMessage* content) const
{
	if (content == NULL)
		return B_BAD_VALUE;
	content->MakeEmpty();
	status_t status = content->AddString("text", Text());
	if (status != B_OK)
		return status;

	int32 count = 0;
	text_run_array* runs = RunArray(0, TextLength(), &count);
	if (runs != NULL) {
		int32 size = 0;
		void* flat = FlattenRunArray(runs, &size);
		FreeRunArray(runs);
		if (flat != NULL) {
			status = content->AddData("runs", B_RAW_TYPE, flat, size);
			free(flat);
		}
	}
	if (status == B_OK) {
		status = add_spans(content, fData->highlights, fData->links, 0,
			TextLength());
	}
	if (status == B_OK)
		status = content->AddInt32("align", Alignment());
	if (status == B_OK)
		status = _AddImages(content, 0, TextLength());
	return status;
}


status_t
BRichTextView::SetContent(const BMessage* content)
{
	if (content == NULL)
		return B_BAD_VALUE;
	const char* text;
	if (content->FindString("text", &text) != B_OK)
		return B_BAD_VALUE;

	const void* flat;
	ssize_t size;
	text_run_array* runs = NULL;
	if (content->FindData("runs", B_RAW_TYPE, &flat, &size) == B_OK)
		runs = BDocumentKit::unflatten_run_array(flat, size);
	fData->highlights.clear();
	fData->links.clear();
	fData->ClearImages();
	_TakeImages(content, runs);
	SetText(text, runs);
	FreeRunArray(runs);

	take_spans(content, TextLength(), fData->highlights, fData->links);
	int32 align;
	if (content->FindInt32("align", &align) == B_OK
		&& (align == B_ALIGN_LEFT || align == B_ALIGN_CENTER
			|| align == B_ALIGN_RIGHT)) {
		SetAlignment((alignment)align);
	}
	_ResetUndo();
	Invalidate();
	_Changed();
	return B_OK;
}


// #pragma mark - Spelling


status_t
BRichTextView::SetSpellChecking(bool on, const char* language)
{
	delete fData->checker;
	fData->checker = NULL;
	status_t status = B_OK;
	if (on) {
		fData->checker = new(std::nothrow) BSpellingKit::BSpellChecker(
			language);
		if (fData->checker == NULL)
			status = B_NO_MEMORY;
		else if ((status = fData->checker->InitCheck()) != B_OK) {
			delete fData->checker;
			fData->checker = NULL;
		}
	}
	Invalidate();
	return status;
}


bool
BRichTextView::IsSpellChecking() const
{
	return fData->checker != NULL;
}


void
BRichTextView::_DrawSpelling(BRect updateRect)
{
	if (fData->checker == NULL || TextLength() == 0)
		return;
	int32 firstLine = LineAt(BPoint(0, updateRect.top));
	int32 lastLine = LineAt(BPoint(0, updateRect.bottom));
	int32 from = OffsetAt(firstLine);
	int32 to = lastLine + 1 < CountLines() ? OffsetAt(lastLine + 1)
		: TextLength();

	int32 caretStart;
	int32 caretEnd;
	GetSelection(&caretStart, &caretEnd);
	bool typing = IsFocus() && caretStart == caretEnd;

	const char* text = Text();
	int32 start;
	int32 end;
	while (from < to && fData->checker->NextMisspelling(text, to, from,
			&start, &end)) {
		from = end;
		// Not the word being typed.
		if (typing && caretStart >= start && caretStart <= end)
			continue;
		float height;
		BPoint left = PointAt(start, &height);
		BPoint right = PointAt(end);
		if (right.y != left.y || right.x <= left.x)
			continue;
		BFont font;
		GetFontAndColor(start, &font, NULL);
		font_height fontHeight;
		font.GetHeight(&fontHeight);
		float baseline = left.y + height - fontHeight.descent
			- fontHeight.leading;
		r5_spell_draw_underline(this, BPoint(left.x, baseline),
			right.x - left.x);
	}
}


bool
BRichTextView::_ShowSpellingMenu(BPoint where)
{
	if (fData->checker == NULL)
		return false;
	int32 offset = OffsetAt(where);
	int32 from = _ParagraphStart(offset);
	int32 to = _ParagraphEnd(offset);
	int32 start;
	int32 end;
	while (from < to && fData->checker->NextMisspelling(Text(), to, from,
			&start, &end)) {
		if (offset >= start && offset <= end) {
			BString word(Text() + start, end - start);
			BMessage replace(kMsgReplaceWord);
			replace.AddInt32("start", start);
			replace.AddInt32("end", end);
			BPopUpMenu* menu = new BPopUpMenu("spelling", false, false);
			fData->checker->AddMenuItems(menu, word.String(), replace, this);
			menu->SetAsyncAutoDestruct(true);
			menu->Go(ConvertToScreen(where), true, false, true);
			return true;
		}
		from = end;
	}
	return false;
}


// #pragma mark - Hooks


void
BRichTextView::AttachedToWindow()
{
	BTextView::AttachedToWindow();
}


void
BRichTextView::Draw(BRect updateRect)
{
	BTextView::Draw(updateRect);
	_DrawHighlights(updateRect);
	_DrawImages(updateRect);
	_DrawSpelling(updateRect);
}


void
BRichTextView::_DrawHighlights(BRect updateRect)
{
	if (fData->highlights.empty())
		return;
	PushState();
	// On a light page the colour only darkens it, so the text stays as
	// it was and a selection shows through; on a dark page a see-through
	// colour, because darkening would not show.
	bool dark = is_dark(ViewColor());
	if (dark) {
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
	} else
		SetDrawingMode(B_OP_MIN);
	for (size_t i = 0; i < fData->highlights.size(); i++) {
		const HighlightSpan& span = fData->highlights[i];
		BRegion region;
		GetTextRegion(span.start, span.end, &region);
		if (!region.Frame().Intersects(updateRect))
			continue;
		rgb_color color = span.color;
		color.alpha = dark ? 110 : 255;
		SetHighColor(color);
		FillRegion(&region);
	}
	PopState();
}


void
BRichTextView::KeyDown(const char* bytes, int32 numBytes)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (numBytes == 1 && start == end && IsEditable()
		&& (bytes[0] == B_BACKSPACE || bytes[0] == B_DELETE)) {
		// A picture goes as one character: select it, and BTextView
		// deletes the selection (with Undo).
		int32 imageStart;
		int32 imageEnd;
		int32 at = bytes[0] == B_BACKSPACE ? start - kImageCharLength : start;
		if (at >= 0 && _ImageAt(at) >= 0
			&& _ImageGroup(at, &imageStart, &imageEnd)) {
			BTextView::Select(imageStart, imageEnd);
			BTextView::KeyDown(bytes, numBytes);
			return;
		}
	}
	if (numBytes == 1 && start == end && IsEditable()
		&& (bytes[0] == B_ENTER || bytes[0] == B_BACKSPACE)) {
		int32 paragraph = _ParagraphStart(start);
		rich_text_list list;
		int32 number = 0;
		int32 label = _LabelLength(paragraph, &list, &number);
		if (label > 0 && start == paragraph + label
			&& (bytes[0] == B_BACKSPACE
				|| _ParagraphEnd(paragraph) == start)) {
			// Backspace right after the label, or Return in an empty
			// item: the paragraph leaves the list.
			Delete(paragraph, paragraph + label);
			Select(paragraph, paragraph);
			_ResetUndo();
			_Changed();
			return;
		}
		if (label > 0 && bytes[0] == B_ENTER && start >= paragraph + label) {
			BTextView::KeyDown(bytes, numBytes);
			BString next;
			if (list == B_RICH_TEXT_BULLETS)
				next = kBulletLabel;
			else
				next << number + 1 << ".\t";
			GetSelection(&start, &end);
			BFont font;
			rgb_color color;
			GetFontAndColor(paragraph + label, &font, &color);
			text_run_array run;
			run.count = 1;
			run.runs[0].offset = 0;
			run.runs[0].font = font;
			run.runs[0].color = color;
			Insert(start, next.String(), next.Length(), &run);
			Select(start + next.Length(), start + next.Length());
			_ResetUndo();
			_Changed();
			return;
		}
	}
	BTextView::KeyDown(bytes, numBytes);
}


void
BRichTextView::MessageReceived(BMessage* message)
{
	if (message->WasDropped() && IsEditable()
		&& message->HasData(kRichTextType, B_MIME_TYPE)) {
		// The text with its pictures, which get numbers of this view, and
		// its highlights and links, which InsertText() puts in; BTextView
		// then drops it as it does (with Undo, and a move inside the view).
		BString text;
		text_run_array* runs = NULL;
		if (_ReadRichText(message, &text, &runs) == B_OK) {
			message->RemoveName("text/plain");
			message->RemoveName(kRunArrayType);
			message->AddData("text/plain", B_MIME_TYPE, text.String(),
				text.Length());
			if (runs != NULL) {
				message->AddData(kRunArrayType, B_MIME_TYPE, runs,
					run_array_size(runs->count));
			}
			FreeRunArray(runs);
		}
		BTextView::MessageReceived(message);
		fData->pastedLength = -1;
		return;
	}

	switch (message->what) {
		case kMsgReplaceWord:
		{
			int32 start;
			int32 end;
			const char* text;
			const char* word;
			if (message->FindInt32("start", &start) != B_OK
				|| message->FindInt32("end", &end) != B_OK
				|| message->FindString("text", &text) != B_OK
				|| message->FindString("word", &word) != B_OK
				|| start < 0 || end > TextLength() || start >= end) {
				break;
			}
			// Only when the word is still where the menu found it.
			if (BString(Text() + start, end - start) != word)
				break;
			BFont font;
			rgb_color color;
			GetFontAndColor(start, &font, &color);
			text_run_array run;
			run.count = 1;
			run.runs[0].offset = 0;
			run.runs[0].font = font;
			run.runs[0].color = color;
			Delete(start, end);
			Insert(start, text, strlen(text), &run);
			int32 caret = start + strlen(text);
			Select(caret, caret);
			_ResetUndo();
			_Changed();
			break;
		}
		case BSpellingKit::B_SPELL_ADD_WORD:
		case BSpellingKit::B_SPELL_IGNORE_WORD:
		{
			const char* word;
			if (message->FindString("word", &word) != B_OK)
				break;
			if (message->what == BSpellingKit::B_SPELL_ADD_WORD)
				r5_spell_add_word(word);
			else if (fData->checker != NULL)
				fData->checker->Ignore(word);
			Invalidate();
			break;
		}
		default:
			BTextView::MessageReceived(message);
			break;
	}
}


void
BRichTextView::MouseDown(BPoint where)
{
	uint32 buttons = 0;
	if (Window() != NULL && Window()->CurrentMessage() != NULL)
		Window()->CurrentMessage()->FindInt32("buttons", (int32*)&buttons);
	if (buttons == B_SECONDARY_MOUSE_BUTTON && _ShowSpellingMenu(where))
		return;
	BTextView::MouseDown(where);
}


void
BRichTextView::MakeFocus(bool focus)
{
	BTextView::MakeFocus(focus);
	// The word at the caret is checked once the caret leaves.
	if (fData->checker != NULL)
		Invalidate();
}


void
BRichTextView::Select(int32 startOffset, int32 endOffset)
{
	if (fData == NULL || fData->images.empty()) {
		BTextView::Select(startOffset, endOffset);
		if (fData == NULL)
			return;
	} else {
		// The caret and the ends of a selection go around a picture, not
		// into it: the caret to the side it came from.
		int32 imageStart;
		int32 imageEnd;
		bool startInside = startOffset >= kImageCharLength
			&& _ImageAt(startOffset - kImageCharLength) >= 0
			&& _ImageAt(startOffset)
				== _ImageAt(startOffset - kImageCharLength)
			&& _ImageGroup(startOffset, &imageStart, &imageEnd);
		if (startOffset == endOffset) {
			if (startInside) {
				startOffset = fData->lastCaret <= imageStart ? imageEnd
					: imageStart;
				endOffset = startOffset;
			}
		} else {
			if (startInside)
				startOffset = imageStart;
			if (endOffset >= kImageCharLength
				&& _ImageAt(endOffset - kImageCharLength) >= 0
				&& _ImageAt(endOffset)
					== _ImageAt(endOffset - kImageCharLength)
				&& _ImageGroup(endOffset, &imageStart, &imageEnd)) {
				endOffset = imageEnd;
			}
		}
		BTextView::Select(startOffset, endOffset);
	}

	// Typing goes on in the highlight of the character before the caret.
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start == end && start != fData->lastCaret
		&& start >= kImageCharLength
		&& _ImageAt(start - kImageCharLength) >= 0) {
		// Right after a picture, typing has the look of the text around
		// it, not the picture's.
		BFont font;
		rgb_color color;
		_PlainLook(start, &font, &color);
		SetFontAndColor(&font, B_FONT_ALL, &color);
	}
	if (start == end)
		fData->lastCaret = start;
	if (start == end) {
		fData->typingHighlight = make_color(0, 0, 0, 0);
		for (size_t i = 0; i < fData->highlights.size(); i++) {
			const HighlightSpan& span = fData->highlights[i];
			if (start > span.start && start <= span.end) {
				fData->typingHighlight = span.color;
				break;
			}
		}
	}
	_Changed(false);
}


void
BRichTextView::InsertText(const char* text, int32 length, int32 offset,
	const text_run_array* runs)
{
	if (fData == NULL) {
		BTextView::InsertText(text, length, offset, runs);
		return;
	}

	// Typing right after a link is not part of it, and does not look it.
	bool typed = runs == NULL;
	text_run_array plain;
	if (typed) {
		for (size_t i = 0; i < fData->links.size(); i++) {
			const LinkSpan& link = fData->links[i];
			if (link.end != offset || link.start >= offset)
				continue;
			BFont font;
			GetFontAndColor(link.start, &font, NULL);
			font.SetFace(with_face(font.Face(), B_UNDERSCORE_FACE, false));
			plain.count = 1;
			plain.runs[0].offset = 0;
			plain.runs[0].font = font;
			plain.runs[0].color = link.color;
			runs = &plain;
			break;
		}
	}

	if (runs == NULL && ((offset >= kImageCharLength
			&& _ImageAt(offset - kImageCharLength) >= 0)
		|| _ImageAt(offset) >= 0)) {
		// Typed at or right after a picture: the look of the text before
		// it, with a face chosen at the caret; never the picture's run.
		BFont caret;
		uint32 mode = 0;
		rgb_color caretColor;
		GetFontAndColor(&caret, &mode, &caretColor);
		if (image_id(caretColor) >= 0) {
			BFont font;
			rgb_color color;
			_PlainLook(offset, &font, &color);
			font.SetFace(caret.Face());
			plain.count = 1;
			plain.runs[0].offset = 0;
			plain.runs[0].font = font;
			plain.runs[0].color = color;
			runs = &plain;
		}
	}

	BTextView::InsertText(text, length, offset, runs);
	shift_on_insert(fData->highlights, offset, length);
	shift_on_insert(fData->links, offset, length);
	_CheckImages(offset, offset + length);
	if (length == fData->pastedLength) {
		// Pasted or dropped: with its own highlights and links, not those
		// of the text around it.
		fData->pastedLength = -1;
		put_spans(fData->highlights, fData->pastedHighlights, offset, length);
		join_highlights(fData->highlights);
		put_spans(fData->links, fData->pastedLinks, offset, length);
	} else if (typed && fData->typingHighlight.alpha != 0) {
		HighlightSpan span = { offset, offset + length,
			fData->typingHighlight };
		cut_range(fData->highlights, offset, offset + length);
		fData->highlights.push_back(span);
		join_highlights(fData->highlights);
	}
	_Changed();
}


void
BRichTextView::DeleteText(int32 fromOffset, int32 toOffset)
{
	BTextView::DeleteText(fromOffset, toOffset);
	if (fData == NULL)
		return;
	shift_on_delete(fData->highlights, fromOffset, toOffset);
	shift_on_delete(fData->links, fromOffset, toOffset);
	_Changed();
}


// #pragma mark - Clipboard and drag


void
BRichTextView::Copy(BClipboard* clipboard)
{
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	// BTextView::Cut() copies with this too.
	if (fData == NULL || !_IsRich(start, end)) {
		BTextView::Copy(clipboard);
		return;
	}
	if (!clipboard->Lock())
		return;
	clipboard->Clear();
	BMessage* clip = clipboard->Data();
	if (clip != NULL) {
		_AddClipData(clip, start, end);
		clipboard->Commit();
	}
	clipboard->Unlock();
}


void
BRichTextView::Paste(BClipboard* clipboard)
{
	if (!IsEditable() || !clipboard->Lock())
		return;
	BString text;
	text_run_array* runs = NULL;
	BMessage* clip = clipboard->Data();
	bool rich = clip != NULL && clip->HasData(kRichTextType, B_MIME_TYPE)
		&& _ReadRichText(clip, &text, &runs) == B_OK;
	clipboard->Unlock();
	if (!rich) {
		BTextView::Paste(clipboard);
		return;
	}

	// BTextView pastes from a clipboard, with Undo: give it one that
	// holds the text with this view's numbers for the pictures.
	BClipboard own("x-vnd.R5-rich-text-paste", true);
	if (own.Lock()) {
		own.Clear();
		BMessage* data = own.Data();
		if (data != NULL) {
			data->AddData("text/plain", B_MIME_TYPE, text.String(),
				text.Length());
			if (runs != NULL) {
				data->AddData(kRunArrayType, B_MIME_TYPE, runs,
					run_array_size(runs->count));
			}
			own.Commit();
		}
		own.Unlock();
		BTextView::Paste(&own);
	}
	fData->pastedLength = -1;
	FreeRunArray(runs);
}


void
BRichTextView::GetDragParameters(BMessage* drag, BBitmap** bitmap,
	BPoint* point, BHandler** handler)
{
	BTextView::GetDragParameters(drag, bitmap, point, handler);
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (drag == NULL || fData == NULL || !_IsRich(start, end))
		return;
	drag->RemoveName("text/plain");
	drag->RemoveName(kRunArrayType);
	_AddClipData(drag, start, end);
}


bool
BRichTextView::_IsRich(int32 start, int32 end) const
{
	int32 imageStart;
	if (_FindImage(start, &imageStart, NULL) >= 0 && imageStart < end)
		return true;
	for (size_t i = 0; i < fData->highlights.size(); i++) {
		if (fData->highlights[i].start < end
			&& fData->highlights[i].end > start) {
			return true;
		}
	}
	for (size_t i = 0; i < fData->links.size(); i++) {
		if (fData->links[i].start < end && fData->links[i].end > start)
			return true;
	}
	return false;
}


void
BRichTextView::_AddClipData(BMessage* clip, int32 start, int32 end) const
{
	// For every program: the text with each picture as its name in
	// brackets, in the look of the text before it.
	BString plain;
	std::vector<text_run> plainRuns;
	int32 count = 0;
	text_run_array* runs = RunArray(start, end, &count);
	for (int32 offset = start; offset < end;) {
		int32 imageStart;
		int32 imageEnd;
		int32 id = _ImageAt(offset);
		if (id >= 0 && _ImageGroup(offset, &imageStart, &imageEnd)) {
			const BString& name = fData->images[id].name;
			text_run run;
			run.offset = plain.Length();
			_PlainLook(imageStart, &run.font, &run.color);
			plainRuns.push_back(run);
			plain << '[' << (name.IsEmpty() ? "image" : name.String())
				<< ']';
			offset = std::min(imageEnd, end);
			continue;
		}
		int32 next = end;
		if (_FindImage(offset, &imageStart, &imageEnd) >= 0)
			next = std::min(next, imageStart);
		// The runs of this piece, moved to where it is in the plain text.
		if (runs != NULL) {
			for (int32 r = 0; r < runs->count; r++) {
				int32 runStart = start + runs->runs[r].offset;
				int32 runEnd = r + 1 < runs->count
					? start + runs->runs[r + 1].offset : end;
				if (runEnd <= offset || runStart >= next)
					continue;
				text_run run = runs->runs[r];
				run.offset = plain.Length() + std::max(runStart, offset)
					- offset;
				if (image_id(run.color) >= 0)
					_PlainLook(std::max(runStart, offset), &run.font,
						&run.color);
				plainRuns.push_back(run);
			}
		}
		plain.Append(Text() + offset, next - offset);
		offset = next;
	}

	clip->AddData("text/plain", B_MIME_TYPE, plain.String(), plain.Length());
	if (!plainRuns.empty()) {
		size_t size = run_array_size(plainRuns.size());
		text_run_array* array = (text_run_array*)malloc(size);
		if (array != NULL) {
			array->count = plainRuns.size();
			for (size_t i = 0; i < plainRuns.size(); i++)
				array->runs[i] = plainRuns[i];
			clip->AddData(kRunArrayType, B_MIME_TYPE, array, size);
			free(array);
		}
	}

	// For a rich text view: the text itself, its runs, its highlights and
	// links, and its pictures.
	BMessage rich;
	rich.AddString("text", BString(Text() + start, end - start));
	if (runs != NULL) {
		int32 flatSize = 0;
		void* flat = FlattenRunArray(runs, &flatSize);
		if (flat != NULL) {
			rich.AddData("runs", B_RAW_TYPE, flat, flatSize);
			free(flat);
		}
	}
	FreeRunArray(runs);
	if (add_spans(&rich, fData->highlights, fData->links, start, end) == B_OK
		&& _AddImages(&rich, start, end) == B_OK) {
		BMallocIO flat;
		if (rich.Flatten(&flat) == B_OK) {
			clip->AddData(kRichTextType, B_MIME_TYPE, flat.Buffer(),
				flat.BufferLength());
		}
	}
}


status_t
BRichTextView::_ReadRichText(const BMessage* clip, BString* text,
	text_run_array** _runs)
{
	const void* data;
	ssize_t size;
	BMessage rich;
	const char* string;
	if (clip->FindData(kRichTextType, B_MIME_TYPE, &data, &size) != B_OK
		|| size <= 0 || unflatten_bounded(&rich, data, size) != B_OK
		|| rich.FindString("text", &string) != B_OK) {
		return B_BAD_VALUE;
	}
	text_run_array* runs = NULL;
	if (rich.FindData("runs", B_RAW_TYPE, &data, &size) == B_OK)
		runs = BDocumentKit::unflatten_run_array(data, size);
	_TakeImages(&rich, runs);
	*text = string;
	fData->pastedLength = text->Length();
	take_spans(&rich, text->Length(), fData->pastedHighlights,
		fData->pastedLinks);
	*_runs = runs;
	return B_OK;
}


status_t
BRichTextView::_AddImages(BMessage* message, int32 from, int32 to) const
{
	std::map<int32, bool> saved;
	status_t status = B_OK;
	int32 start;
	int32 end;
	for (int32 offset = from, id; status == B_OK
			&& (id = _FindImage(offset, &start, &end)) >= 0 && start < to;
			offset = end) {
		if (saved[id])
			continue;
		saved[id] = true;
		const ImageInfo& info = fData->images[id];
		BMessage bitmap;
		font_family family;
		font_style style;
		info.font.GetFamilyAndStyle(&family, &style);
		status = info.bitmap->Archive(&bitmap);
		if (status == B_OK)
			status = message->AddInt32("image:id", id);
		if (status == B_OK)
			status = message->AddString("image:source", info.source);
		if (status == B_OK)
			status = message->AddString("image:name", info.name);
		if (status == B_OK)
			status = message->AddString("image:family", family);
		if (status == B_OK)
			status = message->AddString("image:style", style);
		if (status == B_OK)
			status = message->AddFloat("image:size", info.font.Size());
		if (status == B_OK)
			status = message->AddFloat("image:width", info.width);
		if (status == B_OK)
			status = message->AddFloat("image:height", info.height);
		if (status == B_OK)
			status = message->AddMessage("image:bitmap", &bitmap);
	}
	return status;
}


void
BRichTextView::_TakeImages(const BMessage* message, text_run_array* runs)
{
	// Every picture gets a new number of the program, and the runs that
	// named it the old one name the new one. A run whose picture did not
	// come along keeps an unknown number; InsertText() gives it the look
	// of the text.
	std::map<int32, int32> renamed;
	int32 id;
	for (int32 i = 0; message->FindInt32("image:id", i, &id) == B_OK; i++) {
		BMessage archive;
		const char* family;
		const char* style;
		if (id <= 0 || id > kMaxImageID || renamed.count(id) != 0
			|| message->FindMessage("image:bitmap", i, &archive) != B_OK
			|| message->FindString("image:family", i, &family) != B_OK
			|| message->FindString("image:style", i, &style) != B_OK) {
			continue;
		}
		ImageInfo info;
		info.bitmap = new(std::nothrow) BBitmap(&archive);
		if (info.bitmap == NULL || !info.bitmap->IsValid()
			|| info.bitmap->Bounds().Width() >= kMaxImageSide
			|| info.bitmap->Bounds().Height() >= kMaxImageSide) {
			delete info.bitmap;
			continue;
		}
		int32 newID = next_image_id();
		if (newID < 0) {
			delete info.bitmap;
			break;
		}
		info.font.SetFamilyAndStyle(family, style);
		info.font.SetSize(message->GetFloat("image:size", i, 12));
		info.source = message->GetString("image:source", i, "");
		info.name = message->GetString("image:name", i, "");
		info.width = info.bitmap->Bounds().Width() + 1;
		info.height = info.bitmap->Bounds().Height() + 1;
		fData->images[newID] = info;
		renamed[id] = newID;
	}
	if (runs == NULL)
		return;
	for (int32 r = 0; r < runs->count; r++) {
		int32 old = image_id(runs->runs[r].color);
		if (old < 0)
			continue;
		std::map<int32, int32>::iterator found = renamed.find(old);
		// Not one of the pictures that came: a number no picture has.
		runs->runs[r].color = image_color(found != renamed.end()
			? found->second : 0);
	}
}


// #pragma mark - Pictures


status_t
BRichTextView::InsertImage(const BBitmap* picture, const char* source,
	const char* name)
{
	if (picture == NULL || !picture->IsValid())
		return B_BAD_VALUE;

	// No wider than the text, and no taller than that width.
	float maxWidth = TextRect().Width() - 2;
	if (maxWidth < 64)
		maxWidth = roundf(480 * be_plain_font->Size() / 12);
	float width = picture->Bounds().Width() + 1;
	float height = picture->Bounds().Height() + 1;
	float scale = std::min(1.0f, std::min(maxWidth / width,
		maxWidth / height));
	width = std::max(1.0f, floorf(width * scale));
	height = std::max(1.0f, floorf(height * scale));

	// The run's line is exactly the picture's height (BTextView's line is
	// ascent, descent and leading); its spaces make the width.
	BFont font(be_plain_font);
	font.SetFace(B_REGULAR_FACE);
	font.SetSize(100);
	font_height fontHeight;
	font.GetHeight(&fontHeight);
	float lineRatio = (fontHeight.ascent + fontHeight.descent
		+ fontHeight.leading) / 100;
	if (lineRatio <= 0)
		return B_ERROR;
	font.SetSize(height / lineRatio);
	float em = font.StringWidth(kEmSpace);
	float hair = font.StringWidth(kHairSpace);
	if (em <= 0.5f)
		return B_ERROR;
	int32 ems = (int32)floorf(width / em);
	float rest = width - ems * em;
	int32 hairs = 0;
	if (rest > 0.5f) {
		if (hair > 0.5f)
			hairs = (int32)ceilf(rest / hair);
		else
			ems++;
	}
	if (ems + hairs == 0)
		ems = 1;
	BString spaces;
	for (int32 i = 0; i < ems; i++)
		spaces << kEmSpace;
	for (int32 i = 0; i < hairs; i++)
		spaces << kHairSpace;

	int32 id = next_image_id();
	if (id < 0)
		return B_NO_MEMORY;
	ImageInfo info;
	info.bitmap = scaled_copy(picture, width, height);
	if (info.bitmap == NULL)
		return B_NO_MEMORY;
	info.source = source;
	info.name = name;
	info.font = font;
	info.width = width;
	info.height = height;
	fData->images[id] = info;

	text_run_array run;
	run.count = 1;
	run.runs[0].offset = 0;
	run.runs[0].font = font;
	run.runs[0].color = image_color(id);
	int32 start;
	int32 end;
	GetSelection(&start, &end);
	if (start != end)
		Delete(start, end);
	Insert(start, spaces.String(), spaces.Length(), &run);
	BTextView::Select(start + spaces.Length(), start + spaces.Length());
	fData->lastCaret = -1;
	Select(start + spaces.Length(), start + spaces.Length());
	_ResetUndo();
	Invalidate();
	_Changed();
	return B_OK;
}


int32
BRichTextView::CountImages() const
{
	int32 count = 0;
	int32 start;
	int32 end;
	for (int32 offset = 0; _FindImage(offset, &start, &end) >= 0;
			offset = end) {
		count++;
	}
	return count;
}


status_t
BRichTextView::GetImageAt(int32 index, BString* source, BString* name,
	BBitmap** _picture) const
{
	int32 start;
	int32 end;
	int32 id;
	for (int32 offset = 0; (id = _FindImage(offset, &start, &end)) >= 0;
			offset = end) {
		if (index-- > 0)
			continue;
		std::map<int32, ImageInfo>::const_iterator found
			= fData->images.find(id);
		if (source != NULL)
			*source = found->second.source;
		if (name != NULL)
			*name = found->second.name;
		if (_picture != NULL) {
			*_picture = new(std::nothrow) BBitmap(found->second.bitmap);
			if (*_picture == NULL || (*_picture)->InitCheck() != B_OK) {
				delete *_picture;
				*_picture = NULL;
				return B_NO_MEMORY;
			}
		}
		return B_OK;
	}
	return B_BAD_INDEX;
}


bool
BRichTextView::CanEndLine(int32 offset)
{
	// BTextView asks byte by byte. A line may end before and after a
	// picture, never inside it.
	if (fData != NULL && !fData->images.empty()) {
		for (int32 back = 0; back < kImageCharLength; back++) {
			int32 at = offset - back;
			if (at < 0)
				break;
			int32 id = _ImageAt(at);
			if (id < 0)
				continue;
			if (back < kImageCharLength - 1)
				return false;
			return _ImageAt(at + kImageCharLength) != id;
		}
		if (offset + 1 < TextLength()
			&& ((uint8)ByteAt(offset + 1) & 0xc0) != 0x80
			&& _ImageAt(offset + 1) >= 0) {
			return true;
		}
	}
	return BTextView::CanEndLine(offset);
}


int32
BRichTextView::_ImageAt(int32 offset) const
{
	if (fData == NULL || fData->images.empty() || offset < 0
		|| offset + kImageCharLength > TextLength()
		|| (uint8)ByteAt(offset) != 0xe2 || (uint8)ByteAt(offset + 1) != 0x80
		|| ((uint8)ByteAt(offset + 2) != 0x83
			&& (uint8)ByteAt(offset + 2) != 0x8a)) {
		return -1;
	}
	BFont font;
	rgb_color color;
	GetFontAndColor(offset, &font, &color);
	int32 id = image_id(color);
	if (id < 0 || fData->images.find(id) == fData->images.end())
		return -1;
	return id;
}


bool
BRichTextView::_ImageGroup(int32 offset, int32* _start, int32* _end) const
{
	int32 id = _ImageAt(offset);
	if (id < 0)
		return false;
	int32 start = offset;
	while (start >= kImageCharLength
		&& _ImageAt(start - kImageCharLength) == id) {
		start -= kImageCharLength;
	}
	int32 end = offset + kImageCharLength;
	while (_ImageAt(end) == id)
		end += kImageCharLength;
	*_start = start;
	*_end = end;
	return true;
}


int32
BRichTextView::_FindImage(int32 from, int32* _start, int32* _end) const
{
	if (fData == NULL || fData->images.empty())
		return -1;
	const char* text = Text();
	int32 length = TextLength();
	for (int32 offset = std::max(from, (int32)0);
			offset + kImageCharLength <= length; offset++) {
		const char* found = (const char*)memchr(text + offset, 0xe2,
			length - offset);
		if (found == NULL)
			return -1;
		offset = found - text;
		int32 id = _ImageAt(offset);
		if (id < 0)
			continue;
		int32 end = offset + kImageCharLength;
		while (_ImageAt(end) == id)
			end += kImageCharLength;
		if (_start != NULL)
			*_start = offset;
		if (_end != NULL)
			*_end = end;
		return id;
	}
	return -1;
}


void
BRichTextView::_PlainLook(int32 offset, BFont* font, rgb_color* color) const
{
	// The text before the picture, else the text after it, else the
	// view's own look.
	rgb_color found;
	int32 limit = 65536;
	for (int32 at = offset - 1; at >= 0 && limit-- > 0; at--) {
		if (((uint8)ByteAt(at) & 0xc0) == 0x80)
			continue;
		GetFontAndColor(at, font, &found);
		if (image_id(found) < 0) {
			*color = found;
			return;
		}
	}
	limit = 65536;
	for (int32 at = offset; at < TextLength() && limit-- > 0; at++) {
		if (((uint8)ByteAt(at) & 0xc0) == 0x80)
			continue;
		GetFontAndColor(at, font, &found);
		if (image_id(found) < 0) {
			*color = found;
			return;
		}
	}
	GetFont(font);
	*color = ui_color(B_DOCUMENT_TEXT_COLOR);
}


void
BRichTextView::_KeepImages(int32 start, int32 end, BMessage* kept) const
{
	int32 imageStart;
	int32 imageEnd;
	int32 id;
	for (int32 offset = start; offset < end
			&& (id = _FindImage(offset, &imageStart, &imageEnd)) >= 0
			&& imageStart < end; offset = imageEnd) {
		kept->AddInt32("start", imageStart);
		kept->AddInt32("end", imageEnd);
		kept->AddInt32("id", id);
	}
}


void
BRichTextView::_RestoreImages(const BMessage* kept)
{
	int32 start;
	int32 end;
	int32 id;
	for (int32 i = 0; kept->FindInt32("start", i, &start) == B_OK
			&& kept->FindInt32("end", i, &end) == B_OK
			&& kept->FindInt32("id", i, &id) == B_OK; i++) {
		std::map<int32, ImageInfo>::iterator found = fData->images.find(id);
		if (found == fData->images.end())
			continue;
		rgb_color color = image_color(id);
		SetFontAndColor(start, end, &found->second.font, B_FONT_ALL, &color);
	}
	if (!kept->IsEmpty())
		Invalidate();
}


void
BRichTextView::_CheckImages(int32 start, int32 end)
{
	// What came in with a picture's run but is not one of its spaces (or
	// names a picture this view does not have) gets the look of the text.
	int32 count = 0;
	text_run_array* runs = RunArray(start, end, &count);
	if (runs == NULL)
		return;
	BMessage wrong;
	for (int32 r = 0; r < runs->count; r++) {
		if (image_id(runs->runs[r].color) < 0)
			continue;
		int32 runStart = start + runs->runs[r].offset;
		int32 runEnd = r + 1 < runs->count
			? start + runs->runs[r + 1].offset : end;
		for (int32 at = runStart; at < runEnd; at++) {
			if (((uint8)ByteAt(at) & 0xc0) == 0x80)
				continue;
			if (_ImageAt(at) >= 0) {
				at += kImageCharLength - 1;
				continue;
			}
			wrong.AddInt32("at", at);
		}
	}
	FreeRunArray(runs);
	int32 at;
	for (int32 i = 0; wrong.FindInt32("at", i, &at) == B_OK; i++) {
		int32 next = at + 1;
		while (next < TextLength() && ((uint8)ByteAt(next) & 0xc0) == 0x80)
			next++;
		BFont font;
		rgb_color color;
		_PlainLook(at, &font, &color);
		SetFontAndColor(at, next, &font, B_FONT_ALL, &color);
	}
}


void
BRichTextView::_DrawImages(BRect updateRect)
{
	if (fData->images.empty())
		return;
	int32 selectionStart;
	int32 selectionEnd;
	GetSelection(&selectionStart, &selectionEnd);

	// From the start of the picture the top of the area is in.
	int32 from = OffsetAt(BPoint(Bounds().left, updateRect.top));
	int32 groupStart;
	int32 groupEnd;
	if (from >= kImageCharLength && _ImageAt(from - kImageCharLength) >= 0
		&& _ImageGroup(from - kImageCharLength, &groupStart, &groupEnd)) {
		from = groupStart;
	}
	int32 to = OffsetAt(BPoint(Bounds().right, updateRect.bottom));

	PushState();
	int32 id;
	for (int32 offset = from; offset <= to
			&& (id = _FindImage(offset, &groupStart, &groupEnd)) >= 0
			&& groupStart <= to; offset = groupEnd) {
		const ImageInfo& info = fData->images[id];
		float lineHeight = 0;
		BPoint top = PointAt(groupStart, &lineHeight);
		// At the bottom of its line, which is as high as the picture.
		BRect frame(top.x, top.y + lineHeight - info.height,
			top.x + info.width - 1, top.y + lineHeight - 1);
		if (!frame.Intersects(updateRect))
			continue;
		SetDrawingMode(B_OP_ALPHA);
		SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		DrawBitmap(info.bitmap, frame.LeftTop());
		if (groupStart < selectionEnd && groupEnd > selectionStart) {
			// Chosen: a tint of the selection colour over it.
			rgb_color tint = ui_color(B_NAVIGATION_BASE_COLOR);
			tint.alpha = 110;
			SetBlendingMode(B_CONSTANT_ALPHA, B_ALPHA_OVERLAY);
			SetHighColor(tint);
			FillRect(frame);
		}
	}
	PopState();
}


void
BRichTextView::_Changed(bool modified)
{
	BMessage notice;
	notice.AddBool("modified", modified);
	SendNotices(B_RICH_TEXT_CHANGED, &notice);
}


void
BRichTextView::_ResetUndo()
{
	// Insert() and Delete() do not go into BTextView's undo, so what it
	// kept no longer fits the text.
	if (DoesUndo()) {
		SetDoesUndo(false);
		SetDoesUndo(true);
	}
}


void BRichTextView::_ReservedRichTextView1() {}
void BRichTextView::_ReservedRichTextView2() {}
void BRichTextView::_ReservedRichTextView3() {}
void BRichTextView::_ReservedRichTextView4() {}


}	// namespace BAppearanceKit
