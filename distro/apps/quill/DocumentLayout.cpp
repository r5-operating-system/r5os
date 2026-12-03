/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DocumentLayout.h"

#include <FindDirectory.h>
#include <Path.h>
#include <Shape.h>
#include <View.h>

#include <document/Paragraph.h>
#include <document/Section.h>
#include <document/TextRun.h>

#include <hb-ot.h>

#include <math.h>
#include <string.h>

#include <algorithm>


namespace Quill {


static const float kPageGap = 24.0f;		// points between pages
static const char* kFallbackFamily = "Noto Serif";


struct DocumentLayout::Box {
	int32			section;
	int32			block;
	std::shared_ptr<ParagraphLayout> layout;	// NULL: not a paragraph
	std::vector<character_attributes> runAttributes;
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


static document_position
make_position(int32 section, int32 block, int32 offset)
{
	document_position position;
	position.section = section;
	position.block = block;
	position.offset = offset;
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
	int32 block, float width, ParagraphInput& input,
	std::vector<character_attributes>& runAttributes)
{
	using namespace BDocumentKit;

	BParagraph* paragraph = document.ParagraphAt(section, block);
	const character_attributes& defaults = document.DefaultAttributes();
	const char* defaultFamily = defaults.family[0] != '\0'
		? defaults.family : kFallbackFamily;
	float defaultSize = defaults.size > 0 ? defaults.size : 11;

	input = ParagraphInput();
	input.text = paragraph->Text();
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

	uint64_t hash = 14695981039346656037ULL;
	hash = hash_string(hash, input.text.c_str());
	hash = hash_value(hash, width);
	hash = hash_value(hash, input.leftIndent);
	hash = hash_value(hash, input.rightIndent);
	hash = hash_value(hash, input.firstIndent);
	hash = hash_value(hash, input.alignment);
	hash = hash_value(hash, input.lineSpacing);
	for (size_t i = 0; i < input.tabs.size(); i++)
		hash = hash_value(hash, input.tabs[i]);

	runAttributes.clear();
	int32 offset = 0;
	for (int32 i = 0; i < paragraph->CountRuns(); i++) {
		const BTextRun* textRun = paragraph->RunAt(i);
		character_attributes look = textRun->Attributes();
		if (look.family[0] == '\0')
			strlcpy(look.family, defaultFamily, sizeof(look.family));
		if (look.size <= 0)
			look.size = defaultSize;
		LayoutRun run;
		run.start = offset;
		run.end = offset + textRun->Length();
		run.family = look.family;
		run.face = layout_face(look.face);
		run.size = look.size;
		run.language = look.language[0] != '\0'
			? look.language : document.Language();
		input.runs.push_back(run);
		runAttributes.push_back(look);
		offset = run.end;

		hash = hash_value(hash, run.end);
		hash = hash_string(hash, look.family);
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
		fPages.push_back(page);
		float y = setup.top_margin;
		bool pageEmpty = true;

		for (int32 b = 0; b < section->CountBlocks(); b++) {
			Box box;
			box.section = s;
			box.block = b;
			box.hash = 0;
			box.firstLine = (int32)fLines.size();
			if (document.ParagraphAt(s, b) == NULL) {
				fBoxes.push_back(box);
				continue;
			}

			std::vector<character_attributes> attributes;
			ParagraphInput input;
			uint64_t hash = _Input(document, s, b, column, input,
				attributes);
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
DocumentLayout::_BoxIndex(const document_position& position) const
{
	if (position.section < 0
		|| position.section >= (int32)fSectionFirstBox.size())
		return -1;
	int32 index = fSectionFirstBox[position.section] + position.block;
	if (index < 0 || index >= (int32)fBoxes.size()
		|| fBoxes[index].section != position.section)
		return -1;
	return index;
}


int32
DocumentLayout::_LineIndex(int32 box, int32 line) const
{
	return fBoxes[box].firstLine + line;
}


document_position
DocumentLayout::_Position(int32 box, int32 offset) const
{
	return make_position(fBoxes[box].section, fBoxes[box].block, offset);
}


int32
DocumentLayout::PageOf(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return 0;
	int32 line = fBoxes[box].layout->LineFor(position.offset);
	return fLines[_LineIndex(box, line)].page;
}


BRect
DocumentLayout::CaretRect(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return BRect();
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 line = layout.LineFor(position.offset);
	const LayoutLine& laidLine = layout.LineAt(line);
	const LineRef& ref = fLines[_LineIndex(box, line)];
	float x = ref.x + layout.CaretX(position.offset);
	float baseline = ref.top + laidLine.baseline - laidLine.top;
	return BRect(x, baseline - laidLine.ascent, x,
		baseline + laidLine.descent);
}


document_position
DocumentLayout::_AtLine(int32 lineIndex, float x) const
{
	const LineRef& ref = fLines[lineIndex];
	const ParagraphLayout& layout = *fBoxes[ref.box].layout;
	return _Position(ref.box, layout.OffsetAt(ref.line, x - ref.x));
}


document_position
DocumentLayout::PositionAt(BPoint point) const
{
	if (fLines.empty())
		return make_position(0, 0, 0);

	// The nearest line on the page under the point.
	int32 page = PageAt(point.y);
	const PageBox& box = fPages[page];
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


document_position
DocumentLayout::PositionAbove(const document_position& position,
	float x) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	int32 index = _LineIndex(box, fBoxes[box].layout->LineFor(
		position.offset));
	if (index == 0)
		return _Position(box, 0);
	return _AtLine(index - 1, x);
}


document_position
DocumentLayout::PositionBelow(const document_position& position,
	float x) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	int32 index = _LineIndex(box, fBoxes[box].layout->LineFor(
		position.offset));
	if (index + 1 >= (int32)fLines.size()) {
		return _Position(box, (int32)fBoxes[box].layout->Input().text
			.size());
	}
	return _AtLine(index + 1, x);
}


document_position
DocumentLayout::LineStart(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	return _Position(box, layout.LineStartOffset(
		layout.LineFor(position.offset)));
}


document_position
DocumentLayout::LineEnd(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	return _Position(box, layout.LineEndOffset(
		layout.LineFor(position.offset)));
}


document_position
DocumentLayout::NextCharacter(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset < (int32)layout.Input().text.size())
		return _Position(box, layout.NextCharacter(position.offset));
	for (int32 next = box + 1; next < (int32)fBoxes.size(); next++) {
		if (fBoxes[next].layout != NULL)
			return _Position(next, 0);
	}
	return position;
}


document_position
DocumentLayout::PreviousCharacter(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset > 0)
		return _Position(box, layout.PreviousCharacter(position.offset));
	for (int32 previous = box - 1; previous >= 0; previous--) {
		if (fBoxes[previous].layout != NULL) {
			return _Position(previous,
				(int32)fBoxes[previous].layout->Input().text.size());
		}
	}
	return position;
}


document_position
DocumentLayout::NextWord(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset < (int32)layout.Input().text.size())
		return _Position(box, layout.NextWord(position.offset));
	return NextCharacter(position);
}


document_position
DocumentLayout::PreviousWord(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return position;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	if (position.offset > 0)
		return _Position(box, layout.PreviousWord(position.offset));
	return PreviousCharacter(position);
}


document_range
DocumentLayout::WordAt(const document_position& position) const
{
	document_range range;
	range.start = range.end = position;
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return range;
	int32 start;
	int32 end;
	fBoxes[box].layout->WordAt(position.offset, &start, &end);
	range.start.offset = start;
	range.end.offset = end;
	return range;
}


bool
DocumentLayout::IsRightToLeft(const document_position& position) const
{
	int32 box = _BoxIndex(position);
	return box >= 0 && fBoxes[box].layout != NULL
		&& fBoxes[box].layout->IsRightToLeft();
}


document_range
DocumentLayout::ParagraphAt(const document_position& position) const
{
	document_range range;
	range.start = range.end = position;
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return range;
	range.start.offset = 0;
	range.end.offset = (int32)fBoxes[box].layout->Input().text.size();
	return range;
}


void
DocumentLayout::GetSelection(const document_range& range,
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
		int32 from = box == first ? range.start.offset : 0;
		int32 to = box == last ? range.end.offset : length;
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
	for (int32 i = page.firstLine; i < page.firstLine + page.lineCount;
			i++) {
		const LineRef& ref = fLines[i];
		const Box& box = fBoxes[ref.box];
		const LayoutLine& line = box.layout->LineAt(ref.line);
		const std::string& text = box.layout->Input().text;
		float x = ref.x - offset.x;
		float baseline = ref.top + line.baseline - line.top - offset.y;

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
