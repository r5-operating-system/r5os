/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DocumentLayout.h"

#include <FindDirectory.h>
#include <Path.h>
#include <Shape.h>
#include <String.h>
#include <View.h>

#include <document/Block.h>
#include <document/Document.h>
#include <document/Flow.h>
#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

#include <hb-ot.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#include <algorithm>


namespace Quill {


static const float kPageGap = 24.0f;		// points between pages
static const char* kFallbackFamily = "Noto Serif";


struct DocumentLayout::Field {
	int32			start;			// in the paragraph: one U+FFFC
	int32			length;			// its bytes in the paragraph
	int32			layoutStart;	// in the laid-out text: its value
	int32			layoutLength;
};


struct DocumentLayout::Box {
	int32			section;
	int32			block;
	int32			flow;			// document_flow
	int32			page;			// of a header or footer copy; -1
	std::vector<Field> fields;
	int32			groupFirst;		// the lines of its flow on its page:
	int32			groupEnd;		// the caret moves inside them
	std::shared_ptr<ParagraphLayout> layout;	// NULL: not a paragraph
	std::vector<character_attributes> runAttributes;
	std::string		label;			// of a list item: "•", "2."
	float			labelX;			// from the column's left
	uint64_t		hash;
	int32			firstLine;		// in fLines
};


struct DocumentLayout::LineRef {
	int32			box;
	int32			line;			// in the paragraph
	int32			page;
	float			x;				// the column's left on the canvas
	float			top;			// on the canvas
	float			bottom;
};


// #pragma mark - helpers


static uint64_t
hash_bytes(uint64_t hash, const void* data, size_t size)
{
	const uint8_t* bytes = (const uint8_t*)data;
	for (size_t i = 0; i < size; i++) {
		hash ^= bytes[i];
		hash *= 1099511628211ULL;
	}
	return hash;
}


template<typename T>
static uint64_t
hash_value(uint64_t hash, const T& value)
{
	return hash_bytes(hash, &value, sizeof(value));
}


static uint64_t
hash_string(uint64_t hash, const char* text)
{
	return hash_bytes(hash, text, strlen(text) + 1);
}


static uint16_t
layout_face(uint16 face)
{
	uint16_t bits = 0;
	if ((face & B_BOLD_FACE) != 0)
		bits |= kBoldFace;
	if ((face & B_ITALIC_FACE) != 0)
		bits |= kItalicFace;
	return bits;
}


static document_location
make_position(int32 section, int32 block, int32 offset,
	int32 flow = BDocumentKit::B_BODY_FLOW)
{
	document_location position;
	position.section = section;
	position.block = block;
	position.offset = offset;
	position.flow = flow;
	position.cell = 0;
	position.cell_block = 0;
	return position;
}


// #pragma mark - glyph outlines


struct OutlineBuilder {
	BShape*	shape;
	bool	open;
};


static void
outline_move_to(hb_draw_funcs_t*, void* data, hb_draw_state_t*, float x,
	float y, void*)
{
	OutlineBuilder* builder = (OutlineBuilder*)data;
	if (builder->open)
		builder->shape->Close();
	builder->shape->MoveTo(BPoint(x / 64, -y / 64));
	builder->open = true;
}


static void
outline_line_to(hb_draw_funcs_t*, void* data, hb_draw_state_t*, float x,
	float y, void*)
{
	((OutlineBuilder*)data)->shape->LineTo(BPoint(x / 64, -y / 64));
}


static void
outline_cubic_to(hb_draw_funcs_t*, void* data, hb_draw_state_t*, float c1x,
	float c1y, float c2x, float c2y, float x, float y, void*)
{
	BPoint points[3] = {
		BPoint(c1x / 64, -c1y / 64),
		BPoint(c2x / 64, -c2y / 64),
		BPoint(x / 64, -y / 64)
	};
	((OutlineBuilder*)data)->shape->BezierTo(points);
}


static void
outline_quadratic_to(hb_draw_funcs_t* funcs, void* data,
	hb_draw_state_t* state, float cx, float cy, float x, float y, void* user)
{
	// A quadratic curve as the cubic that draws the same line.
	float x0 = state->current_x;
	float y0 = state->current_y;
	outline_cubic_to(funcs, data, state, x0 + 2.0f / 3 * (cx - x0),
		y0 + 2.0f / 3 * (cy - y0), x + 2.0f / 3 * (cx - x),
		y + 2.0f / 3 * (cy - y), x, y, user);
}


static void
outline_close(hb_draw_funcs_t*, void* data, hb_draw_state_t*, void*)
{
	OutlineBuilder* builder = (OutlineBuilder*)data;
	if (builder->open)
		builder->shape->Close();
	builder->open = false;
}


static hb_draw_funcs_t*
outline_funcs()
{
	static hb_draw_funcs_t* sFuncs = NULL;
	if (sFuncs == NULL) {
		sFuncs = hb_draw_funcs_create();
		hb_draw_funcs_set_move_to_func(sFuncs, outline_move_to, NULL, NULL);
		hb_draw_funcs_set_line_to_func(sFuncs, outline_line_to, NULL, NULL);
		hb_draw_funcs_set_quadratic_to_func(sFuncs, outline_quadratic_to,
			NULL, NULL);
		hb_draw_funcs_set_cubic_to_func(sFuncs, outline_cubic_to, NULL,
			NULL);
		hb_draw_funcs_set_close_path_func(sFuncs, outline_close, NULL, NULL);
		hb_draw_funcs_make_immutable(sFuncs);
	}
	return sFuncs;
}


// The outline of a glyph in points, from its pen position, y down. Fonts
// live as long as the program (FontFiles), so their address is a key.
static BShape*
glyph_outline(hb_font_t* font, uint32_t glyph)
{
	typedef std::map<std::pair<hb_font_t*, uint32_t>, BShape*> OutlineMap;
	static OutlineMap sOutlines;
	std::pair<hb_font_t*, uint32_t> key(font, glyph);
	OutlineMap::iterator found = sOutlines.find(key);
	if (found != sOutlines.end())
		return found->second;

	BShape* shape = new BShape;
	OutlineBuilder builder = { shape, false };
	hb_font_draw_glyph(font, glyph, outline_funcs(), &builder);
	if (builder.open)
		shape->Close();
	sOutlines[key] = shape;
	return shape;
}


// #pragma mark - DocumentLayout


DocumentLayout::DocumentLayout()
	:
	fEditPage(0),
	fBodyLines(0),
	fWidth(0),
	fHeight(0)
{
}


DocumentLayout::~DocumentLayout()
{
}


/*static*/ FontFiles&
DocumentLayout::Fonts()
{
	static FontFiles* sFonts = NULL;
	if (sFonts == NULL) {
		sFonts = new FontFiles;
		const directory_which folders[] = {
			B_SYSTEM_FONTS_DIRECTORY,
			B_SYSTEM_NONPACKAGED_FONTS_DIRECTORY,
			B_USER_FONTS_DIRECTORY,
			B_USER_NONPACKAGED_FONTS_DIRECTORY
		};
		for (size_t i = 0; i < sizeof(folders) / sizeof(folders[0]); i++) {
			BPath path;
			if (find_directory(folders[i], &path) == B_OK)
				sFonts->AddDirectory(path.Path());
		}
	}
	return *sFonts;
}


uint64_t
DocumentLayout::_Input(const BDocument& document, int32 section,
	int32 flow, int32 block, float width, int32 pageNumber, int32 pageCount,
	ParagraphInput& input, std::vector<character_attributes>& runAttributes,
	std::string& label, float& labelX, std::vector<Field>& fields)
{
	using namespace BDocumentKit;

	BParagraph* paragraph = static_cast<BParagraph*>(
		document.FlowAt(section, flow)->BlockAt(block));
	const character_attributes& defaults = document.DefaultAttributes();
	const char* defaultFamily = defaults.family[0] != '\0'
		? defaults.family : kFallbackFamily;
	float defaultSize = defaults.size > 0 ? defaults.size : 11;

	input = ParagraphInput();
	input.width = width;
	const paragraph_attributes& attributes = paragraph->Attributes();
	input.leftIndent = attributes.left_indent;
	input.rightIndent = attributes.right_indent;
	input.firstIndent = attributes.first_line_indent;
	input.alignment = attributes.alignment;
	input.lineSpacing = attributes.line_spacing > 0
		? attributes.line_spacing : 1.0f;
	for (int32 i = 0; i < paragraph->CountTabStops(); i++)
		input.tabs.push_back(paragraph->TabStopAt(i).position);

	// A list item: the text at the level's indent, the label hanging in
	// front of the first line.
	label.clear();
	labelX = 0;
	list_format levels[B_LIST_LEVELS];
	if (attributes.list != 0
		&& document.GetList(attributes.list, levels) == B_OK) {
		document_location where = make_position(section, block, 0, flow);
		BString text;
		document.GetListLabel(where, &text);
		const list_format& level = levels[attributes.list_level];
		input.leftIndent = attributes.left_indent + level.indent;
		input.firstIndent = 0;
		label = text.String();
		labelX = input.leftIndent - level.hanging;
	}

	// The runs; a field is its value ("#" outside a page's header and
	// footer).
	runAttributes.clear();
	fields.clear();
	int32 documentOffset = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		const BTextRun* textRun = paragraph->RunAt(i);
		character_attributes look = textRun->Attributes();
		if (look.family[0] == '\0')
			strlcpy(look.family, defaultFamily, sizeof(look.family));
		if (look.size <= 0)
			look.size = defaultSize;
		std::string piece(textRun->Text(), textRun->Length());
		if (look.field != B_FIELD_NONE) {
			int32 value = look.field == B_FIELD_PAGE_COUNT
				? pageCount : pageNumber;
			char number[16];
			if (value > 0)
				snprintf(number, sizeof(number), "%" B_PRId32, value);
			else
				strlcpy(number, "#", sizeof(number));
			Field field;
			field.start = documentOffset;
			field.layoutStart = (int32)input.text.size();
			field.layoutLength = (int32)strlen(number);
			field.length = textRun->Length();
			fields.push_back(field);
			piece = number;
		}
		LayoutRun run;
		run.start = (int32)input.text.size();
		input.text += piece;
		run.end = (int32)input.text.size();
		run.family = look.family;
		run.face = layout_face(look.face);
		run.size = look.size;
		run.language = look.language[0] != '\0'
			? look.language : document.Language();
		input.runs.push_back(run);
		runAttributes.push_back(look);
		documentOffset += textRun->Length();
	}

