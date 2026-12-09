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

#include <Message.h>
#include <MenuItem.h>
#include <PopUpMenu.h>
#include <Region.h>
#include <String.h>
#include <Window.h>

#include <R5Spelling.h>

#include <algorithm>
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>


namespace BAppearanceKit {


static const uint32 kMsgReplaceWord = 'rtRw';

static const char* kBulletLabel = "\xE2\x80\xA2\t";
static const int32 kBulletLabelLength = 4;


namespace {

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

}	// namespace


struct BRichTextView::Data {
	std::vector<HighlightSpan>		highlights;
	std::vector<LinkSpan>			links;
	rgb_color						typingHighlight;
	BSpellingKit::BSpellChecker*	checker;

	Data()
		:
		checker(NULL)
	{
		typingHighlight = make_color(0, 0, 0, 0);
	}

	~Data()
	{
		delete checker;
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
	for (int32 i = 0; i < runs->count; i++) {
		int32 runStart = start + runs->runs[i].offset;
		int32 runEnd = i + 1 < runs->count
			? start + runs->runs[i + 1].offset : end;
		BFont font(runs->runs[i].font);
		font.SetFace(with_face(font.Face(), face, on));
		SetFontAndColor(runStart, runEnd, &font, B_FONT_FACE);
	}
	FreeRunArray(runs);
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
	for (int32 i = 0; i < runs->count; i++) {
		int32 runStart = start + runs->runs[i].offset;
		int32 runEnd = i + 1 < runs->count
			? start + runs->runs[i + 1].offset : end;
		BFont font(runs->runs[i].font);
		font.SetFamilyAndFace(family, font.Face());
		SetFontAndColor(runStart, runEnd, &font, B_FONT_FAMILY_AND_STYLE);
	}
	FreeRunArray(runs);
	_Changed();
}


void
BRichTextView::SetTextSize(float size)
{
	if (size <= 0)
		return;
	BFont font;
	font.SetSize(size);
	SetFontAndColor(&font, B_FONT_SIZE);
	_Changed();
}


void
BRichTextView::SetTextColor(rgb_color color)
{
	color.alpha = 255;
	BFont font;
	SetFontAndColor(&font, 0, &color);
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
	memset(format, 0, sizeof(*format));

	int32 start;
	int32 end;
	GetSelection(&start, &end);
	BFont font;
	uint32 mode = 0;
	rgb_color color;
	bool sameColor;
	GetFontAndColor(&font, &mode, &color, &sameColor);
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
		<< "', sans-serif; font-size: " << (int32)(baseSize + 0.5f) << "pt";
	if (Alignment() == B_ALIGN_CENTER)
		*html << "; text-align: center";
	else if (Alignment() == B_ALIGN_RIGHT)
		*html << "; text-align: right";
	*html << "\">\n";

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
		*html << (list != B_RICH_TEXT_NO_LIST ? "<li>" : "<div>");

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
	for (size_t i = 0; status == B_OK && i < fData->highlights.size(); i++) {
		const HighlightSpan& span = fData->highlights[i];
		status = content->AddInt32("highlight:start", span.start);
		if (status == B_OK)
			status = content->AddInt32("highlight:end", span.end);
		if (status == B_OK)
			status = content->AddColor("highlight:color", span.color);
	}
	for (size_t i = 0; status == B_OK && i < fData->links.size(); i++) {
		const LinkSpan& link = fData->links[i];
		status = content->AddInt32("link:start", link.start);
		if (status == B_OK)
			status = content->AddInt32("link:end", link.end);
		if (status == B_OK)
			status = content->AddString("link:url", link.url);
		if (status == B_OK)
			status = content->AddColor("link:color", link.color);
	}
	if (status == B_OK)
		status = content->AddInt32("align", Alignment());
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
		runs = UnflattenRunArray(flat);
	fData->highlights.clear();
	fData->links.clear();
	SetText(text, runs);
	FreeRunArray(runs);

	int32 length = TextLength();
	int32 start;
	int32 end;
	rgb_color color;
	for (int32 i = 0; content->FindInt32("highlight:start", i, &start) == B_OK
			&& content->FindInt32("highlight:end", i, &end) == B_OK
			&& content->FindColor("highlight:color", i, &color) == B_OK;
		i++) {
		start = std::max(start, (int32)0);
		end = std::min(end, length);
		if (start < end) {
			HighlightSpan span = { start, end, color };
			fData->highlights.push_back(span);
		}
	}
	join_highlights(fData->highlights);
	const char* url;
	for (int32 i = 0; content->FindInt32("link:start", i, &start) == B_OK
			&& content->FindInt32("link:end", i, &end) == B_OK
			&& content->FindString("link:url", i, &url) == B_OK
			&& content->FindColor("link:color", i, &color) == B_OK;
		i++) {
		start = std::max(start, (int32)0);
		end = std::min(end, length);
		if (start < end) {
			LinkSpan link;
			link.start = start;
			link.end = end;
			link.url = url;
			link.color = color;
			fData->links.push_back(link);
		}
	}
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
	BTextView::Select(startOffset, endOffset);
	if (fData == NULL)
		return;

	// Typing goes on in the highlight of the character before the caret.
	int32 start;
	int32 end;
	GetSelection(&start, &end);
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

	BTextView::InsertText(text, length, offset, runs);
	shift_on_insert(fData->highlights, offset, length);
	shift_on_insert(fData->links, offset, length);
	if (typed && fData->typingHighlight.alpha != 0) {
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