	uint64_t hash = 14695981039346656037ULL;
	hash = hash_string(hash, input.text.c_str());
	hash = hash_string(hash, label.c_str());
	hash = hash_value(hash, width);
	hash = hash_value(hash, input.leftIndent);
	hash = hash_value(hash, input.rightIndent);
	hash = hash_value(hash, input.firstIndent);
	hash = hash_value(hash, input.alignment);
	hash = hash_value(hash, input.lineSpacing);
	for (size_t i = 0; i < input.tabs.size(); i++)
		hash = hash_value(hash, input.tabs[i]);
	for (size_t i = 0; i < input.runs.size(); i++) {
		const LayoutRun& run = input.runs[i];
		hash = hash_value(hash, run.end);
		hash = hash_string(hash, run.family.c_str());
		hash = hash_value(hash, run.face);
		hash = hash_value(hash, run.size);
		hash = hash_string(hash, run.language.c_str());
	}
	return hash;
}


void
DocumentLayout::Layout(const BDocument& document)
{
	using namespace BDocumentKit;

	// Keep the paragraphs that did not change.
	std::map<uint64_t, Box> old;
	for (size_t i = 0; i < fBoxes.size(); i++) {
		if (fBoxes[i].layout != NULL)
			old[fBoxes[i].hash] = fBoxes[i];
	}

	fBoxes.clear();
	fSectionFirstBox.clear();
	fLines.clear();
	fPages.clear();

	float maxWidth = 0;
	for (int32 s = 0; s < document.CountSections(); s++) {
		float width = document.SectionAt(s)->PageSetup().width;
		maxWidth = std::max(maxWidth, width);
	}
	fWidth = maxWidth + 2 * kPageGap;

	float pageTop = kPageGap;
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		page_setup setup = section->PageSetup();
		float column = std::max(36.0f,
			setup.width - setup.left_margin - setup.right_margin);
		float bottom = setup.height - setup.bottom_margin;
		fSectionFirstBox.push_back((int32)fBoxes.size());

		// Every section starts on a page of its own.
		PageBox page;
		page.section = s;
		page.setup = setup;
		page.frame.Set((fWidth - setup.width) / 2, pageTop,
			(fWidth + setup.width) / 2, pageTop + setup.height);
		page.firstLine = (int32)fLines.size();
		page.lineCount = 0;
		page.flowFirstLine = 0;
		page.flowLineCount = 0;
		page.number = 1;
		fPages.push_back(page);
		float y = setup.top_margin;
		bool pageEmpty = true;

		for (int32 b = 0; b < section->CountBlocks(); b++) {
			Box box;
			box.labelX = 0;
			box.section = s;
			box.block = b;
			box.flow = B_BODY_FLOW;
			box.page = -1;
			box.groupFirst = 0;
			box.groupEnd = 0;
			box.hash = 0;
			box.firstLine = (int32)fLines.size();
			if (document.ParagraphAt(s, b) == NULL) {
				fBoxes.push_back(box);
				continue;
			}

			std::vector<character_attributes> attributes;
			ParagraphInput input;
			uint64_t hash = _Input(document, s, B_BODY_FLOW, b, column, 0, 0,
				input, attributes, box.label, box.labelX, box.fields);
			std::shared_ptr<ParagraphLayout> layout;
			std::map<uint64_t, Box>::iterator found = old.find(hash);
			if (found != old.end())
				layout = found->second.layout;
			else {
				layout.reset(new ParagraphLayout);
				layout->Layout(input, Fonts());
			}
			box.layout = layout;
			box.runAttributes = attributes;
			box.hash = hash;

			const paragraph_attributes& paragraphAttributes
				= document.ParagraphAt(s, b)->Attributes();
			if (!pageEmpty)
				y += paragraphAttributes.space_before;

			for (int32 l = 0; l < layout->CountLines(); l++) {
				const LayoutLine& line = layout->LineAt(l);
				if (!pageEmpty && y + line.height > bottom) {
					PageBox& last = fPages.back();
					last.lineCount = (int32)fLines.size() - last.firstLine;
					pageTop = last.frame.bottom + kPageGap;
					PageBox next;
					next.section = s;
					next.setup = setup;
					next.frame.Set((fWidth - setup.width) / 2, pageTop,
						(fWidth + setup.width) / 2, pageTop + setup.height);
					next.firstLine = (int32)fLines.size();
					next.lineCount = 0;
					next.flowFirstLine = 0;
					next.flowLineCount = 0;
					next.number = 1;
					fPages.push_back(next);
					y = setup.top_margin;
				}
				const PageBox& current = fPages.back();
				LineRef ref;
				ref.box = (int32)fBoxes.size();
				ref.line = l;
				ref.page = (int32)fPages.size() - 1;
				ref.x = current.frame.left + setup.left_margin;
				ref.top = current.frame.top + y;
				ref.bottom = ref.top + line.height;
				fLines.push_back(ref);
				y += line.height;
				pageEmpty = false;
			}
			y += paragraphAttributes.space_after;
			fBoxes.push_back(box);
		}

		PageBox& last = fPages.back();
		last.lineCount = (int32)fLines.size() - last.firstLine;
		pageTop = last.frame.bottom + kPageGap;
	}
	fHeight = pageTop;

	fBodyLines = (int32)fLines.size();
	for (size_t i = 0; i < fBoxes.size(); i++)
		fBoxes[i].groupEnd = fBodyLines;
	_LayoutFlows(document, old);
}


void
DocumentLayout::_LayoutFlows(const BDocument& document,
	std::map<uint64_t, Box>& old)
{
	using namespace BDocumentKit;

	fFlowFirstBox.clear();
	static const int32 kFlows[] = { B_HEADER_FLOW, B_FOOTER_FLOW };
	static const uint32 kFlags[] = { B_PAGE_HEADER, B_PAGE_FOOTER };
	int32 pageCount = (int32)fPages.size();
	int32 number = 1;
	for (int32 p = 0; p < pageCount; p++) {
		PageBox& page = fPages[p];
		const page_setup& setup = page.setup;
		if ((p == 0 || fPages[p - 1].section != page.section)
			&& setup.first_page_number > 0)
			number = setup.first_page_number;
		page.number = number++;
		page.flowFirstLine = (int32)fLines.size();
		float column = std::max(36.0f,
			setup.width - setup.left_margin - setup.right_margin);

		for (int32 f = 0; f < 2; f++) {
			BFlow* flow = document.FlowAt(page.section, kFlows[f]);
			if ((setup.flags & kFlags[f]) == 0 || flow == NULL)
				continue;
			int32 firstBox = (int32)fBoxes.size();
			int32 firstLine = (int32)fLines.size();
			fFlowFirstBox[p * 4 + kFlows[f]] = firstBox;
			float y = 0;
			for (int32 b = 0; b < flow->CountBlocks(); b++) {
				Box box;
				box.section = page.section;
				box.block = b;
				box.flow = kFlows[f];
				box.page = p;
				box.labelX = 0;
				box.hash = 0;
				box.firstLine = (int32)fLines.size();
				if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK) {
					fBoxes.push_back(box);
					continue;
				}
				std::vector<character_attributes> attributes;
				ParagraphInput input;
				uint64_t hash = _Input(document, page.section, kFlows[f], b,
					column, page.number, pageCount, input, attributes,
					box.label, box.labelX, box.fields);
				std::shared_ptr<ParagraphLayout> layout;
				std::map<uint64_t, Box>::iterator found = old.find(hash);
				if (found != old.end())
					layout = found->second.layout;
				else {
					layout.reset(new ParagraphLayout);
					layout->Layout(input, Fonts());
					Box cached = box;
					cached.layout = layout;
					old[hash] = cached;
				}
				box.layout = layout;
				box.runAttributes = attributes;
				box.hash = hash;

				const paragraph_attributes& paragraphAttributes
					= static_cast<BParagraph*>(flow->BlockAt(b))
						->Attributes();
				if (b > 0)
					y += paragraphAttributes.space_before;
				for (int32 l = 0; l < layout->CountLines(); l++) {
					const LayoutLine& line = layout->LineAt(l);
					LineRef ref;
					ref.box = (int32)fBoxes.size();
					ref.line = l;
					ref.page = p;
					ref.x = page.frame.left + setup.left_margin;
					ref.top = y;
					ref.bottom = y + line.height;
					fLines.push_back(ref);
					y += line.height;
				}
				y += paragraphAttributes.space_after;
				fBoxes.push_back(box);
			}

			// The header starts half an inch from the top of the page, the
			// footer ends half an inch from the bottom; closer when the
			// margin is smaller than an inch.
			float top = kFlows[f] == B_HEADER_FLOW
				? std::min(36.0f, setup.top_margin / 2)
				: setup.height - std::min(36.0f, setup.bottom_margin / 2) - y;
			for (int32 i = firstLine; i < (int32)fLines.size(); i++) {
				fLines[i].top += page.frame.top + top;
				fLines[i].bottom += page.frame.top + top;
			}
			for (int32 i = firstBox; i < (int32)fBoxes.size(); i++) {
				fBoxes[i].groupFirst = firstLine;
				fBoxes[i].groupEnd = (int32)fLines.size();
			}
		}
		page.flowLineCount = (int32)fLines.size() - page.flowFirstLine;
	}
}


int32
DocumentLayout::PageAt(float y) const
{
	for (size_t i = 0; i < fPages.size(); i++) {
		if (y < fPages[i].frame.bottom + kPageGap / 2)
			return (int32)i;
	}
	return fPages.empty() ? -1 : (int32)fPages.size() - 1;
}


int32
DocumentLayout::_BoxIndex(const document_location& position) const
{
	if (position.section < 0
		|| position.section >= (int32)fSectionFirstBox.size())
		return -1;
	if (position.flow != BDocumentKit::B_BODY_FLOW) {
		// The copy on the page the caret went to, else the first one.
		std::map<int32, int32>::const_iterator found
			= fFlowFirstBox.find(fEditPage * 4 + position.flow);
		if (found == fFlowFirstBox.end()) {
			for (found = fFlowFirstBox.begin();
					found != fFlowFirstBox.end(); found++) {
				if (found->first % 4 == position.flow)
					break;
			}
			if (found == fFlowFirstBox.end())
				return -1;
			fEditPage = found->first / 4;
		}
		int32 index = found->second + position.block;
		if (position.block < 0 || index >= (int32)fBoxes.size()
			|| fBoxes[index].flow != position.flow
			|| fBoxes[index].page != fBoxes[found->second].page)
			return -1;
		return index;
	}
	int32 index = fSectionFirstBox[position.section] + position.block;
	if (index < 0 || index >= (int32)fBoxes.size()
		|| fBoxes[index].section != position.section
		|| fBoxes[index].flow != BDocumentKit::B_BODY_FLOW)
		return -1;
	return index;
}


int32
DocumentLayout::_Offset(int32 box, const document_location& position) const
{
	// A field is its run in the paragraph (one U+FFFC) and its value on
	// the page.
	int32 shift = 0;
	const std::vector<Field>& fields = fBoxes[box].fields;
	for (size_t i = 0; i < fields.size(); i++) {
		if (position.offset <= fields[i].start)
			break;
		if (position.offset < fields[i].start + fields[i].length)
			return fields[i].layoutStart + fields[i].layoutLength;
		shift += fields[i].layoutLength - fields[i].length;
	}
	return position.offset + shift;
}


int32
DocumentLayout::_DocumentOffset(int32 box, int32 offset) const
{
	int32 shift = 0;
	const std::vector<Field>& fields = fBoxes[box].fields;
	for (size_t i = 0; i < fields.size(); i++) {
		if (offset <= fields[i].layoutStart)
			break;
		if (offset < fields[i].layoutStart + fields[i].layoutLength) {
			// Inside the value: the nearer end of the field.
			return offset - fields[i].layoutStart
				<= fields[i].layoutLength / 2
				? fields[i].start : fields[i].start + fields[i].length;
		}
		shift += fields[i].layoutLength - fields[i].length;
	}
	return offset - shift;
}


int32
DocumentLayout::_Length(int32 box) const
{
	return _DocumentOffset(box,
		(int32)fBoxes[box].layout->Input().text.size());
}


bool
DocumentLayout::_SameFlow(int32 box, int32 other) const
{
	return fBoxes[box].flow == fBoxes[other].flow
		&& fBoxes[box].page == fBoxes[other].page;
}


int32
DocumentLayout::_LineIndex(int32 box, int32 line) const
{
	return fBoxes[box].firstLine + line;
}


document_location
DocumentLayout::_Position(int32 box, int32 offset) const
{
	return make_position(fBoxes[box].section, fBoxes[box].block,
		_DocumentOffset(box, offset), fBoxes[box].flow);
}


int32
DocumentLayout::PageOf(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return 0;
	int32 line = fBoxes[box].layout->LineFor(_Offset(box, position));
	return fLines[_LineIndex(box, line)].page;
}


BRect
DocumentLayout::CaretRect(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return BRect();
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	int32 line = layout.LineFor(offset);
	const LayoutLine& laidLine = layout.LineAt(line);
	const LineRef& ref = fLines[_LineIndex(box, line)];
	float x = ref.x + layout.CaretX(offset);
	float baseline = ref.top + laidLine.baseline - laidLine.top;
	return BRect(x, baseline - laidLine.ascent, x,
		baseline + laidLine.descent);
}


document_location
DocumentLayout::_AtLine(int32 lineIndex, float x) const
{
	const LineRef& ref = fLines[lineIndex];
	const ParagraphLayout& layout = *fBoxes[ref.box].layout;
	return _Position(ref.box, layout.OffsetAt(ref.line, x - ref.x));
}


document_location
DocumentLayout::PositionAt(BPoint point) const
{
	if (fLines.empty())
		return make_position(0, 0, 0);

	// The nearest line on the page under the point.
	int32 page = PageAt(point.y);
	const PageBox& box = fPages[page];

	// In the top or bottom margin of a page with a header or footer: the
	// nearest line of it.
	float local = point.y - box.frame.top;
	int32 flow = -1;
	if ((box.setup.flags & BDocumentKit::B_PAGE_HEADER) != 0
		&& local < box.setup.top_margin)
		flow = BDocumentKit::B_HEADER_FLOW;
	else if ((box.setup.flags & BDocumentKit::B_PAGE_FOOTER) != 0
		&& local > box.setup.height - box.setup.bottom_margin)
		flow = BDocumentKit::B_FOOTER_FLOW;
	if (flow >= 0) {
		int32 best = -1;
		float bestDistance = 0;
		for (int32 i = box.flowFirstLine;
				i < box.flowFirstLine + box.flowLineCount; i++) {
			if (fBoxes[fLines[i].box].flow != flow)
				continue;
			float distance = point.y < fLines[i].top
				? fLines[i].top - point.y
				: point.y > fLines[i].bottom ? point.y - fLines[i].bottom
				: 0;
			if (best < 0 || distance < bestDistance) {
				best = i;
				bestDistance = distance;
			}
		}
		if (best >= 0) {
			fEditPage = page;
			return _AtLine(best, point.x);
		}
	}
	if (box.lineCount == 0) {
		// An empty page: the line before it, else the first.
		int32 index = std::max<int32>(0, box.firstLine - 1);
		return _AtLine(index, point.x);
	}
	int32 first = box.firstLine;
	int32 last = box.firstLine + box.lineCount - 1;
	int32 index = first;
	if (point.y >= fLines[last].top)
		index = last;
	else if (point.y > fLines[first].top) {
		int32 low = first;
		int32 high = last;
		while (low < high) {
			int32 middle = (low + high + 1) / 2;
			if (fLines[middle].top <= point.y)
				low = middle;
			else
				high = middle - 1;
		}
		index = low;
	}
	return _AtLine(index, point.x);
}


document_location
DocumentLayout::PositionAbove(const document_location& position,
	float x) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	int32 index = _LineIndex(box, fBoxes[box].layout->LineFor(
		_Offset(box, position)));
	if (index == fBoxes[box].groupFirst)
		return _Position(box, 0);
	return _AtLine(index - 1, x);
}


document_location
DocumentLayout::PositionBelow(const document_location& position,
	float x) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	int32 index = _LineIndex(box, fBoxes[box].layout->LineFor(
		_Offset(box, position)));
	if (index + 1 >= fBoxes[box].groupEnd) {
		return _Position(box, (int32)fBoxes[box].layout->Input().text
			.size());
	}
	return _AtLine(index + 1, x);
}


document_location
DocumentLayout::LineStart(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	return _Position(box, layout.LineStartOffset(
		layout.LineFor(_Offset(box, position))));
}


document_location
DocumentLayout::LineEnd(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	return _Position(box, layout.LineEndOffset(
		layout.LineFor(_Offset(box, position))));
}


document_location
DocumentLayout::NextCharacter(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	if (offset < (int32)layout.Input().text.size()) {
		document_location next = _Position(box,
			layout.NextCharacter(offset));
		// Over a field in one step.
		if (next.offset <= position.offset) {
			const std::vector<Field>& fields = fBoxes[box].fields;
			for (size_t i = 0; i < fields.size(); i++) {
				if (fields[i].start == position.offset)
					next.offset = position.offset + fields[i].length;
			}
		}
		return next;
	}
	for (int32 next = box + 1; next < (int32)fBoxes.size()
			&& _SameFlow(box, next); next++) {
		if (fBoxes[next].layout != NULL)
			return _Position(next, 0);
	}
	return position;
}


document_location
DocumentLayout::PreviousCharacter(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset > 0) {
		document_location previous = _Position(box,
			layout.PreviousCharacter(_Offset(box, position)));
		if (previous.offset >= position.offset) {
			const std::vector<Field>& fields = fBoxes[box].fields;
			for (size_t i = 0; i < fields.size(); i++) {
				if (fields[i].start + fields[i].length == position.offset)
					previous.offset = fields[i].start;
			}
		}
		return previous;
	}
	for (int32 previous = box - 1; previous >= 0 && _SameFlow(box, previous);
			previous--) {
		if (fBoxes[previous].layout != NULL) {
			return _Position(previous,
				(int32)fBoxes[previous].layout->Input().text.size());
		}
	}
	return position;
}


document_location
DocumentLayout::NextWord(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	if (offset < (int32)layout.Input().text.size()) {
		document_location next = _Position(box, layout.NextWord(offset));
		if (next.offset > position.offset)
			return next;
	}
	return NextCharacter(position);
}


document_location
DocumentLayout::PreviousWord(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset > 0) {
		document_location previous = _Position(box,
			layout.PreviousWord(_Offset(box, position)));
		if (previous.offset < position.offset)
			return previous;
	}
	return PreviousCharacter(position);
}


document_extent
DocumentLayout::WordAt(const document_location& position) const
{
	document_extent range;
	range.start = range.end = position;
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return range;
	int32 start;
	int32 end;
	fBoxes[box].layout->WordAt(_Offset(box, position), &start, &end);
	range.start.offset = _DocumentOffset(box, start);
	range.end.offset = _DocumentOffset(box, end);
	return range;
}


bool
DocumentLayout::IsRightToLeft(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	return box >= 0 && fBoxes[box].layout != NULL
		&& fBoxes[box].layout->IsRightToLeft();
}


document_extent
DocumentLayout::ParagraphAt(const document_location& position) const
{
	document_extent range;
	range.start = range.end = position;
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return range;
	range.start.offset = 0;
	range.end.offset = _Length(box);
	return range;
}


void
DocumentLayout::GetSelection(const document_extent& range,
	std::vector<BRect>& selection) const
{
	selection.clear();
	int32 first = _BoxIndex(range.start);
	int32 last = _BoxIndex(range.end);
	if (first < 0 || last < 0)
		return;
	for (int32 box = first; box <= last; box++) {
		if (fBoxes[box].layout == NULL)
			continue;
		const ParagraphLayout& layout = *fBoxes[box].layout;
		int32 length = (int32)layout.Input().text.size();
		int32 from = box == first ? _Offset(box, range.start) : 0;
		int32 to = box == last ? _Offset(box, range.end) : length;
		std::vector<LayoutRect> rects;
		if (to > from)
			layout.GetSelection(from, to, rects);
		for (size_t i = 0; i < rects.size(); i++) {
			// Find the line by its top, then move it onto the canvas.
			for (int32 l = 0; l < layout.CountLines(); l++) {
				const LayoutLine& line = layout.LineAt(l);
				if (fabsf(line.top - rects[i].top) > 0.01f)
					continue;
				const LineRef& ref = fLines[_LineIndex(box, l)];
				selection.push_back(BRect(ref.x + rects[i].left,
					ref.top + rects[i].top - line.top,
					ref.x + rects[i].right,
					ref.top + rects[i].bottom - line.top));
				break;
			}
		}
		// The paragraph end inside the selection: a narrow mark.
		if (box != last && layout.CountLines() > 0) {
			int32 lastLine = layout.CountLines() - 1;
			const LayoutLine& line = layout.LineAt(lastLine);
			const LineRef& ref = fLines[_LineIndex(box, lastLine)];
			float x = layout.IsRightToLeft()
				? ref.x + line.left - 4 : ref.x + line.right;
			selection.push_back(BRect(x, ref.top, x + 4, ref.bottom));
		}
	}
}


// #pragma mark - drawing


void
DocumentLayout::DrawPaper(BView* view, int32 index) const
{
	const PageBox& page = fPages[index];
	BRect frame = page.frame;
	// A soft edge in the canvas, then white paper.
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	for (int32 i = 3; i >= 1; i--) {
		view->SetHighColor(0, 0, 0, 14);
		BRect shadow = frame.OffsetByCopy(0, 1);
		shadow.InsetBy(-i * 0.5f, -i * 0.5f);
		view->FillRect(shadow);
	}
	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(255, 255, 255);
	view->FillRect(frame);
}


bool
DocumentLayout::_TextFont(const GlyphRun& run, BFont* font) const
{
	FontFace* face = run.face;
	if (face == NULL)
		return false;
	bool bold = (run.faceBits & kBoldFace) != 0;
	bool italic = (run.faceBits & kItalicFace) != 0;
	// What FontFiles makes up (synthetic bold or slant, a weight on a
	// variable font) app_server does not know.
	if ((bold && (face->variable || face->weight < 600))
		|| (italic && !face->italic))
		return false;

	typedef std::map<FontFace*, std::pair<bool, BFont> > FontMap;
	static FontMap sFonts;
	FontMap::iterator found = sFonts.find(face);
	if (found == sFonts.end()) {
		BFont candidate;
		bool ok = candidate.SetFamilyAndStyle(face->typoFamily.c_str(),
			face->typoStyle.c_str()) == B_OK
			|| candidate.SetFamilyAndStyle(face->family.c_str(),
				face->style.c_str()) == B_OK;
		found = sFonts.insert(std::make_pair(face,
			std::make_pair(ok, candidate))).first;
	}
	if (!found->second.first)
		return false;
	// The family and style already name the face. SetFace() would pick
	// a style again from the face flags, the regular one for 0, and draw
	// regular glyphs at bold or italic places.
	*font = found->second.second;
	font->SetSize(run.size);
	return true;
}


void
DocumentLayout::_DrawShaped(BView* view, const GlyphRun& run, float x,
	float baseline) const
{
	for (size_t i = 0; i < run.glyphs.size(); i++) {
		BShape* shape = glyph_outline(run.font, run.glyphs[i]);
		if (shape->Bounds().Width() <= 0)
			continue;
		view->PushState();
		view->SetOrigin(x + run.x[i], baseline - run.y[i]);
		view->FillShape(shape);
		view->PopState();
	}
}


void
DocumentLayout::DrawText(BView* view, int32 index, BPoint offset) const
{
	const PageBox& page = fPages[index];
	std::vector<int32> lines;
	for (int32 i = page.firstLine; i < page.firstLine + page.lineCount; i++)
		lines.push_back(i);
	for (int32 i = page.flowFirstLine;
			i < page.flowFirstLine + page.flowLineCount; i++)
		lines.push_back(i);
	for (size_t n = 0; n < lines.size(); n++) {
		const LineRef& ref = fLines[lines[n]];
		const Box& box = fBoxes[ref.box];
		const LayoutLine& line = box.layout->LineAt(ref.line);
		const std::string& text = box.layout->Input().text;
		float x = ref.x - offset.x;
		float baseline = ref.top + line.baseline - line.top - offset.y;

		// The label of a list item, in the look of its first character.
		if (ref.line == 0 && !box.label.empty()
			&& !box.runAttributes.empty()) {
			const character_attributes& look = box.runAttributes[0];
			BFont font;
			uint16 face = look.face & (B_BOLD_FACE | B_ITALIC_FACE);
			if (font.SetFamilyAndFace(look.family,
					face != 0 ? face : B_REGULAR_FACE) != B_OK)
				font = *be_plain_font;
			font.SetSize(look.size);
			rgb_color color = look.color;
			color.alpha = 255;
			view->SetHighColor(color);
			view->SetFont(&font, B_FONT_ALL);
			view->SetDrawingMode(B_OP_OVER);
			view->DrawString(box.label.c_str(),
				BPoint(x + box.labelX, baseline));
		}

		// Highlight under the text.
		for (size_t r = 0; r < line.runs.size(); r++) {
			const GlyphRun& run = line.runs[r];
			const character_attributes& look
				= box.runAttributes[run.runIndex];
			if (look.highlight.alpha == 0)
				continue;
			rgb_color highlight = look.highlight;
			highlight.alpha = 255;
			view->SetHighColor(highlight);
			view->FillRect(BRect(x + run.left, baseline - line.ascent,
				x + run.right, baseline + line.descent));
		}

		for (size_t r = 0; r < line.runs.size(); r++) {
			const GlyphRun& run = line.runs[r];
			const character_attributes& look
				= box.runAttributes[run.runIndex];
			rgb_color color = look.color;
			color.alpha = 255;
			view->SetHighColor(color);

			BFont font;
			if (run.simple && _TextFont(run, &font)) {
				// One glyph for each character: the run as text, each
				// character at its place, so it stays text in a PDF. The
				// locations go in the order of the characters; control
				// characters and line breaks are left out.
				std::vector<std::pair<int32_t, float> > order;
				order.reserve(run.glyphs.size());
				for (size_t g = 0; g < run.glyphs.size(); g++) {
					order.push_back(std::make_pair(run.clusters[g],
						run.x[g]));
				}
				std::sort(order.begin(), order.end());
				std::string bytes;
				std::vector<BPoint> locations;
				std::vector<std::pair<size_t, size_t> > pieces;
				for (size_t g = 0; g < order.size(); g++) {
					int32_t start = order[g].first;
					int32_t end = g + 1 < order.size()
						? order[g + 1].first : run.end;
					unsigned char first = (unsigned char)text[start];
					if (first < 0x20
						|| text.compare(start, 3, "\xe2\x80\xa8") == 0)
						continue;
					pieces.push_back(std::make_pair(bytes.size(),
						(size_t)(end - start)));
					bytes.append(text, start, end - start);
					locations.push_back(BPoint(x + order[g].second,
						baseline));
				}
				if (!locations.empty()) {
					view->SetFont(&font, B_FONT_ALL);
					view->SetDrawingMode(B_OP_OVER);
					if (view->IsPrinting()) {
						// A print job records a BPicture; the printer
						// drivers (PDF Writer too) play only a string at
						// one place, not a string with a place for each
						// character. Each character at its own place.
						for (size_t p = 0; p < pieces.size(); p++) {
							view->DrawString(bytes.c_str() + pieces[p].first,
								pieces[p].second, locations[p]);
						}
					} else {
						view->DrawString(bytes.c_str(), bytes.size(),
							&locations[0], locations.size());
					}
					view->SetDrawingMode(B_OP_COPY);
				}
			} else
				_DrawShaped(view, run, x, baseline);

			// Underline and strikeout from the font's own metrics.
			if ((look.face & (B_UNDERSCORE_FACE | B_STRIKEOUT_FACE)) == 0)
				continue;
			hb_position_t position = 0;
			hb_position_t size = 0;
			if ((look.face & B_UNDERSCORE_FACE) != 0) {
				hb_ot_metrics_get_position_with_fallback(run.font,
					HB_OT_METRICS_TAG_UNDERLINE_OFFSET, &position);
				hb_ot_metrics_get_position_with_fallback(run.font,
					HB_OT_METRICS_TAG_UNDERLINE_SIZE, &size);
				float thickness = std::max(0.5f, size / 64.0f);
				float y = baseline - position / 64.0f;
				view->FillRect(BRect(x + run.left, y, x + run.right,
					y + thickness));
			}
			if ((look.face & B_STRIKEOUT_FACE) != 0) {
				hb_ot_metrics_get_position_with_fallback(run.font,
					HB_OT_METRICS_TAG_STRIKEOUT_OFFSET, &position);
				hb_ot_metrics_get_position_with_fallback(run.font,
					HB_OT_METRICS_TAG_STRIKEOUT_SIZE, &size);
				float thickness = std::max(0.5f, size / 64.0f);
				float y = baseline - position / 64.0f;
				view->FillRect(BRect(x + run.left, y, x + run.right,
					y + thickness));
			}
		}
	}
}


}	// namespace Quill
