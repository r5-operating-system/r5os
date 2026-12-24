/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "DocumentLayout.h"

#include "ChartDrawing.h"

#include <Autolock.h>
#include <Bitmap.h>
#include <Catalog.h>
#include <Locker.h>
#include <DataIO.h>
#include <DateFormat.h>
#include <FindDirectory.h>
#include <Path.h>
#include <Shape.h>
#include <String.h>
#include <TimeFormat.h>
#include <UnicodeChar.h>
#include <R5Spelling.h>
#include <time.h>
#include <TranslationUtils.h>
#include <View.h>

#include <document/Block.h>
#include <document/ChartBlock.h>
#include <document/ContentsBlock.h>
#include <document/Document.h>
#include <document/DocumentLimits.h>
#include <document/Equation.h>
#include <document/ListNumbering.h>
#include <document/Flow.h>
#include <document/ImageBlock.h>
#include <document/Paragraph.h>
#include <document/ShapeBlock.h>
#include <document/Section.h>
#include <document/Style.h>
#include <document/Table.h>
#include <document/TextRun.h>

#include <hb-ot.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <memory>
#include <new>
#include <set>


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "DocumentLayout"


namespace Writan {


static const float kPageGap = 24.0f;		// points between pages
static const char* kFallbackFamily = "Noto Serif";
static const float kNoteGap = 12.0f;		// above the first footnote
static const float kNoteSpacing = 3.0f;		// between notes
static const float kNoteIndent = 14.0f;		// the text after its number
static const rgb_color kLinkColor = { 0, 102, 204, 255 };
// Round 6: tracked changes and comments on the page.
static const rgb_color kChangeBarColor = { 96, 96, 96, 255 };
static const rgb_color kCommentColor = { 255, 236, 166, 255 };
static const float kChangeBarGap = 14;
// Review 4.5: paragraphs kept with the next one, looked at in a row.
static const int32 kMaxKeepChain = 8;


struct DocumentLayout::Field {
	int32			start;			// in the paragraph: one U+FFFC
	int32			length;			// its bytes in the paragraph
	int32			layoutStart;	// in the laid-out text: its value
	int32			layoutLength;
	int32			kind;			// document_field
	int32			target;			// its bookmark or note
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
	float			labelX;			// from the column's left; its end in RTL
	uint64_t		hash;
	int32			firstLine;		// in fLines
	int32			table;			// of a table or a cell: in fTables; -1
	int32			cell;			// in a cell: its index + 1; 0
	int32			cellBlock;
	BRect			frame;			// of an image, on the canvas
	int32			framePage;
	std::shared_ptr<BBitmap> bitmap;
	int32			note = 0;		// of B_NOTE_FLOW
	bool			border = false;	// a text box: chosen by its edge only
	int32			paragraphChange = 0;	// a tracked change of its end
	// Of an image (round 7): its wrap, and where it stood in the text: the
	// left of its column and the top of its place, from the page's edges.
	int32			imageWrap = 0;
	BPoint			anchor;
};


struct DocumentLayout::NoteLayout {
	std::vector<Box> boxes;
	std::vector<float> tops;
	float			height;
	float			width;
};


struct DocumentLayout::LineRef {
	int32			box;
	int32			line;			// in the paragraph
	int32			page;
	float			x;				// the column's left on the canvas
	float			right;			// the column's right
	float			top;			// on the canvas
	float			bottom;
};


struct DocumentLayout::TableInfo {
	int32			box;
	int32			rows;
	int32			columns;
	std::vector<int32> owner;		// per cell: the cell that covers it
	std::vector<BRect> cellFrames;	// on the canvas
	std::vector<int32> cellPage;
	std::vector<int32> cellFirstBox;
	std::vector<int32> cellBoxCount;
	std::vector<int32> cellFirstLine;
	std::vector<int32> cellLineEnd;
	int32			firstLine;
	int32			lineEnd;
};


// Drawn under the text of a page: cell shading, borders, images.
struct DocumentLayout::Decoration {
	enum {
		kFill,
		kFrame,
		kLine,			// from the left top to the right bottom
		kImage,
		kCaption,
		kEntry,			// a line of a table of contents
		kShape,			// a rectangle, ellipse, line or arrow
		kChart
	};
	int32			page;
	int32			kind;
	BRect			rect;
	rgb_color		color;
	float			width;
	int32			box;			// of an image or a caption
	std::string		text;
	// Of an entry: its look, its page number, and its heading.
	std::string		family;
	uint16			face = 0;
	float			size = 0;
	std::string		number;
	bool			leader = false;
	document_location target = {};
	// Of a shape: its kind, fill (color is the line) and flags; of a chart,
	// a copy of it.
	int32			shape = 0;
	rgb_color		fill = {};
	uint32			flags = 0;
	std::shared_ptr<BDocumentKit::BChartBlock> chart;
	// Of an image: drawn over the text (In front of text).
	bool			front = false;
};


// #pragma mark - helpers


static uint64_t
hash_bytes(uint64_t hash, const void* data, size_t size)
{
	const uint8_t* bytes = static_cast<const uint8_t*>(data);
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


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 ArtCraft Team and the craft-libs contributors
// SPDX-License-Identifier: MIT
// The outline Tight wrapping follows: a picture's opaque pixels, the first
// and last opaque cell of each row of a grid of at most 48 rows laid over
// it (craft-libs wordmodel/src/wrap.rs, alpha_outline()). `rect` is the
// picture with `beside` on either side and `caption` below it; `rows` gets
// a band for each row that has opaque pixels, `beside` wider each way. A
// picture without alpha keeps its rectangle (no rows).
static void
tight_rows(const BBitmap& bitmap, const BRect& rect, float beside,
	float caption, std::vector<BRect>& rows)
{
	rows.clear();
	// Review 3.3: a bitmap without bits has no rows.
	if (bitmap.InitCheck() != B_OK || bitmap.Bits() == NULL
		|| bitmap.ColorSpace() != B_RGBA32)
		return;
	const int32 kGrid = 48;
	int32 width = bitmap.Bounds().IntegerWidth() + 1;
	int32 height = bitmap.Bounds().IntegerHeight() + 1;
	if (width < 1 || height < 1)
		return;
	const uint8* bits = (const uint8*)bitmap.Bits();
	int32 stride = bitmap.BytesPerRow();
	if (stride < width * 4)
		return;
	int32 grid = std::min(kGrid, height);
	int32 xStep = std::max<int32>(1, width / (kGrid * 2));
	float pictureLeft = rect.left + beside;
	float pictureWidth = rect.Width() - 2 * beside;
	float pictureHeight = rect.Height() - caption;
	bool full = true;
	for (int32 g = 0; g < grid; g++) {
		int32 rowFrom = g * height / grid;
		int32 rowTo = std::max(rowFrom + 1, (g + 1) * height / grid);
		int32 yStep = std::max<int32>(1, (rowTo - rowFrom) / 4);
		int32 first = -1;
		int32 last = -1;
		for (int32 row = rowFrom; row < rowTo; row += yStep) {
			const uint8* line = bits + row * stride;
			for (int32 x = 0; x < width; x += xStep) {
				// B_RGBA32 is B, G, R, A.
				if (line[x * 4 + 3] < 16)
					continue;
				if (first < 0 || x < first)
					first = x;
				if (x > last)
					last = x;
			}
		}
		float top = rect.top + pictureHeight * g / grid;
		float bottom = rect.top + pictureHeight * (g + 1) / grid;
		if (first < 0) {
			full = false;
			continue;
		}
		if (first > xStep || last + 2 * xStep < width)
			full = false;
		rows.push_back(BRect(
			pictureLeft + pictureWidth * first / width - beside, top,
			pictureLeft + pictureWidth * (last + xStep) / width + beside,
			bottom));
	}
	if (full) {
		rows.clear();
		return;
	}
	if (caption > 0)
		rows.push_back(BRect(rect.left, rect.top + pictureHeight, rect.right,
			rect.bottom));
}
// SPDX-SnippetEnd


static uint64_t
hash_string(uint64_t hash, const char* text)
{
	return hash_bytes(hash, text, strlen(text) + 1);
}


/*!	`bitmap`, no larger than a picture of `width` by `height` points needs
	at the largest zoom (400 %, at 96 dpi); a larger picture is scaled down
	with bilinear filtering. Takes `bitmap`.
*/
static BBitmap*
shown_bitmap(BBitmap* bitmap, float width, float height)
{
	// Review 3.3: a picture that could not be made is no picture.
	if (bitmap != NULL && bitmap->InitCheck() != B_OK) {
		delete bitmap;
		return NULL;
	}
	if (bitmap == NULL)
		return NULL;
	static const float kMostPixelsPerPoint = 4.0f * 96.0f / 72.0f;
	float most = ceilf(std::max(width, height) * kMostPixelsPerPoint);
	BRect source = bitmap->Bounds();
	float longest = std::max(source.Width(), source.Height()) + 1;
	if (most < 1 || longest <= most)
		return bitmap;
	float factor = most / longest;
	BRect target(0, 0, std::max(0.0f, floorf((source.Width() + 1) * factor) - 1),
		std::max(0.0f, floorf((source.Height() + 1) * factor) - 1));
	BBitmap* scaled = new(std::nothrow) BBitmap(target,
		B_BITMAP_ACCEPTS_VIEWS, B_RGBA32);
	if (scaled == NULL || scaled->InitCheck() != B_OK || !scaled->Lock()) {
		delete scaled;
		return bitmap;
	}
	BView* view = new(std::nothrow) BView(target, "scale", B_FOLLOW_NONE, 0);
	if (view == NULL) {
		scaled->Unlock();
		delete scaled;
		return bitmap;
	}
	scaled->AddChild(view);
	view->SetDrawingMode(B_OP_COPY);
	view->DrawBitmap(bitmap, source, target, B_FILTER_BITMAP_BILINEAR);
	view->Sync();
	scaled->RemoveChild(view);
	scaled->Unlock();
	delete view;
	delete bitmap;
	return scaled;
}


static bool
same_runs(const LayoutRun& a, const LayoutRun& b)
{
	return a.start == b.start && a.end == b.end && a.family == b.family
		&& a.face == b.face && a.size == b.size && a.language == b.language
		&& a.spacing == b.spacing && a.position == b.position
		&& a.object == b.object && a.objectWidth == b.objectWidth
		&& a.objectAscent == b.objectAscent
		&& a.objectDescent == b.objectDescent;
}


// An equation laid out for the page (round 8): it is laid out again only
// when it, its size, colour or text font changes.
struct DocumentLayout::EquationEntry {
	BDocumentKit::BEquation	equation;
	MathLayout				layout;
	bool					used;		// check of round 8, N32
};


bool
DocumentLayout::EquationKey::operator<(const EquationKey& other) const
{
	if (id != other.id)
		return id < other.id;
	if (size != other.size)
		return size < other.size;
	if (color != other.color)
		return color < other.color;
	return family < other.family;
}


/*static*/ DocumentLayout::EquationKey
DocumentLayout::_EquationKey(int32 id,
	const BDocumentKit::character_attributes& look)
{
	EquationKey key;
	key.id = id;
	key.size = look.size >= 1 && look.size <= 1638
		? (int32)lroundf(look.size * 100) : 0;
	key.color = ((uint32_t)look.color.red << 16)
		| ((uint32_t)look.color.green << 8) | look.color.blue;
	key.family = look.family;
	return key;
}


/*!	A cached paragraph is used again only when its input is the same, not
	only its hash.
*/
static bool
same_paragraph(const std::shared_ptr<ParagraphLayout>& layout,
	const std::string& cachedLabel, const ParagraphInput& input,
	const std::string& label)
{
	if (layout == NULL || cachedLabel != label)
		return false;
	const ParagraphInput& old = layout->Input();
	if (old.text != input.text || old.width != input.width
		|| old.leftIndent != input.leftIndent
		|| old.rightIndent != input.rightIndent
		|| old.firstIndent != input.firstIndent
		|| old.alignment != input.alignment
		|| old.lineSpacing != input.lineSpacing
		|| old.defaultTab != input.defaultTab
		|| old.rightToLeft != input.rightToLeft
		|| old.hyphens != input.hyphens
		|| old.tabs.size() != input.tabs.size()
		|| old.runs.size() != input.runs.size()
		|| old.exclusions.size() != input.exclusions.size()) {
		return false;
	}
	// Review 4.22: laid out beside the same pictures.
	for (size_t i = 0; i < input.exclusions.size(); i++) {
		if (old.exclusions[i].top != input.exclusions[i].top
			|| old.exclusions[i].bottom != input.exclusions[i].bottom
			|| old.exclusions[i].left != input.exclusions[i].left
			|| old.exclusions[i].right != input.exclusions[i].right)
			return false;
	}
	for (size_t i = 0; i < input.tabs.size(); i++) {
		if (old.tabs[i].position != input.tabs[i].position
			|| old.tabs[i].kind != input.tabs[i].kind)
			return false;
	}
	for (size_t i = 0; i < input.runs.size(); i++) {
		if (!same_runs(old.runs[i], input.runs[i]))
			return false;
	}
	return true;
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


static bool
same_contextual(const BDocumentKit::BBlock* before,
	const BDocumentKit::BBlock* after)
{
	using namespace BDocumentKit;
	if (before == NULL || after == NULL)
		return false;
	if (before->Kind() != B_PARAGRAPH_BLOCK
		|| after->Kind() != B_PARAGRAPH_BLOCK)
		return false;
	const paragraph_attributes& a
		= static_cast<const BParagraph*>(before)->Attributes();
	const paragraph_attributes& b
		= static_cast<const BParagraph*>(after)->Attributes();
	return (a.flags & B_CONTEXTUAL_SPACING) != 0
		&& (b.flags & B_CONTEXTUAL_SPACING) != 0
		&& a.style != 0 && a.style == b.style;
}


static void
utf8_put(std::string* out, uint32 c)
{
	if (c < 0x80) {
		*out += (char)c;
		return;
	}
	if (c < 0x800) {
		*out += (char)(0xc0 | (c >> 6));
		*out += (char)(0x80 | (c & 0x3f));
		return;
	}
	if (c < 0x10000) {
		*out += (char)(0xe0 | (c >> 12));
		*out += (char)(0x80 | ((c >> 6) & 0x3f));
		*out += (char)(0x80 | (c & 0x3f));
		return;
	}
	*out += (char)(0xf0 | (c >> 18));
	*out += (char)(0x80 | ((c >> 12) & 0x3f));
	*out += (char)(0x80 | ((c >> 6) & 0x3f));
	*out += (char)(0x80 | (c & 0x3f));
}


static uint32
utf8_get(const char* text, int32 length, int32 offset, int32* used)
{
	const uint8* b = (const uint8*)text + offset;
	int32 left = length - offset;
	if (left <= 0 || b[0] < 0x80) {
		*used = 1;
		return left > 0 ? b[0] : 0;
	}
	int32 size = 0;
	uint32 c = 0;
	if ((b[0] & 0xe0) == 0xc0) {
		size = 2;
		c = b[0] & 0x1f;
	} else if ((b[0] & 0xf0) == 0xe0) {
		size = 3;
		c = b[0] & 0x0f;
	} else if ((b[0] & 0xf8) == 0xf0) {
		size = 4;
		c = b[0] & 0x07;
	} else {
		*used = 1;
		return 0xfffd;
	}
	if (size > left) {
		*used = 1;
		return 0xfffd;
	}
	for (int32 i = 1; i < size; i++) {
		if ((b[i] & 0xc0) != 0x80) {
			*used = 1;
			return 0xfffd;
		}
		c = (c << 6) | (b[i] & 0x3f);
	}
	*used = size;
	return c;
}


//! The bytes `c` takes in UTF-8.
static int32
utf8_size(uint32 c)
{
	return c < 0x80 ? 1 : c < 0x800 ? 2 : c < 0x10000 ? 3 : 4;
}


// One slice of a run after capitals are applied. `small` is drawn smaller.
struct CapsPiece {
	std::string		text;
	bool			small;
};


static void
caps_pieces(const std::string& piece, uint32 flags, std::vector<CapsPiece>* out)
{
	bool all = (flags & BDocumentKit::B_CHAR_ALL_CAPS) != 0;
	bool small = (flags & BDocumentKit::B_CHAR_SMALL_CAPS) != 0 && !all;
	if (!all && !small) {
		CapsPiece whole;
		whole.text = piece;
		whole.small = false;
		out->push_back(whole);
		return;
	}
	CapsPiece current;
	current.small = false;
	bool have = false;
	int32 length = (int32)piece.size();
	for (int32 i = 0; i < length;) {
		int32 used = 1;
		uint32 c = utf8_get(piece.c_str(), length, i, &used);
		i += used;
		uint32 upper = BUnicodeChar::ToUpper(c);
		// A capital that takes another number of bytes would move every
		// offset after it: the letter stays as it is.
		if (utf8_size(upper) != used)
			upper = c;
		bool lower = small && upper != c
			&& BUnicodeChar::ToLower(c) == c;
		if (!have) {
			current.small = lower;
			have = true;
		} else if (current.small != lower) {
			out->push_back(current);
			current.text.clear();
			current.small = lower;
		}
		uint32 shown = all || lower ? upper : c;
		if (utf8_size(shown) == used)
			utf8_put(&current.text, shown);
		else {
			// A byte that is not UTF-8 stays itself, for the same reason.
			current.text.append(piece, i - used, used);
		}
	}
	if (have)
		out->push_back(current);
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
	position.note = 0;
	return position;
}


//! N for a paragraph in the style "Heading N", else 0.
static int32
heading_level(const BDocument& document,
	const BDocumentKit::BParagraph* paragraph)
{
	const BDocumentKit::BStyle* style
		= document.FindStyle(paragraph->Attributes().style);
	if (style == NULL || strncmp(style->Name(), "Heading ", 8) != 0)
		return 0;
	int32 level = atoi(style->Name() + 8);
	return level >= 1 && level <= 9 ? level : 0;
}


//! The text of a paragraph without its fields, trimmed, at most `limit`
//! bytes.
static std::string
plain_text(const BDocumentKit::BParagraph* paragraph, size_t limit)
{
	std::string text;
	const char* bytes = paragraph->Text();
	for (int32 i = 0; bytes[i] != '\0'; i++) {
		if (strncmp(bytes + i, "\xef\xbf\xbc", 3) == 0) {
			i += 2;
			continue;
		}
		text += bytes[i] == '\t' ? ' ' : bytes[i];
	}
	size_t first = text.find_first_not_of(' ');
	if (first == std::string::npos)
		return std::string();
	text = text.substr(first, text.find_last_not_of(' ') - first + 1);
	if (text.size() > limit) {
		size_t end = limit;
		while (end > 0 && (text[end] & 0xc0) == 0x80)
			end--;
		text = text.substr(0, end) + "\xe2\x80\xa6";
	}
	return text;
}


static std::string
roman_number(int32 value)
{
	static const struct { int32 value; const char* text; } kDigits[] = {
		{ 1000, "m" }, { 900, "cm" }, { 500, "d" }, { 400, "cd" },
		{ 100, "c" }, { 90, "xc" }, { 50, "l" }, { 40, "xl" }, { 10, "x" },
		{ 9, "ix" }, { 5, "v" }, { 4, "iv" }, { 1, "i" }
	};
	std::string text;
	for (size_t i = 0; i < sizeof(kDigits) / sizeof(kDigits[0]); i++) {
		while (value >= kDigits[i].value) {
			text += kDigits[i].text;
			value -= kDigits[i].value;
		}
	}
	return text;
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


// The outline of a glyph in points, from its pen position, y down.
// Review 2.17: the cache starts again when it holds too many outlines; a
// shape being drawn stays alive until its drawer lets it go. Check of
// round 8, 2.17: FontFiles may free a font, and a new one can get its
// address, so the key is what the font is (face, size, bold and italic).
static std::shared_ptr<BShape>
glyph_outline(hb_font_t* font, FontFace* face, float size, uint16 faceBits,
	uint32_t glyph)
{
	struct OutlineKey {
		FontFace*	face;
		int32_t		size;
		int			bits;
		uint32_t	glyph;
		bool operator<(const OutlineKey& other) const
		{
			if (face != other.face)
				return face < other.face;
			if (size != other.size)
				return size < other.size;
			if (bits != other.bits)
				return bits < other.bits;
			return glyph < other.glyph;
		}
	};
	typedef std::map<OutlineKey, std::shared_ptr<BShape> > OutlineMap;
	static const size_t kMaxOutlines = 50000;
	static OutlineMap sOutlines;
	static BLocker sOutlineLock("writan outlines");
	BAutolock guard(sOutlineLock);
	OutlineKey key = { face, FontFiles::SizeKey(size),
		(faceBits & kBoldFace) != 0 ? 2 : 0, glyph };
	key.bits |= (faceBits & kItalicFace) != 0 ? 1 : 0;
	OutlineMap::iterator found = sOutlines.find(key);
	if (found != sOutlines.end())
		return found->second;

	if (sOutlines.size() >= kMaxOutlines)
		sOutlines.clear();
	std::shared_ptr<BShape> shape(new BShape);
	OutlineBuilder builder = { shape.get(), false };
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
	fParagraphChange(0),
	fHeight(0),
	fNumbering(NULL)
{
}


DocumentLayout::~DocumentLayout()
{
}


/*static*/ FontFiles&
DocumentLayout::Fonts()
{
	static FontFiles* sFonts = NULL;
	static BLocker sFontsLock("writan font files");
	BAutolock guard(sFontsLock);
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
DocumentLayout::_Input(const BDocument& document,
	const document_location& where, float width, int32 pageNumber,
	int32 pageCount, ParagraphInput& input,
	std::vector<character_attributes>& runAttributes, std::string& label,
	float& labelX, std::vector<Field>& fields)
{
	using namespace BDocumentKit;

	BParagraph* paragraph = document.ParagraphAt(where);
	const character_attributes& defaults = document.DefaultAttributes();
	const char* defaultFamily = defaults.family[0] != '\0'
		? defaults.family : kFallbackFamily;
	float defaultSize = defaults.size > 0 ? defaults.size : 11;

	input = ParagraphInput();
	input.width = width;
	const paragraph_attributes& attributes = paragraph->Attributes();
	fParagraphChange = attributes.change;
	input.leftIndent = attributes.left_indent;
	input.rightIndent = attributes.right_indent;
	input.firstIndent = attributes.first_line_indent;
	input.alignment = attributes.alignment;
	input.lineSpacing = attributes.line_spacing > 0
		? attributes.line_spacing : 1.0f;
	input.rightToLeft
		= (attributes.flags & BDocumentKit::B_RIGHT_TO_LEFT) != 0;
	for (int32 i = 0; i < paragraph->CountTabStops(); i++) {
		BDocumentKit::tab_stop stop = paragraph->TabStopAt(i);
		input.tabs.push_back(LayoutTab(stop.position, stop.kind));
	}

	// A list item: the text at the level's indent, the label hanging in
	// front of the first line.
	label.clear();
	labelX = 0;
	list_format levels[B_LIST_LEVELS];
	if (attributes.list != 0
		&& document.GetList(attributes.list, levels) == B_OK) {
		BString text;
		if (fNumbering != NULL)
			fNumbering->GetLabel(where, &text);
		else
			document.GetListLabel(where, &text);
		// Review 2.6: a level from a file may be out of range.
		const list_format& level = levels[std::max<int32>(0,
			std::min<int32>(attributes.list_level, B_LIST_LEVELS - 1))];
		input.firstIndent = 0;
		label = text.String();
		// Review 4.7: right to left, the indent and the hanging label are
		// on the right; labelX is then where the label ends.
		if (input.rightToLeft) {
			input.rightIndent = attributes.right_indent + level.indent;
			labelX = input.width - (input.rightIndent - level.hanging);
		} else {
			input.leftIndent = attributes.left_indent + level.indent;
			labelX = input.leftIndent - level.hanging;
		}
	} else if (where.flow == B_NOTE_FLOW && where.block == 0) {
		// A note starts with its number.
		std::map<int32, int32>::const_iterator number
			= fNoteNumbers.find(where.note);
		if (number != fNoteNumbers.end()) {
			label = document.NoteKind(where.note) == B_ENDNOTE
				? roman_number(number->second)
				: std::to_string(number->second);
			labelX = input.rightToLeft ? input.width - input.rightIndent
				: input.leftIndent;
			input.firstIndent = std::max(input.firstIndent, kNoteIndent);
		}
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
		if ((look.flags & B_CHAR_HIDDEN) != 0) {
			// Hidden text has no place on the page: an entry of no length,
			// so _Offset() and _DocumentOffset() step over it.
			Field hidden;
			hidden.start = documentOffset;
			hidden.layoutStart = (int32)input.text.size();
			hidden.layoutLength = 0;
			hidden.length = textRun->Length();
			hidden.kind = B_FIELD_NONE;
			hidden.target = 0;
			fields.push_back(hidden);
			documentOffset += textRun->Length();
			continue;
		}
		if (look.field != B_FIELD_NONE) {
			document_location at = where;
			at.offset = documentOffset;
			std::string value = _FieldText(document, at, look, pageNumber,
				pageCount);
			// A note number is drawn smaller and raised.
			if (look.field == B_FIELD_NOTE)
				look.size *= 0.65f;
			Field field;
			field.start = documentOffset;
			field.layoutStart = (int32)input.text.size();
			field.layoutLength = (int32)value.size();
			field.length = textRun->Length();
			field.kind = look.field;
			field.target = look.field_target;
			fields.push_back(field);
			piece = value;
		}
		// A tracked change in the colour of its author: inserted text
		// underlined, deleted text struck through. Text with an open
		// comment on it is highlighted.
		if (look.change != 0) {
			uint32 what = 0;
			BString author;
			if (document.GetChange(look.change, &what, &author, NULL)
					== B_OK
				&& (what & (B_CHANGE_INSERT | B_CHANGE_DELETE)) != 0) {
				look.color = AuthorColor(document.AuthorIndex(author));
				look.face |= (what & B_CHANGE_DELETE) != 0
					? B_STRIKEOUT_FACE : B_UNDERSCORE_FACE;
			}
		}
		if (look.highlight.alpha == 0 && !fComments.empty()) {
			document_location at = where;
			at.offset = documentOffset;
			for (size_t c = 0; c < fComments.size(); c++) {
				const document_extent& range = fComments[c].second;
				if (range.start.flow == at.flow && range.start.cell == at.cell
					&& range.start.note == at.note
					&& compare_positions(range.start, at) <= 0
					&& compare_positions(at, range.end) < 0) {
					look.highlight = kCommentColor;
					break;
				}
			}
		}
		std::vector<CapsPiece> pieces;
		caps_pieces(piece, look.flags, &pieces);
		int32 layoutStart = (int32)input.text.size();
		for (size_t p = 0; p < pieces.size(); p++) {
			LayoutRun run;
			run.start = (int32)input.text.size();
			input.text += pieces[p].text;
			run.end = (int32)input.text.size();
			run.family = look.family;
			run.face = layout_face(look.face);
			run.size = pieces[p].small ? look.size * 0.8f : look.size;
			run.language = look.language[0] != '\0'
				? look.language : document.Language();
			run.spacing = look.spacing;
			run.position = look.position;
			if (look.field == B_FIELD_EQUATION) {
				const MathLayout* math = _Equation(document,
					look.field_target, look);
				run.object = true;
				run.objectWidth = math != NULL ? math->width : 0;
				run.objectAscent = math != NULL ? math->ascent : 0;
				run.objectDescent = math != NULL ? math->descent : 0;
			}
			input.runs.push_back(run);
			character_attributes shown = look;
			shown.size = run.size;
			runAttributes.push_back(shown);
		}
		if (look.field != B_FIELD_NONE && !fields.empty()) {
			fields.back().layoutLength
				= (int32)input.text.size() - layoutStart;
		}
		documentOffset += textRun->Length();
	}

	// Hyphenation points, when the document has hyphenation and this
	// paragraph does not turn it off.
	if (document.Hyphenation()
		&& (attributes.flags & B_DONT_HYPHENATE) == 0)
		_Hyphenate(input);

	uint64_t hash = 14695981039346656037ULL;
	hash = hash_string(hash, input.text.c_str());
	hash = hash_string(hash, label.c_str());
	hash = hash_value(hash, width);
	hash = hash_value(hash, input.leftIndent);
	hash = hash_value(hash, input.rightIndent);
	hash = hash_value(hash, input.firstIndent);
	hash = hash_value(hash, input.alignment);
	hash = hash_value(hash, input.lineSpacing);
	hash = hash_value(hash, input.rightToLeft ? 1 : 0);
	for (size_t i = 0; i < input.hyphens.size(); i++)
		hash = hash_value(hash, input.hyphens[i]);
	for (size_t i = 0; i < input.tabs.size(); i++) {
		hash = hash_value(hash, input.tabs[i].position);
		hash = hash_value(hash, input.tabs[i].kind);
	}
	for (size_t i = 0; i < input.runs.size(); i++) {
		const LayoutRun& run = input.runs[i];
		hash = hash_value(hash, run.end);
		hash = hash_string(hash, run.family.c_str());
		hash = hash_value(hash, run.face);
		hash = hash_value(hash, run.size);
		hash = hash_value(hash, run.spacing);
		hash = hash_value(hash, run.position);
		hash = hash_string(hash, run.language.c_str());
		if (run.object) {
			hash = hash_value(hash, run.objectWidth);
			hash = hash_value(hash, run.objectAscent);
			hash = hash_value(hash, run.objectDescent);
		}
	}
	return hash;
}


// The places where the words of `input` may be broken, each word in the
// language of its run (BSpellingKit::BHyphenator; none for a language
// without patterns).
/*static*/ void
DocumentLayout::_Hyphenate(ParagraphInput& input)
{
	typedef std::map<std::string, BSpellingKit::BHyphenator*> HyphenatorMap;
	static HyphenatorMap sHyphenators;
	// Review 3.1: every window lays out on its own thread.
	static BLocker sHyphenatorLock("writan hyphenators");
	BAutolock hyphenatorGuard(sHyphenatorLock);

	const char* text = input.text.c_str();
	int32 length = (int32)input.text.size();
	size_t runIndex = 0;
	int32 offset = 0;
	while (offset < length) {
		// Review 2.7: a character cut at the end of the text is not read
		// past the end.
		int32 used = 1;
		uint32 c = utf8_get(text, length, offset, &used);
		if (!BUnicodeChar::IsAlpha(c)) {
			offset += used;
			continue;
		}
		int32 start = offset;
		int32 end = offset + used;
		while (end < length) {
			uint32 d = utf8_get(text, length, end, &used);
			if (!BUnicodeChar::IsAlpha(d) && d != 0x27 && d != 0x2019)
				break;
			end += used;
		}
		offset = end;
		// Short words are never broken.
		if (end - start < 5)
			continue;
		while (runIndex + 1 < input.runs.size()
			&& input.runs[runIndex].end <= start) {
			runIndex++;
		}
		const std::string& language = input.runs[runIndex].language;
		HyphenatorMap::iterator found = sHyphenators.find(language);
		if (found == sHyphenators.end()) {
			BSpellingKit::BHyphenator* hyphenator
				= new BSpellingKit::BHyphenator(
					language.empty() ? NULL : language.c_str());
			if (hyphenator->InitCheck() != B_OK) {
				delete hyphenator;
				hyphenator = NULL;
			}
			found = sHyphenators.insert(
				std::make_pair(language, hyphenator)).first;
		}
		if (found->second == NULL)
			continue;
		int32 points[64];
		int32 count = found->second->GetBreaks(text + start, end - start,
			points, 64);
		for (int32 i = 0; i < count; i++)
			input.hyphens.push_back(start + points[i]);
	}
}


/*static*/ rgb_color
DocumentLayout::AuthorColor(int32 index)
{
	// Dark enough to read on white, apart from each other.
	static const rgb_color kColors[] = {
		{ 185, 28, 28, 255 },	// red
		{ 29, 78, 216, 255 },	// blue
		{ 21, 128, 61, 255 },	// green
		{ 126, 34, 206, 255 },	// purple
		{ 194, 65, 12, 255 },	// orange
		{ 15, 118, 110, 255 },	// teal
		{ 190, 24, 93, 255 },	// pink
		{ 113, 63, 18, 255 }	// brown
	};
	int32 count = sizeof(kColors) / sizeof(kColors[0]);
	return kColors[(index < 0 ? 0 : index) % count];
}


std::string
DocumentLayout::_FieldText(const BDocument& document,
	const document_location& where, const character_attributes& look,
	int32 pageNumber, int32 pageCount)
{
	using namespace BDocumentKit;

	switch (look.field) {
		case B_FIELD_PAGE_NUMBER:
		case B_FIELD_PAGE_COUNT:
		{
			int32 value = look.field == B_FIELD_PAGE_COUNT
				? pageCount : pageNumber;
			return value > 0 ? std::to_string(value) : std::string("#");
		}
		case B_FIELD_DATE:
		case B_FIELD_TIME:
		{
			// Review 6.8: as the locale writes a date and a time.
			time_t now = time(NULL);
			BString text;
			status_t status = look.field == B_FIELD_DATE
				? BDateFormat().Format(text, now, B_SHORT_DATE_FORMAT)
				: BTimeFormat().Format(text, now, B_SHORT_TIME_FORMAT);
			if (status != B_OK) {
				struct tm localTime;
				localtime_r(&now, &localTime);
				char buffer[32];
				strftime(buffer, sizeof(buffer),
					look.field == B_FIELD_DATE ? "%Y-%m-%d" : "%H:%M",
					&localTime);
				text = buffer;
			}
			return text.String();
		}
		case B_FIELD_AUTHOR:
		{
			const char* author = document.Author();
			return author != NULL && author[0] != '\0'
				? std::string(author) : std::string();
		}
		case B_FIELD_TITLE:
		{
			const char* title = document.Title();
			return title != NULL && title[0] != '\0'
				? std::string(title) : std::string();
		}
		case B_FIELD_FILE_NAME:
			return fFileName;
		case B_FIELD_BOOKMARK:
		case B_FIELD_COMMENT_START:
		case B_FIELD_COMMENT_END:
		case B_FIELD_KEPT_START:
		case B_FIELD_KEPT_END:
			// A place in the text, not shown: a zero width space.
			return "\xe2\x80\x8b";
		case B_FIELD_EQUATION:
			// An inline object, drawn by DrawEquation().
			return "\xef\xbf\xbc";
		case B_FIELD_KEPT:
		{
			// An equation, a check box or something else the file had:
			// the text it was read with.
			BString text;
			if (document.GetKept(look.field_target, &text, NULL) != B_OK
				|| text.IsEmpty())
				return "\xe2\x80\x8b";
			text.ReplaceAll('\n', ' ');
			return std::string(text.String(),
				utf8_prefix(text.String(), text.Length(), 4096));
		}
		case B_FIELD_NOTE:
		{
			std::map<int32, int32>::const_iterator found
				= fNoteNumbers.find(look.field_target);
			if (found == fNoteNumbers.end())
				return "?";
			return document.NoteKind(look.field_target) == B_ENDNOTE
				? roman_number(found->second)
				: std::to_string(found->second);
		}
		case B_FIELD_REFERENCE:
		{
			document_location at;
			if (document.GetBookmarkLocation(look.field_target, &at) != B_OK)
				return "?";
			if (look.field_form == B_REFERENCE_TEXT) {
				BParagraph* paragraph = document.ParagraphAt(at);
				std::string text = paragraph != NULL
					? plain_text(paragraph, 80) : std::string();
				return text.empty() ? std::string("?") : text;
			}
			if (look.field_form == B_REFERENCE_DIRECTION) {
				return compare_positions(at, where) < 0
					? B_TRANSLATE("above") : B_TRANSLATE("below");
			}
			fNeedsPages = true;
			std::map<int32, int32>::const_iterator found
				= fBookmarkPages.find(look.field_target);
			return found != fBookmarkPages.end()
				? std::to_string(found->second) : std::string("#");
		}
	}
	return "#";
}


void
DocumentLayout::_NumberNotes(const BDocument& document)
{
	using namespace BDocumentKit;

	fNoteNumbers.clear();
	fEndnotes.clear();
	int32 counts[2] = { 0, 0 };
	auto number = [&](BParagraph* paragraph) {
		for (int32 r = 0; r < paragraph->CountRuns(); r++) {
			const character_attributes& c = paragraph->RunAt(r)->Attributes();
			if (c.field != B_FIELD_NOTE
				|| document.NoteAt(c.field_target) == NULL
				|| fNoteNumbers.find(c.field_target) != fNoteNumbers.end())
				continue;
			int32 kind = document.NoteKind(c.field_target) == B_ENDNOTE
				? 1 : 0;
			fNoteNumbers[c.field_target] = ++counts[kind];
			if (kind == 1)
				fEndnotes.push_back(c.field_target);
		}
	};
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		for (int32 b = 0; b < section->CountBlocks(); b++) {
			BBlock* block = section->BlockAt(b);
			if (block->Kind() == B_PARAGRAPH_BLOCK)
				number(static_cast<BParagraph*>(block));
			for (int32 c = 0; c < count_block_flows(block); c++) {
				BFlow* cell = block_flow_at(block, c);
				for (int32 cb = 0; cb < cell->CountBlocks(); cb++) {
					if (cell->BlockAt(cb)->Kind() == B_PARAGRAPH_BLOCK)
						number(static_cast<BParagraph*>(cell->BlockAt(cb)));
				}
			}
		}
	}
}


const DocumentLayout::NoteLayout&
DocumentLayout::_NoteLayout(const BDocument& document, int32 note,
	float width, std::map<uint64_t, Box>& old)
{
	std::map<int32, NoteLayout>::iterator found = fNoteLayouts.find(note);
	if (found != fNoteLayouts.end() && found->second.width == width)
		return found->second;
	NoteLayout& layout = fNoteLayouts[note];
	layout.boxes.clear();
	layout.tops.clear();
	layout.width = width;
	document_location first = make_position(0, 0, 0,
		BDocumentKit::B_NOTE_FLOW);
	first.note = note;
	BDocumentKit::BFlow* flow = document.NoteAt(note);
	layout.height = _LayoutParagraphs(document, first,
		flow != NULL ? flow->CountBlocks() : 0, width, old, layout.boxes,
		layout.tops);
	return layout;
}


bool
DocumentLayout::_UpdatePageNumbers(const BDocument& document)
{
	using namespace BDocumentKit;

	std::map<std::pair<int32, int32>, int32> headings;
	std::map<int32, int32> bookmarks;
	for (size_t i = 0; i < fBoxes.size(); i++) {
		const Box& box = fBoxes[i];
		if (box.layout == NULL || box.layout->CountLines() == 0
			|| box.firstLine >= (int32)fLines.size())
			continue;
		for (size_t f = 0; f < box.fields.size(); f++) {
			const Field& field = box.fields[f];
			if (field.kind != B_FIELD_BOOKMARK
				|| bookmarks.find(field.target) != bookmarks.end())
				continue;
			int32 line = box.layout->LineFor(field.layoutStart);
			bookmarks[field.target]
				= fPages[fLines[box.firstLine + line].page].number;
		}
		if (box.flow != B_BODY_FLOW || box.cell != 0)
			continue;
		BParagraph* paragraph = document.ParagraphAt(box.section, box.block);
		if (paragraph != NULL && heading_level(document, paragraph) > 0) {
			headings[std::make_pair(box.section, box.block)]
				= fPages[fLines[box.firstLine].page].number;
		}
	}
	bool changed = fNeedsPages
		&& (headings != fHeadingPages || bookmarks != fBookmarkPages);
	fHeadingPages.swap(headings);
	fBookmarkPages.swap(bookmarks);
	return changed;
}


void
DocumentLayout::Layout(const BDocument& document)
{
	// The open comments, highlighted in the text.
	fComments.clear();
	for (int32 i = 0; i < document.CountComments(); i++) {
		int32 id = document.CommentIDAt(i);
		int32 parent = 0;
		bool resolved = false;
		document_extent range;
		if (document.GetComment(id, NULL, NULL, NULL, &parent, &resolved)
				== B_OK
			&& parent == 0 && !resolved
			&& document.GetCommentExtent(id, &range) == B_OK)
			fComments.push_back(std::make_pair(id, range));
	}
	// The document does not change during the layout: its list items are
	// counted once, in both passes.
	BDocumentKit::BListNumbering numbering(&document);
	fNumbering = numbering.InitCheck() == B_OK ? &numbering : NULL;
	// Check of round 8, N32: the equations this layout shows are marked;
	// the rest (deleted, another document) are let go of after it.
	for (auto& entry : fEquations) {
		if (entry.second != NULL)
			entry.second->used = false;
	}
	_Layout(document);
	// A table of contents or a cross-reference shows page numbers of this
	// layout: once more when they moved.
	if (_UpdatePageNumbers(document)) {
		_Layout(document);
		_UpdatePageNumbers(document);
	}
	fNumbering = NULL;
	for (auto it = fEquations.begin(); it != fEquations.end();) {
		if (it->second == NULL || !it->second->used)
			it = fEquations.erase(it);
		else
			++it;
	}

	// Review 5.7: drawing a page looks only at its own decorations.
	fPageDecorations.assign(fPages.size(), std::vector<int32>());
	for (size_t i = 0; i < fDecorations.size(); i++) {
		int32 page = fDecorations[i].page;
		if (page >= 0 && page < (int32)fPageDecorations.size())
			fPageDecorations[page].push_back((int32)i);
	}
}


void
DocumentLayout::_Layout(const BDocument& document)
{
	using namespace BDocumentKit;

	// Keep the paragraphs that did not change.
	std::map<uint64_t, Box> old;
	for (size_t i = 0; i < fBoxes.size(); i++) {
		if (fBoxes[i].layout != NULL)
			old[fBoxes[i].hash] = fBoxes[i];
	}
	std::map<uint64_t, std::shared_ptr<BBitmap> > oldBitmaps;
	oldBitmaps.swap(fBitmaps);

	fBoxes.clear();
	fSectionFirstBox.clear();
	fBlockBox.clear();
	fTables.clear();
	fDecorations.clear();
	fLines.clear();
	fPages.clear();
	fNoteFirstBox.clear();
	fNoteLayouts.clear();
	fNeedsPages = false;
	fWatermark = document.Watermark(&fWatermarkFormat);
	_NumberNotes(document);
	std::set<int32> placedNotes;
	int32 endnoteFirstLine = -1;

	float maxWidth = 0;
	for (int32 s = 0; s < document.CountSections(); s++) {
		float width = document.SectionAt(s)->PageSetup().width;
		maxWidth = std::max(maxWidth, width);
	}
	fWidth = maxWidth + 2 * kPageGap;

	// The floating pictures that text runs beside (round 7), on the page and
	// from its left and top edges.
	struct Floating {
		int32			page;
		BRect			rect;
		std::vector<BRect> rows;	// of a tight one: its outline
	};
	std::vector<Floating> floats;

	float pageTop = kPageGap;
	for (int32 s = 0; s < document.CountSections(); s++) {
		BSection* section = document.SectionAt(s);
		page_setup setup = section->PageSetup();
		float textWidth = std::max(36.0f,
			setup.width - setup.left_margin - setup.right_margin);
		// Columns of the same width, `spacing` apart.
		int32 columns = std::max<int32>(1, std::min<int32>(4,
			setup.columns));
		float spacing = columns > 1 ? std::max(0.0f, setup.column_spacing)
			: 0.0f;
		float column = std::max(36.0f,
			(textWidth - spacing * (columns - 1)) / columns);
		int32 columnIndex = 0;
		fColumnX = setup.left_margin;
		float bottom = setup.height - setup.bottom_margin;
		// The footnotes of the page, from the bottom of its text.
		float noteHeight = 0;
		fSectionFirstBox.push_back((int32)fBoxes.size());
		fBlockBox.push_back(std::vector<int32>());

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

		auto newPage = [&]() {
			PageBox& last = fPages.back();
			last.lineCount = (int32)fLines.size() - last.firstLine;
			last.noteTop = bottom - noteHeight + kNoteGap;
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
			pageEmpty = true;
			columnIndex = 0;
			fColumnX = setup.left_margin;
			noteHeight = 0;
		};
		// The next column, or the first column of a new page.
		auto nextColumn = [&]() {
			if (columnIndex + 1 >= columns) {
				newPage();
				return;
			}
			columnIndex++;
			fColumnX = setup.left_margin + columnIndex * (column + spacing);
			y = setup.top_margin;
			pageEmpty = true;
		};
		auto textBottom = [&]() { return bottom - noteHeight; };
		// The footnotes `box` refers to on its line `line` go on the
		// current page: their height, not yet added.
		auto lineNotes = [&](const Box& box, int32 line,
				std::vector<int32>& notes) {
			float need = 0;
			const LayoutLine& laid = box.layout->LineAt(line);
			for (size_t f = 0; f < box.fields.size(); f++) {
				const Field& field = box.fields[f];
				if (field.kind != B_FIELD_NOTE
					|| field.layoutStart < laid.start
					|| field.layoutStart >= laid.end
					|| document.NoteKind(field.target) != B_FOOTNOTE
					|| fNoteNumbers.find(field.target) == fNoteNumbers.end()
					|| placedNotes.count(field.target) != 0
					|| std::find(notes.begin(), notes.end(), field.target)
						!= notes.end())
					continue;
				notes.push_back(field.target);
				need += _NoteLayout(document, field.target, textWidth, old)
					.height + kNoteSpacing;
			}
			if (need > 0 && noteHeight == 0)
				need += kNoteGap;
			return need;
		};
		auto addNotes = [&](const std::vector<int32>& notes, float need) {
			for (size_t n = 0; n < notes.size(); n++) {
				fPages.back().footnotes.push_back(notes[n]);
				placedNotes.insert(notes[n]);
			}
			noteHeight += need;
		};
		// The lines of a paragraph box, from y on.
		auto placeLines = [&](Box& box) {
			for (int32 l = 0; l < box.layout->CountLines(); l++) {
				const LayoutLine& line = box.layout->LineAt(l);
				std::vector<int32> notes;
				float need = lineNotes(box, l, notes);
				if (!pageEmpty && y + line.height > textBottom() - need) {
					nextColumn();
					notes.clear();
					need = lineNotes(box, l, notes);
				}
				const PageBox& current = fPages.back();
				LineRef ref;
				ref.box = (int32)fBoxes.size();
				ref.line = l;
				ref.page = (int32)fPages.size() - 1;
				ref.x = current.frame.left + fColumnX;
				ref.right = ref.x + column;
				ref.top = current.frame.top + y;
				ref.bottom = ref.top + line.height;
				fLines.push_back(ref);
				addNotes(notes, need);
				y += line.height;
				pageEmpty = false;
			}
			BParagraph* paragraph = document.ParagraphAt(make_position(
				box.section, box.block, 0, box.flow));
			_ParagraphChrome(paragraph, (int32)fBoxes.size(), box.firstLine);
		};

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
			box.table = -1;
			box.cell = 0;
			box.cellBlock = 0;
			box.framePage = -1;
			fBlockBox.back().push_back((int32)fBoxes.size());
			BBlock* block = section->BlockAt(b);

			if (block->Kind() == B_TABLE_BLOCK) {
				int32 firstTableBox = (int32)fBoxes.size();
				_LayoutTable(document, static_cast<BTable*>(block), box,
					column, textBottom(), old, y, pageEmpty, nextColumn);
				// Footnotes in the cells go on the page of their cell.
				for (int32 i = firstTableBox; i < (int32)fBoxes.size(); i++) {
					Box& cellBox = fBoxes[i];
					if (cellBox.layout == NULL)
						continue;
					for (int32 l = 0; l < cellBox.layout->CountLines(); l++) {
						std::vector<int32> notes;
						float need = lineNotes(cellBox, l, notes);
						if (notes.empty())
							continue;
						int32 page = fLines[cellBox.firstLine + l].page;
						for (size_t n = 0; n < notes.size(); n++) {
							fPages[page].footnotes.push_back(notes[n]);
							placedNotes.insert(notes[n]);
						}
						if (page == (int32)fPages.size() - 1)
							noteHeight += need;
					}
				}
				continue;
			}

			if (block->Kind() == B_CONTENTS_BLOCK) {
				// The headings of the document, a line each, with the page
				// number of the layout before.
				BContentsBlock* contents = static_cast<BContentsBlock*>(block);
				const contents_format& format = contents->Format();
				character_attributes base = document.DefaultAttributes();
				if (base.family[0] == '\0')
					strlcpy(base.family, kFallbackFamily, sizeof(base.family));
				float size = base.size > 0 ? base.size : 11;
				if ((format.flags & B_CONTENTS_PAGE_NUMBERS) != 0)
					fNeedsPages = true;
				struct Entry {
					std::string text;
					int32 level;
					document_location target;
				};
				std::vector<Entry> entries;
				document_location none = {};
				none.section = -1;
				const char* title = contents->Title();
				if (title != NULL && title[0] != '\0') {
					Entry entry = { title, 0, none };
					entries.push_back(entry);
				}
				size_t headings = entries.size();
				for (int32 hs = 0; hs < document.CountSections(); hs++) {
					BSection* other = document.SectionAt(hs);
					for (int32 hb = 0; hb < other->CountBlocks(); hb++) {
						BBlock* candidate = other->BlockAt(hb);
						if (candidate->Kind() != B_PARAGRAPH_BLOCK)
							continue;
						BParagraph* heading
							= static_cast<BParagraph*>(candidate);
						int32 level = heading_level(document, heading);
						if (level == 0 || level > format.levels)
							continue;
						Entry entry = { plain_text(heading, 200), level,
							make_position(hs, hb, 0) };
						if (!entry.text.empty())
							entries.push_back(entry);
					}
				}
				if (entries.size() == headings) {
					Entry entry = { B_TRANSLATE("No headings yet"), 1,
						none };
					entries.push_back(entry);
				}
				if (!pageEmpty)
					y += 6;
				box.framePage = -1;
				for (size_t e = 0; e < entries.size(); e++) {
					const Entry& entry = entries[e];
					float entrySize = entry.level == 0 ? size * 1.3f : size;
					float height = ceilf(entrySize * 1.6f);
					if (!pageEmpty && y + height > textBottom())
						nextColumn();
					const PageBox& current = fPages.back();
					Decoration decoration;
					decoration.page = (int32)fPages.size() - 1;
					decoration.kind = Decoration::kEntry;
					float indent = entry.level > 1
						? (entry.level - 1) * 18.0f : 0;
					decoration.rect.Set(current.frame.left + fColumnX + indent,
						current.frame.top + y,
						current.frame.left + fColumnX + column,
						current.frame.top + y + height);
					decoration.color = base.color;
					decoration.color.alpha = 255;
					decoration.width = 0;
					decoration.box = (int32)fBoxes.size();
					decoration.text = entry.text;
					decoration.family = base.family;
					decoration.face = entry.level <= 1 ? B_BOLD_FACE : 0;
					decoration.size = entrySize;
					decoration.target = entry.target;
					if (e >= headings && entry.level > 0
						&& entry.target.flow == B_BODY_FLOW
						&& (format.flags & B_CONTENTS_PAGE_NUMBERS) != 0
						&& e < entries.size()) {
						std::map<std::pair<int32, int32>, int32>::iterator
							page = fHeadingPages.find(std::make_pair(
								entry.target.section, entry.target.block));
						bool known = page != fHeadingPages.end();
						decoration.number = known
							? std::to_string(page->second) : "#";
						decoration.leader
							= (format.flags & B_CONTENTS_DOT_LEADERS) != 0;
					}
					if ((format.flags & B_CONTENTS_LINKS) == 0)
						decoration.target.section = -1;
					fDecorations.push_back(decoration);
					BRect frame(current.frame.left + fColumnX,
						decoration.rect.top,
						current.frame.left + fColumnX + column,
						decoration.rect.bottom);
					if (box.framePage < 0) {
						box.framePage = decoration.page;
						box.frame = frame;
					} else if (box.framePage == decoration.page)
						box.frame = box.frame | frame;
					y += height;
					pageEmpty = false;
				}
				y += 6;
				fBoxes.push_back(box);
				continue;
			}

			if (block->Kind() == B_SHAPE_BLOCK
				&& static_cast<BShapeBlock*>(block)->ShapeKind()
					== B_SHAPE_TEXT_BOX) {
				_LayoutTextBox(document, static_cast<BShapeBlock*>(block),
					box, column, textBottom(), old, y, pageEmpty,
					nextColumn);
				continue;
			}

			if (block->Kind() == B_SHAPE_BLOCK
				|| block->Kind() == B_CHART_BLOCK) {
				// On a line of its own, like a picture.
				float width;
				float height;
				int32 alignment;
				Decoration decoration;
				if (block->Kind() == B_SHAPE_BLOCK) {
					BShapeBlock* shape = static_cast<BShapeBlock*>(block);
					const shape_format& format = shape->Format();
					width = format.width;
					height = format.height;
					alignment = format.alignment;
					decoration.kind = Decoration::kShape;
					decoration.shape = shape->ShapeKind();
					decoration.color = format.line_color;
					decoration.fill = format.fill_color;
					decoration.width = format.line_width;
					decoration.flags = format.flags;
				} else {
					BChartBlock* chart = static_cast<BChartBlock*>(block);
					const chart_format& format = chart->Format();
					width = format.width;
					height = format.height;
					alignment = format.alignment;
					decoration.kind = Decoration::kChart;
					decoration.color = make_color(0, 0, 0, 255);
					decoration.width = 0;
					decoration.chart.reset(new(std::nothrow) BChartBlock(
						*chart));
				}
				width = std::max(4.0f, width);
				height = std::max(4.0f, height);
				if (width > column) {
					height *= column / width;
					width = column;
				}
				float room = textBottom() - setup.top_margin;
				float fit = room - 12;
				if (!(fit >= 1))
					fit = 1;
				if (height > fit) {
					width *= fit / height;
					height = fit;
				}
				if (!pageEmpty)
					y += 6;
				if (!pageEmpty && y + height > textBottom())
					nextColumn();
				float left = alignment == B_PARAGRAPH_ALIGN_RIGHT
					? column - width : alignment == B_PARAGRAPH_ALIGN_CENTER
						? (column - width) / 2 : 0;
				const PageBox& current = fPages.back();
				box.frame.Set(current.frame.left + fColumnX + left,
					current.frame.top + y,
					current.frame.left + fColumnX + left + width,
					current.frame.top + y + height);
				box.framePage = (int32)fPages.size() - 1;
				decoration.page = box.framePage;
				decoration.rect = box.frame;
				decoration.box = (int32)fBoxes.size();
				fDecorations.push_back(decoration);
				y += height + 6;
				pageEmpty = false;
				fBoxes.push_back(box);
				continue;
			}

			if (block->Kind() == B_IMAGE_BLOCK) {
				BImageBlock* image = static_cast<BImageBlock*>(block);
				const image_format& format = image->Format();
				float width = std::max(4.0f, format.width);
				float height = std::max(4.0f, format.height);
				// Round 7: a floating picture is placed on the page and
				// takes no room in the text; the text beside it leaves room
				// for it (square, tight, top and bottom) or not (behind, in
				// front). A top-and-bottom picture without a place of its
				// own stays in the text, as before.
				bool positioned = (format.flags & B_IMAGE_POSITIONED) != 0;
				bool floating = format.wrap != B_IMAGE_WRAP_INLINE
					&& (format.wrap != B_IMAGE_WRAP_TOP_BOTTOM || positioned);
				float widest = floating ? textWidth : column;
				if (width > widest) {
					height *= widest / width;
					width = widest;
				}
				float room = textBottom() - setup.top_margin;
				float fit = room - 24;
				if (!(fit >= 1))
					fit = 1;
				if (height > fit) {
					width *= fit / height;
					height = fit;
				}
				const char* caption = image->Caption();
				bool hasCaption = caption != NULL && caption[0] != '\0';
				float total = height + (hasCaption ? 18 : 0);
				if (!floating && !pageEmpty)
					y += 6;
				if (!pageEmpty && y + total > textBottom()
					&& (!floating || !positioned
						|| format.vertical == B_IMAGE_RELATIVE_PARAGRAPH))
					nextColumn();
				float left = 0;
				if (format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT
					|| (format.wrap != B_IMAGE_WRAP_SQUARE_LEFT
						&& format.alignment == B_PARAGRAPH_ALIGN_RIGHT))
					left = column - width;
				else if (format.wrap != B_IMAGE_WRAP_SQUARE_LEFT
					&& format.alignment == B_PARAGRAPH_ALIGN_CENTER)
					left = (column - width) / 2;
				// From the page's left and top edges.
				float pictureX = fColumnX + left;
				float pictureY = y;
				if (floating && positioned) {
					float areaLeft = fColumnX;
					float areaWidth = column;
					if (format.horizontal == B_IMAGE_RELATIVE_PAGE) {
						areaLeft = 0;
						areaWidth = setup.width;
					} else if (format.horizontal == B_IMAGE_RELATIVE_MARGIN) {
						areaLeft = setup.left_margin;
						areaWidth = textWidth;
					}
					if ((format.flags & B_IMAGE_ALIGNED) == 0)
						pictureX = areaLeft + format.x;
					else if (format.alignment == B_PARAGRAPH_ALIGN_RIGHT)
						pictureX = areaLeft + areaWidth - width;
					else if (format.alignment == B_PARAGRAPH_ALIGN_CENTER)
						pictureX = areaLeft + (areaWidth - width) / 2;
					else
						pictureX = areaLeft;
					if (format.vertical == B_IMAGE_RELATIVE_PAGE)
						pictureY = format.y;
					else if (format.vertical == B_IMAGE_RELATIVE_MARGIN)
						pictureY = setup.top_margin + format.y;
					else
						pictureY = y + format.y;
				}
				if (floating) {
					// On the page, all of it.
					pictureX = std::max(0.0f, std::min(pictureX,
						setup.width - width));
					pictureY = std::max(0.0f, std::min(pictureY,
						setup.height - total));
				}
				left = pictureX - fColumnX;
				const PageBox& current = fPages.back();
				box.frame.Set(current.frame.left + pictureX,
					current.frame.top + pictureY,
					current.frame.left + pictureX + width,
					current.frame.top + pictureY + height);
				box.framePage = (int32)fPages.size() - 1;
				box.imageWrap = format.wrap;
				box.anchor.Set(fColumnX, y);

				// The picture, decoded once for as long as it is shown.
				// Every byte counts: two pictures that differ only
				// in a few bytes are not mixed up.
				// Review 5.6: the hash is made when the data is set.
				size_t size = image->DataSize();
				const uint8* data = static_cast<const uint8*>(image->Data());
				uint64_t key = hash_value(image->DataHash(), size);
				key = hash_value(key, width);
				key = hash_value(key, height);
				std::map<uint64_t, std::shared_ptr<BBitmap> >::iterator found
					= fBitmaps.find(key);
				if (found != fBitmaps.end())
					box.bitmap = found->second;
				else {
					found = oldBitmaps.find(key);
					if (found != oldBitmaps.end())
						box.bitmap = found->second;
					else if (size > 0) {
						BMemoryIO stream(data, size);
						box.bitmap.reset(shown_bitmap(
							BTranslationUtils::GetBitmap(&stream), width,
							height));
					}
					fBitmaps[key] = box.bitmap;
				}

				Decoration decoration;
				decoration.page = box.framePage;
				decoration.kind = Decoration::kImage;
				decoration.rect = box.frame;
				decoration.color = make_color(0, 0, 0, 255);
				decoration.width = 0;
				decoration.box = (int32)fBoxes.size();
				decoration.front = format.wrap == B_IMAGE_WRAP_IN_FRONT;
				fDecorations.push_back(decoration);
				decoration.front = false;
				if (hasCaption) {
					decoration.kind = Decoration::kCaption;
					if (floating)
						decoration.rect.Set(box.frame.left,
							box.frame.bottom + 2, box.frame.right,
							box.frame.bottom + 18);
					else
						decoration.rect.Set(box.frame.left - left,
							box.frame.bottom + 2, box.frame.left - left
								+ column, box.frame.bottom + 18);
					decoration.text = caption;
					fDecorations.push_back(decoration);
				}
				if (!floating) {
					y += total + 6;
					pageEmpty = false;
				} else if (format.wrap != B_IMAGE_WRAP_BEHIND
					&& format.wrap != B_IMAGE_WRAP_IN_FRONT) {
					// The room the text leaves it, Word's distance from
					// the text: 9 points beside it (wp:anchor distL and
					// distR), none above and below.
					const float kBeside = 9;
					Floating room;
					room.page = box.framePage;
					room.rect.Set(pictureX - kBeside, pictureY,
						pictureX + width + kBeside, pictureY + total);
					if (format.wrap == B_IMAGE_WRAP_TIGHT
						&& box.bitmap != NULL)
						tight_rows(*box.bitmap, room.rect, kBeside,
							hasCaption ? 18 : 0, room.rows);
					// No text on the side the wrap leaves empty.
					bool noLeft = format.wrap == B_IMAGE_WRAP_TOP_BOTTOM
						|| format.wrap == B_IMAGE_WRAP_SQUARE_LEFT
						|| (format.wrap != B_IMAGE_WRAP_SQUARE_RIGHT
							&& format.side == B_IMAGE_SIDE_RIGHT);
					bool noRight = format.wrap == B_IMAGE_WRAP_TOP_BOTTOM
						|| format.wrap == B_IMAGE_WRAP_SQUARE_RIGHT
						|| (format.wrap != B_IMAGE_WRAP_SQUARE_LEFT
							&& format.side == B_IMAGE_SIDE_LEFT);
					for (size_t r = 0; r <= room.rows.size(); r++) {
						BRect& rect = r < room.rows.size() ? room.rows[r]
							: room.rect;
						if (noLeft)
							rect.left = -1e6f;
						if (noRight)
							rect.right = 1e6f;
					}
					floats.push_back(room);
				}
				fBoxes.push_back(box);
				continue;
			}

			if (block->Kind() != B_PARAGRAPH_BLOCK) {
				fBoxes.push_back(box);
				continue;
			}

			std::vector<character_attributes> attributes;
			ParagraphInput input;
			uint64_t hash = _Input(document, make_position(s, b, 0), column,
				0, 0, input, attributes, box.label, box.labelX, box.fields);
			box.runAttributes = attributes;
			box.paragraphChange = fParagraphChange;
			box.hash = hash;
			// Review 5.3: laid out without pictures beside it only when
			// that layout is used, not before the room is known.
			std::shared_ptr<ParagraphLayout> plainLayout;
			auto plain = [&]() {
				if (plainLayout != NULL)
					return plainLayout;
				std::map<uint64_t, Box>::iterator found = old.find(hash);
				if (found != old.end()
					&& same_paragraph(found->second.layout,
						found->second.label, input, box.label))
					plainLayout = found->second.layout;
				else {
					plainLayout.reset(new ParagraphLayout);
					plainLayout->Layout(input, Fonts());
				}
				return plainLayout;
			};

			const paragraph_attributes& paragraphAttributes
				= static_cast<BParagraph*>(block)->Attributes();
			if ((paragraphAttributes.flags & B_PAGE_BREAK_BEFORE) != 0
				&& (!pageEmpty || columnIndex > 0))
				newPage();
			else if ((paragraphAttributes.flags & B_COLUMN_BREAK_BEFORE) != 0
				&& !pageEmpty)
				nextColumn();
			// Review 4.5: a paragraph kept with the next one (a heading)
			// goes to the next column or page when it and the first line
			// of the next paragraph do not fit, as in Word and
			// LibreOffice. A chain of them moves as one; a chain taller
			// than the page stays.
			if ((paragraphAttributes.flags & B_KEEP_WITH_NEXT) != 0
				&& !pageEmpty) {
				float need = paragraphAttributes.space_before;
				const std::shared_ptr<ParagraphLayout>& own = plain();
				for (int32 l = 0; l < own->CountLines(); l++)
					need += own->LineAt(l).height;
				need += paragraphAttributes.space_after;
				for (int32 k = b + 1, chain = 0;
						k < section->CountBlocks() && chain < kMaxKeepChain;
						k++, chain++) {
					BBlock* following = section->BlockAt(k);
					if (following == NULL)
						break;
					if (following->Kind() != B_PARAGRAPH_BLOCK) {
						// Check of round 8, 4.5: a heading stays with the
						// table, picture or shape after it too. A floating
						// picture takes no room; the chain goes on past it.
						float height = 0;
						if (!_KeepBlockHeight(document, s, k, column,
								textBottom() - setup.top_margin, old,
								&height)) {
							if (following->Kind() == B_IMAGE_BLOCK)
								continue;
							break;
						}
						need += height;
						break;
					}
					std::shared_ptr<ParagraphLayout> laid
						= _KeepLayout(document, make_position(s, k, 0),
							column, old);
					if (laid == NULL || laid->CountLines() == 0)
						break;
					const paragraph_attributes& nextAttributes
						= static_cast<BParagraph*>(following)->Attributes();
					need += nextAttributes.space_before;
					if ((nextAttributes.flags & B_KEEP_WITH_NEXT) == 0) {
						need += laid->LineAt(0).height;
						break;
					}
					for (int32 l = 0; l < laid->CountLines(); l++)
						need += laid->LineAt(l).height;
					need += nextAttributes.space_after;
				}
				if (y + need > textBottom()
					&& need <= textBottom() - setup.top_margin)
					nextColumn();
			}
			BBlock* previous = b > 0 ? section->BlockAt(b - 1) : NULL;
			BBlock* next = b + 1 < section->CountBlocks()
				? section->BlockAt(b + 1) : NULL;
			if (!pageEmpty && !same_contextual(previous, block))
				y += paragraphAttributes.space_before;
			// Beside the floating pictures of the page (round 7): laid out
			// again with the room they take, from where the paragraph starts.
			std::vector<LayoutExclusion> rooms;
			for (size_t f = 0; f < floats.size(); f++) {
				if (floats[f].page != (int32)fPages.size() - 1)
					continue;
				const std::vector<BRect>& rows = floats[f].rows;
				size_t count = rows.empty() ? 1 : rows.size();
				for (size_t r = 0; r < count; r++) {
					const BRect& rect = rows.empty() ? floats[f].rect : rows[r];
					if (rect.bottom <= y || rect.top >= textBottom())
						continue;
					LayoutExclusion room;
					room.top = rect.top - y;
					room.bottom = rect.bottom - y;
					room.left = rect.left - fColumnX;
					room.right = rect.right - fColumnX;
					rooms.push_back(room);
				}
			}
			if (!rooms.empty()) {
				input.exclusions = rooms;
				uint64_t wrapped = hash;
				for (size_t r = 0; r < rooms.size(); r++) {
					wrapped = hash_value(wrapped, rooms[r].top);
					wrapped = hash_value(wrapped, rooms[r].bottom);
					wrapped = hash_value(wrapped, rooms[r].left);
					wrapped = hash_value(wrapped, rooms[r].right);
				}
				// Review 4.22: the same hash is not enough; the paragraph
				// and the room beside it must be the same.
				std::map<uint64_t, Box>::iterator again = old.find(wrapped);
				if (again != old.end()
					&& same_paragraph(again->second.layout,
						again->second.label, input, box.label))
					box.layout = again->second.layout;
				else {
					box.layout.reset(new ParagraphLayout);
					box.layout->Layout(input, Fonts());
				}
				box.hash = wrapped;
			} else
				box.layout = plain();
			placeLines(box);
			if (!same_contextual(block, next))
				y += paragraphAttributes.space_after;
			fBoxes.push_back(box);
		}

		// The endnotes after the text of the last section.
		if (s == document.CountSections() - 1 && !fEndnotes.empty()) {
			endnoteFirstLine = (int32)fLines.size();
			y += kNoteGap;
			if (!pageEmpty && y + 24 > textBottom())
				nextColumn();
			const PageBox& current = fPages.back();
			Decoration rule;
			rule.page = (int32)fPages.size() - 1;
			rule.kind = Decoration::kLine;
			rule.rect.Set(current.frame.left + fColumnX,
				current.frame.top + y - kNoteGap / 2,
				current.frame.left + fColumnX + column / 3,
				current.frame.top + y - kNoteGap / 2);
			rule.color = make_color(150, 150, 150, 255);
			rule.width = 0.5f;
			rule.box = -1;
			fDecorations.push_back(rule);
			for (size_t n = 0; n < fEndnotes.size(); n++) {
				const NoteLayout& note = _NoteLayout(document, fEndnotes[n],
					column, old);
				fNoteFirstBox[fEndnotes[n]] = (int32)fBoxes.size();
				int32 noteFirstLine = (int32)fLines.size();
				int32 noteFirstBox = (int32)fBoxes.size();
				for (size_t b = 0; b < note.boxes.size(); b++) {
					Box noteBox = note.boxes[b];
					noteBox.firstLine = (int32)fLines.size();
					if (noteBox.layout != NULL)
						placeLines(noteBox);
					fBoxes.push_back(noteBox);
				}
				for (int32 i = noteFirstBox; i < (int32)fBoxes.size(); i++) {
					fBoxes[i].groupFirst = noteFirstLine;
					fBoxes[i].groupEnd = (int32)fLines.size();
				}
				y += kNoteSpacing;
			}
		}

		PageBox& last = fPages.back();
		last.lineCount = (int32)fLines.size() - last.firstLine;
		last.noteTop = bottom - noteHeight + kNoteGap;
		pageTop = last.frame.bottom + kPageGap;
	}
	fHeight = pageTop;

	fBodyLines = (int32)fLines.size();
	int32 bodyEnd = endnoteFirstLine >= 0 ? endnoteFirstLine : fBodyLines;
	for (size_t i = 0; i < fBoxes.size(); i++) {
		if (fBoxes[i].flow == B_BODY_FLOW)
			fBoxes[i].groupEnd = bodyEnd;
	}
	_LayoutFlows(document, old);
}


std::shared_ptr<ParagraphLayout>
DocumentLayout::_KeepLayout(const BDocument& document,
	const document_location& where, float width,
	std::map<uint64_t, Box>& old)
{
	if (document.ParagraphAt(where) == NULL)
		return std::shared_ptr<ParagraphLayout>();
	Box box;
	box.labelX = 0;
	box.section = where.section;
	box.block = where.block;
	box.flow = where.flow;
	box.note = where.note;
	box.page = -1;
	box.groupFirst = 0;
	box.groupEnd = 0;
	box.firstLine = 0;
	box.table = -1;
	box.cell = 0;
	box.cellBlock = 0;
	box.framePage = -1;
	std::vector<character_attributes> attributes;
	ParagraphInput input;
	// _Input() sets the change of the paragraph it reads; the one being
	// laid out keeps its own.
	int32 change = fParagraphChange;
	uint64_t hash = _Input(document, where, width, 0, 0, input, attributes,
		box.label, box.labelX, box.fields);
	fParagraphChange = change;
	box.hash = hash;
	std::map<uint64_t, Box>::iterator found = old.find(hash);
	if (found != old.end() && same_paragraph(found->second.layout,
			found->second.label, input, box.label))
		return found->second.layout;
	box.layout.reset(new ParagraphLayout);
	box.layout->Layout(input, Fonts());
	old[hash] = box;
	return box.layout;
}


bool
DocumentLayout::_KeepBlockHeight(const BDocument& document, int32 s,
	int32 k, float column, float room, std::map<uint64_t, Box>& old,
	float* height)
{
	using namespace BDocumentKit;

	const BSection* section = document.SectionAt(s);
	BBlock* block = section != NULL ? section->BlockAt(k) : NULL;
	if (block == NULL)
		return false;

	switch (block->Kind()) {
		case B_IMAGE_BLOCK:
		{
			// As the picture is placed below: scaled to the column and the
			// page, its caption, 6 points before it.
			const BImageBlock* image = static_cast<BImageBlock*>(block);
			const image_format& format = image->Format();
			bool positioned = (format.flags & B_IMAGE_POSITIONED) != 0;
			if (format.wrap != B_IMAGE_WRAP_INLINE
				&& (format.wrap != B_IMAGE_WRAP_TOP_BOTTOM || positioned))
				return false;
			float width = std::max(4.0f, format.width);
			float h = std::max(4.0f, format.height);
			if (width > column)
				h *= column / width;
			float fit = std::max(1.0f, room - 24);
			h = std::min(h, fit);
			const char* caption = image->Caption();
			*height = 6 + h + (caption != NULL && caption[0] != '\0' ? 18 : 0);
			return true;
		}
		case B_SHAPE_BLOCK:
		{
			const BShapeBlock* shape = static_cast<BShapeBlock*>(block);
			const shape_format& format = shape->Format();
			if (shape->ShapeKind() == B_SHAPE_TEXT_BOX) {
				// As _LayoutTextBox(): its paragraphs inside the padding.
				float padding = 6 + format.line_width;
				float width = std::max(36.0f, std::min(format.width, column));
				document_location where = make_position(s, k, 0);
				where.cell = 1;
				where.cell_block = 0;
				std::vector<Box> boxes;
				std::vector<float> tops;
				BFlow* flow = shape->Flow();
				float content = _LayoutParagraphs(document, where,
					flow != NULL ? flow->CountBlocks() : 0,
					width - 2 * padding, old, boxes, tops);
				*height = 6 + std::max(format.height, content + 2 * padding);
				return true;
			}
			float width = std::max(4.0f, format.width);
			float h = std::max(4.0f, format.height);
			if (width > column)
				h *= column / width;
			*height = 6 + std::min(h, std::max(1.0f, room - 12));
			return true;
		}
		case B_CHART_BLOCK:
		{
			const chart_format& format
				= static_cast<BChartBlock*>(block)->Format();
			float width = std::max(4.0f, format.width);
			float h = std::max(4.0f, format.height);
			if (width > column)
				h *= column / width;
			*height = 6 + std::min(h, std::max(1.0f, room - 12));
			return true;
		}
		case B_TABLE_BLOCK:
		{
			// As _LayoutTable(): the first rows that go to a page together
			// (those a cell spans), 6 points before them.
			const BTable* table = static_cast<BTable*>(block);
			const table_format& format = table->Format();
			int32 rows = table->CountRows();
			int32 columns = table->CountColumns();
			if (rows < 1 || columns < 1
				|| (int64)rows * columns > kMaxTableCells)
				return false;
			float padding = std::max(0.0f, format.cell_padding);
			float scale = table->Width() > column
				? column / table->Width() : 1.0f;
			std::vector<float> columnX(columns + 1, 0);
			for (int32 c = 0; c < columns; c++)
				columnX[c + 1] = columnX[c] + table->ColumnWidth(c) * scale;
			// The cells that start in the first rows, with their spans.
			std::vector<int32> owner(columns * std::min(rows, 64), -1);
			int32 r1 = 0;
			std::vector<int32> rowSpan(owner.size(), 1);
			std::vector<int32> columnSpan(owner.size(), 1);
			int32 known = (int32)owner.size() / columns;
			for (int32 r = 0; r <= r1 && r < known; r++) {
				for (int32 c = 0; c < columns; c++) {
					int32 index = r * columns + c;
					if (owner[index] >= 0)
						continue;
					const table_cell_format& cellFormat
						= table->CellFormat(r, c);
					int32 across = std::max<int32>(1,
						std::min(cellFormat.column_span, columns - c));
					int32 down = std::max<int32>(1,
						std::min(cellFormat.row_span, rows - r));
					for (int32 rr = r; rr < r + down && rr < known; rr++) {
						for (int32 cc = c; cc < c + across; cc++) {
							if (owner[rr * columns + cc] < 0)
								owner[rr * columns + cc] = index;
						}
					}
					rowSpan[index] = down;
					columnSpan[index] = across;
					r1 = std::max(r1, r + down - 1);
				}
			}
			r1 = std::min(r1, known - 1);
			std::vector<float> rowHeight(r1 + 1, 2 * padding + 4);
			std::vector<float> contentHeight((r1 + 1) * columns, 0);
			document_location where = make_position(s, k, 0);
			for (int32 index = 0; index < (r1 + 1) * columns; index++) {
				if (owner[index] != index)
					continue;
				int32 c = index % columns;
				float width = std::max(12.0f, columnX[c + columnSpan[index]]
					- columnX[c] - 2 * padding);
				where.cell = index + 1;
				where.cell_block = 0;
				BFlow* flow = table->CellAt(index);
				std::vector<Box> boxes;
				std::vector<float> tops;
				contentHeight[index] = _LayoutParagraphs(document, where,
					flow != NULL ? flow->CountBlocks() : 0, width, old, boxes,
					tops);
				if (rowSpan[index] == 1) {
					int32 r = index / columns;
					rowHeight[r] = std::max(rowHeight[r],
						contentHeight[index] + 2 * padding);
				}
			}
			for (int32 index = 0; index < (r1 + 1) * columns; index++) {
				if (owner[index] != index || rowSpan[index] == 1)
					continue;
				int32 r = index / columns;
				int32 last = std::min(r + rowSpan[index] - 1, r1);
				float have = 0;
				for (int32 rr = r; rr <= last; rr++)
					have += rowHeight[rr];
				float need = contentHeight[index] + 2 * padding;
				if (need > have)
					rowHeight[last] += need - have;
			}
			float total = 6;
			for (int32 r = 0; r <= r1; r++)
				total += std::max(rowHeight[r], table->RowHeight(r));
			*height = total;
			return true;
		}
		default:
			return false;
	}
}


float
DocumentLayout::_LayoutParagraphs(const BDocument& document,
	const document_location& first, int32 count, float width,
	std::map<uint64_t, Box>& old, std::vector<Box>& boxes,
	std::vector<float>& tops)
{
	using namespace BDocumentKit;

	float y = 0;
	for (int32 b = 0; b < count; b++) {
		document_location where = first;
		if (first.cell != 0)
			where.cell_block = b;
		else
			where.block = b;
		Box box;
		box.labelX = 0;
		box.section = first.section;
		box.block = where.block;
		box.flow = first.flow;
		box.note = first.note;
		box.page = -1;
		box.groupFirst = 0;
		box.groupEnd = 0;
		box.hash = 0;
		box.firstLine = 0;
		box.table = -1;
		box.cell = first.cell;
		box.cellBlock = first.cell != 0 ? b : 0;
		box.framePage = -1;
		BParagraph* paragraph = document.ParagraphAt(where);
		if (paragraph == NULL) {
			// A nested table or an image in a cell is kept, not shown.
			boxes.push_back(box);
			tops.push_back(y);
			continue;
		}
		std::vector<character_attributes> attributes;
		ParagraphInput input;
		uint64_t hash = _Input(document, where, width, 0, 0, input,
			attributes, box.label, box.labelX, box.fields);
		std::shared_ptr<ParagraphLayout> layout;
		std::map<uint64_t, Box>::iterator found = old.find(hash);
		if (found != old.end() && same_paragraph(found->second.layout,
				found->second.label, input, box.label))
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
		box.paragraphChange = fParagraphChange;
		box.hash = hash;
		const paragraph_attributes& paragraphAttributes
			= paragraph->Attributes();
		BFlow* cellFlow = document.FlowAt(where);
		BBlock* previous = cellFlow != NULL && b > 0
			? cellFlow->BlockAt(b - 1) : NULL;
		BBlock* next = cellFlow != NULL && b + 1 < count
			? cellFlow->BlockAt(b + 1) : NULL;
		if (b > 0 && !same_contextual(previous, paragraph))
			y += paragraphAttributes.space_before;
		tops.push_back(y);
		for (int32 l = 0; l < layout->CountLines(); l++)
			y += layout->LineAt(l).height;
		if (b + 1 < count && !same_contextual(paragraph, next))
			y += paragraphAttributes.space_after;
		boxes.push_back(box);
	}
	return y;
}


void
DocumentLayout::_LayoutTable(const BDocument& document,
	const BDocumentKit::BTable* table, Box& tableBox, float column,
	float bottom, std::map<uint64_t, Box>& old, float& y, bool& pageEmpty,
	const std::function<void()>& newPage)
{
	using namespace BDocumentKit;

	const table_format& format = table->Format();
	int32 rows = table->CountRows();
	int32 columns = table->CountColumns();
	// Review 2.16: BTable keeps at least one cell and at most
	// kMaxTableCells; a table without cells has nothing to lay out.
	if (rows < 1 || columns < 1
		|| (int64)rows * columns > BDocumentKit::kMaxTableCells)
		return;
	float padding = std::max(0.0f, format.cell_padding);
	float scale = table->Width() > column ? column / table->Width() : 1.0f;
	std::vector<float> columnX(columns + 1, 0);
	for (int32 c = 0; c < columns; c++)
		columnX[c + 1] = columnX[c] + table->ColumnWidth(c) * scale;

	TableInfo info;
	info.box = (int32)fBoxes.size();
	info.rows = rows;
	info.columns = columns;
	int32 cells = rows * columns;
	info.owner.assign(cells, -1);
	info.cellFrames.assign(cells, BRect());
	info.cellPage.assign(cells, -1);
	info.cellFirstBox.assign(cells, 0);
	info.cellBoxCount.assign(cells, 0);
	info.cellFirstLine.assign(cells, 0);
	info.cellLineEnd.assign(cells, 0);
	std::vector<int32> rowSpan(cells, 1);
	std::vector<int32> columnSpan(cells, 1);
	for (int32 r = 0; r < rows; r++) {
		for (int32 c = 0; c < columns; c++) {
			int32 index = r * columns + c;
			if (info.owner[index] >= 0)
				continue;
			const table_cell_format& cellFormat = table->CellFormat(r, c);
			int32 across = std::max<int32>(1,
				std::min(cellFormat.column_span, columns - c));
			int32 down = std::max<int32>(1,
				std::min(cellFormat.row_span, rows - r));
			for (int32 rr = r; rr < r + down; rr++) {
				for (int32 cc = c; cc < c + across; cc++) {
					if (info.owner[rr * columns + cc] < 0)
						info.owner[rr * columns + cc] = index;
				}
			}
			rowSpan[index] = down;
			columnSpan[index] = across;
		}
	}

	tableBox.table = (int32)fTables.size();
	fBoxes.push_back(tableBox);
	fTables.push_back(info);
	int32 tableIndex = tableBox.table;
	fTables[tableIndex].firstLine = (int32)fLines.size();

	document_location cellPosition = make_position(tableBox.section,
		tableBox.block, 0);
	const rgb_color noColor = make_color(0, 0, 0, 0);
	if (!pageEmpty)
		y += 6;

	int32 r0 = 0;
	while (r0 < rows) {
		// Rows that a cell spans stay together on one page.
		int32 r1 = r0;
		for (int32 r = r0; r <= r1; r++) {
			for (int32 c = 0; c < columns; c++) {
				int32 index = r * columns + c;
				if (fTables[tableIndex].owner[index] == index)
					r1 = std::max(r1, r + rowSpan[index] - 1);
			}
		}

		// Lay out the cells of these rows.
		int32 first = r0 * columns;
		int32 end = (r1 + 1) * columns;
		std::vector<std::vector<Box> > cellBoxes(end - first);
		std::vector<std::vector<float> > cellTops(end - first);
		std::vector<float> contentHeight(end - first, 0);
		for (int32 index = first; index < end; index++) {
			if (fTables[tableIndex].owner[index] != index)
				continue;
			int32 c = index % columns;
			float width = std::max(12.0f, columnX[c + columnSpan[index]]
				- columnX[c] - 2 * padding);
			cellPosition.cell = index + 1;
			cellPosition.cell_block = 0;
			BFlow* flow = table->CellAt(index);
			int32 count = flow != NULL ? flow->CountBlocks() : 0;
			contentHeight[index - first] = _LayoutParagraphs(document,
				cellPosition, count, width, old, cellBoxes[index - first],
				cellTops[index - first]);
		}
		std::vector<float> rowHeight(r1 - r0 + 1, 2 * padding + 4);
		for (int32 index = first; index < end; index++) {
			if (fTables[tableIndex].owner[index] != index
				|| rowSpan[index] != 1)
				continue;
			int32 r = index / columns - r0;
			rowHeight[r] = std::max(rowHeight[r],
				contentHeight[index - first] + 2 * padding);
		}
		for (int32 index = first; index < end; index++) {
			if (fTables[tableIndex].owner[index] != index
				|| rowSpan[index] == 1)
				continue;
			int32 r = index / columns - r0;
			float have = 0;
			for (int32 rr = r; rr < r + rowSpan[index]; rr++)
				have += rowHeight[rr];
			float need = contentHeight[index - first] + 2 * padding;
			if (need > have)
				rowHeight[r + rowSpan[index] - 1] += need - have;
		}
		for (size_t r = 0; r < rowHeight.size(); r++) {
			float asked = table->RowHeight((int32)r + r0);
			if (asked > rowHeight[r])
				rowHeight[r] = asked;
		}
		float groupHeight = 0;
		for (size_t r = 0; r < rowHeight.size(); r++)
			groupHeight += rowHeight[r];
		if (!pageEmpty && y + groupHeight > bottom)
			newPage();

		const PageBox& current = fPages.back();
		int32 pageIndex = (int32)fPages.size() - 1;
		float left = current.frame.left + fColumnX;
		std::vector<float> rowTop(rowHeight.size() + 1, 0);
		for (size_t r = 0; r < rowHeight.size(); r++)
			rowTop[r + 1] = rowTop[r] + rowHeight[r];

		for (int32 index = first; index < end; index++) {
			TableInfo& cellInfo = fTables[tableIndex];
			cellInfo.cellFirstBox[index] = (int32)fBoxes.size();
			cellInfo.cellFirstLine[index] = (int32)fLines.size();
			int32 owner = cellInfo.owner[index];
			if (owner != index) {
				// Covered by a spanning cell: its text is kept, not shown.
				Box covered = tableBox;
				covered.table = -1;
				covered.cell = index + 1;
				covered.cellBlock = 0;
				BFlow* flow = table->CellAt(index);
				int32 count = flow != NULL ? flow->CountBlocks() : 0;
				for (int32 b = 0; b < count; b++) {
					covered.cellBlock = b;
					covered.firstLine = (int32)fLines.size();
					fBoxes.push_back(covered);
				}
				cellInfo.cellBoxCount[index] = count;
				cellInfo.cellLineEnd[index] = (int32)fLines.size();
				continue;
			}
			int32 r = index / columns - r0;
			int32 c = index % columns;
			BRect frame(left + columnX[c], current.frame.top + y + rowTop[r],
				left + columnX[c + columnSpan[index]],
				current.frame.top + y + rowTop[r + rowSpan[index]]);
			cellInfo.cellFrames[index] = frame;
			cellInfo.cellPage[index] = pageIndex;

			const table_cell_format& cellFormat
				= table->CellFormat(index / columns, c);
			float room = frame.Height() - 2 * padding
				- contentHeight[index - first];
			float shift = cellFormat.vertical_alignment
				== B_CELL_ALIGN_MIDDLE ? room / 2
				: cellFormat.vertical_alignment == B_CELL_ALIGN_BOTTOM
					? room : 0;

			// The shading under the cell.
			int32 row = index / columns;
			rgb_color shading = noColor;
			if ((cellFormat.flags & B_CELL_SHADED) != 0)
				shading = cellFormat.shading;
			else if (row < format.header_rows)
				shading = format.header_color;
			else if ((format.flags & B_TABLE_BANDED) != 0
				&& (row - format.header_rows) % 2 == 1)
				shading = format.band_color;
			if (shading.alpha != 0) {
				Decoration decoration;
				decoration.page = pageIndex;
				decoration.kind = Decoration::kFill;
				decoration.rect = frame;
				decoration.color = shading;
				decoration.width = 0;
				decoration.box = -1;
				fDecorations.push_back(decoration);
			}

			std::vector<Box>& boxes = cellBoxes[index - first];
			for (size_t b = 0; b < boxes.size(); b++) {
				Box& box = boxes[b];
				box.firstLine = (int32)fLines.size();
				if (box.layout != NULL) {
					float lineY = frame.top + padding + shift
						+ cellTops[index - first][b];
					for (int32 l = 0; l < box.layout->CountLines(); l++) {
						const LayoutLine& line = box.layout->LineAt(l);
						LineRef ref;
						ref.box = (int32)fBoxes.size();
						ref.line = l;
						ref.page = pageIndex;
						ref.x = frame.left + padding;
						ref.right = frame.right - padding;
						ref.top = lineY;
						ref.bottom = lineY + line.height;
						fLines.push_back(ref);
						lineY += line.height;
					}
					document_location at = make_position(box.section,
						box.block, 0, box.flow);
					at.cell = box.cell;
					at.cell_block = box.cellBlock;
					_ParagraphChrome(document.ParagraphAt(at),
						(int32)fBoxes.size(), box.firstLine);
				}
				fBoxes.push_back(box);
			}
			cellInfo.cellBoxCount[index] = (int32)boxes.size();
			cellInfo.cellLineEnd[index] = (int32)fLines.size();
		}

		// The borders over the shading.
		for (int32 index = first; index < end; index++) {
			const TableInfo& cellInfo = fTables[tableIndex];
			if (cellInfo.owner[index] != index
				|| format.borders == B_TABLE_NO_BORDERS)
				continue;
			Decoration decoration;
			decoration.page = pageIndex;
			decoration.color = format.border_color;
			decoration.color.alpha = 255;
			decoration.width = std::max(0.25f, format.border_width);
			decoration.box = -1;
			BRect frame = cellInfo.cellFrames[index];
			if (format.borders == B_TABLE_ALL_BORDERS) {
				decoration.kind = Decoration::kFrame;
				decoration.rect = frame;
				fDecorations.push_back(decoration);
			} else if (index / columns + rowSpan[index] < rows) {
				decoration.kind = Decoration::kLine;
				decoration.rect.Set(frame.left, frame.bottom, frame.right,
					frame.bottom);
				fDecorations.push_back(decoration);
			}
		}

		y += groupHeight;
		pageEmpty = false;
		r0 = r1 + 1;
	}
	fTables[tableIndex].lineEnd = (int32)fLines.size();
	y += 6;
}


//! A text box: one cell of text in a frame of its own size, on a line of
//! its own. It is kept as a table of one cell, so the caret moves in it as
//! in a table.
void
DocumentLayout::_LayoutTextBox(const BDocument& document,
	const BDocumentKit::BShapeBlock* shape, Box& shapeBox, float column,
	float bottom, std::map<uint64_t, Box>& old, float& y, bool& pageEmpty,
	const std::function<void()>& newPage)
{
	using namespace BDocumentKit;

	const shape_format& format = shape->Format();
	float padding = 6 + format.line_width;
	float width = std::max(36.0f, std::min(format.width, column));
	TableInfo info;
	info.box = (int32)fBoxes.size();
	info.rows = 1;
	info.columns = 1;
	info.owner.assign(1, 0);
	info.cellFrames.assign(1, BRect());
	info.cellPage.assign(1, -1);
	info.cellFirstBox.assign(1, 0);
	info.cellBoxCount.assign(1, 0);
	info.cellFirstLine.assign(1, 0);
	info.cellLineEnd.assign(1, 0);
	shapeBox.table = (int32)fTables.size();
	int32 boxIndex = (int32)fBoxes.size();
	fBoxes.push_back(shapeBox);
	fTables.push_back(info);
	int32 tableIndex = shapeBox.table;
	fTables[tableIndex].firstLine = (int32)fLines.size();

	document_location where = make_position(shapeBox.section,
		shapeBox.block, 0);
	where.cell = 1;
	where.cell_block = 0;
	std::vector<Box> boxes;
	std::vector<float> tops;
	BFlow* flow = shape->Flow();
	float content = _LayoutParagraphs(document, where,
		flow != NULL ? flow->CountBlocks() : 0, width - 2 * padding, old,
		boxes, tops);
	float height = std::max(format.height, content + 2 * padding);
	if (!pageEmpty)
		y += 6;
	if (!pageEmpty && y + height > bottom)
		newPage();
	const PageBox& current = fPages.back();
	int32 pageIndex = (int32)fPages.size() - 1;
	float left = format.alignment == B_PARAGRAPH_ALIGN_RIGHT
		? column - width : format.alignment == B_PARAGRAPH_ALIGN_CENTER
			? (column - width) / 2 : 0;
	BRect frame(current.frame.left + fColumnX + left, current.frame.top + y,
		current.frame.left + fColumnX + left + width,
		current.frame.top + y + height);
	fBoxes[boxIndex].frame = frame;
	fBoxes[boxIndex].framePage = pageIndex;
	fBoxes[boxIndex].border = true;
	fTables[tableIndex].cellFrames[0] = frame;
	fTables[tableIndex].cellPage[0] = pageIndex;
	fTables[tableIndex].cellFirstBox[0] = (int32)fBoxes.size();
	fTables[tableIndex].cellFirstLine[0] = (int32)fLines.size();

	if (format.fill_color.alpha != 0) {
		Decoration decoration;
		decoration.page = pageIndex;
		decoration.kind = Decoration::kFill;
		decoration.rect = frame;
		decoration.color = format.fill_color;
		decoration.width = 0;
		decoration.box = -1;
		fDecorations.push_back(decoration);
	}
	for (size_t b = 0; b < boxes.size(); b++) {
		Box& box = boxes[b];
		box.firstLine = (int32)fLines.size();
		if (box.layout != NULL) {
			float lineY = frame.top + padding + tops[b];
			for (int32 l = 0; l < box.layout->CountLines(); l++) {
				const LayoutLine& line = box.layout->LineAt(l);
				LineRef ref;
				ref.box = (int32)fBoxes.size();
				ref.line = l;
				ref.page = pageIndex;
				ref.x = frame.left + padding;
				ref.right = frame.right - padding;
				ref.top = lineY;
				ref.bottom = lineY + line.height;
				fLines.push_back(ref);
				lineY += line.height;
			}
		}
		fBoxes.push_back(box);
	}
	fTables[tableIndex].cellBoxCount[0] = (int32)boxes.size();
	fTables[tableIndex].cellLineEnd[0] = (int32)fLines.size();
	if (format.line_color.alpha != 0 && format.line_width > 0) {
		Decoration decoration;
		decoration.page = pageIndex;
		decoration.kind = Decoration::kFrame;
		decoration.rect = frame;
		decoration.color = format.line_color;
		decoration.width = format.line_width;
		decoration.box = -1;
		fDecorations.push_back(decoration);
	}
	fTables[tableIndex].lineEnd = (int32)fLines.size();
	y += height + 6;
	pageEmpty = false;
}


void
DocumentLayout::_ParagraphChrome(const BDocumentKit::BParagraph* paragraph,
	int32 boxIndex, int32 firstLine)
{
	using namespace BDocumentKit;
	if (paragraph == NULL)
		return;
	const paragraph_attributes& a = paragraph->Attributes();
	if (a.shading.alpha == 0 && a.border == 0)
		return;

	int32 page = -1;
	float columnLeft = 0;
	BRect rect;
	bool open = false;
	auto flush = [&]() {
		if (!open)
			return;
		if (a.shading.alpha != 0) {
			Decoration fill;
			fill.page = page;
			fill.kind = Decoration::kFill;
			fill.rect = rect;
			fill.color = a.shading;
			fill.width = 0;
			fill.box = -1;
			fDecorations.push_back(fill);
		}
		float width = a.border_width > 0 ? a.border_width : 0.5f;
		rgb_color ink = a.border_color.alpha != 0
			? a.border_color : make_color(0, 0, 0, 255);
		struct Side {
			uint32	bit;
			bool	horizontal;
			bool	end;
		};
		static const Side kSides[] = {
			{ B_BORDER_TOP, true, false },
			{ B_BORDER_BOTTOM, true, true },
			{ B_BORDER_LEFT, false, false },
			{ B_BORDER_RIGHT, false, true }
		};
		for (size_t s = 0; s < sizeof(kSides) / sizeof(kSides[0]); s++) {
			if ((a.border & kSides[s].bit) == 0)
				continue;
			Decoration line;
			line.page = page;
			line.kind = Decoration::kLine;
			line.color = ink;
			line.width = width;
			line.box = -1;
			if (kSides[s].horizontal) {
				float y = kSides[s].end ? rect.bottom : rect.top;
				line.rect.Set(rect.left, y, rect.right, y);
			} else {
				float x = kSides[s].end ? rect.right : rect.left;
				line.rect.Set(x, rect.top, x, rect.bottom);
			}
			fDecorations.push_back(line);
		}
		open = false;
	};
	// Review 5.5: the lines of a paragraph follow each other from its
	// first one.
	bool seen = false;
	for (int32 i = std::max<int32>(0, firstLine); i < (int32)fLines.size();
			i++) {
		const LineRef& ref = fLines[i];
		if (ref.box != boxIndex) {
			if (seen)
				break;
			continue;
		}
		seen = true;
		// Review 4.10: a box of its own on each page and in each column.
		if (!open || ref.page != page || ref.x != columnLeft) {
			flush();
			page = ref.page;
			columnLeft = ref.x;
			rect.Set(ref.x, ref.top, ref.right, ref.bottom);
			open = true;
		} else {
			rect.left = std::min(rect.left, ref.x);
			rect.right = std::max(rect.right, ref.right);
			rect.top = std::min(rect.top, ref.top);
			rect.bottom = std::max(rect.bottom, ref.bottom);
		}
	}
	flush();
}


void
DocumentLayout::_LayoutFlows(const BDocument& document,
	std::map<uint64_t, Box>& old)
{
	using namespace BDocumentKit;

	fFlowFirstBox.clear();
	static const uint32 kFlags[] = { B_PAGE_HEADER, B_PAGE_FOOTER };
	auto flowForPage = [](const page_setup& setup, bool firstPage, bool even,
			bool header) -> int32 {
		if (header) {
			if ((setup.flags & B_PAGE_TITLE) != 0 && firstPage)
				return B_HEADER_FIRST_FLOW;
			if ((setup.flags & B_PAGE_EVEN) != 0 && even)
				return B_HEADER_EVEN_FLOW;
			return B_HEADER_FLOW;
		}
		if ((setup.flags & B_PAGE_TITLE) != 0 && firstPage)
			return B_FOOTER_FIRST_FLOW;
		if ((setup.flags & B_PAGE_EVEN) != 0 && even)
			return B_FOOTER_EVEN_FLOW;
		return B_FOOTER_FLOW;
	};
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

		bool firstPage = p == 0 || fPages[p - 1].section != page.section;
		bool evenPage = (page.number % 2) == 0;
		for (int32 f = 0; f < 2; f++) {
			int32 flowId = flowForPage(setup, firstPage, evenPage, f == 0);
			// Review 4.6: a header that is off is off on every page; the
			// first and even page ones only take its place.
			bool enabled = (setup.flags & kFlags[f]) != 0;
			BFlow* flow = document.FlowAt(page.section, flowId);
			if (!enabled || flow == NULL)
				continue;
			int32 firstBox = (int32)fBoxes.size();
			int32 firstLine = (int32)fLines.size();
			fFlowFirstBox[p * 8 + flowId] = firstBox;
			float y = 0;
			for (int32 b = 0; b < flow->CountBlocks(); b++) {
				Box box;
				box.section = page.section;
				box.block = b;
				box.flow = flowId;
				box.page = p;
				box.labelX = 0;
				box.hash = 0;
				box.firstLine = (int32)fLines.size();
				box.table = -1;
				box.cell = 0;
				box.cellBlock = 0;
				box.framePage = -1;
				if (flow->BlockAt(b)->Kind() != B_PARAGRAPH_BLOCK) {
					fBoxes.push_back(box);
					continue;
				}
				std::vector<character_attributes> attributes;
				ParagraphInput input;
				uint64_t hash = _Input(document,
					make_position(page.section, b, 0, flowId), column,
					page.number, pageCount, input, attributes, box.label,
					box.labelX, box.fields);
				std::shared_ptr<ParagraphLayout> layout;
				std::map<uint64_t, Box>::iterator found = old.find(hash);
				if (found != old.end() && same_paragraph(found->second.layout,
						found->second.label, input, box.label))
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
				box.paragraphChange = fParagraphChange;
				box.hash = hash;

				const paragraph_attributes& paragraphAttributes
					= static_cast<BParagraph*>(flow->BlockAt(b))
						->Attributes();
				BBlock* previous = b > 0 ? flow->BlockAt(b - 1) : NULL;
				BBlock* next = b + 1 < flow->CountBlocks()
					? flow->BlockAt(b + 1) : NULL;
				BBlock* current = flow->BlockAt(b);
				if (b > 0 && !same_contextual(previous, current))
					y += paragraphAttributes.space_before;
				for (int32 l = 0; l < layout->CountLines(); l++) {
					const LayoutLine& line = layout->LineAt(l);
					LineRef ref;
					ref.box = (int32)fBoxes.size();
					ref.line = l;
					ref.page = p;
					ref.x = page.frame.left + setup.left_margin;
					ref.right = ref.x + column;
					ref.top = y;
					ref.bottom = y + line.height;
					fLines.push_back(ref);
					y += line.height;
				}
				if (!same_contextual(current, next))
					y += paragraphAttributes.space_after;
				fBoxes.push_back(box);
			}

			// The header starts half an inch from the top of the page, the
			// footer ends half an inch from the bottom; closer when the
			// margin is smaller than an inch.
			bool isHeader = flowId == B_HEADER_FLOW
				|| flowId == B_HEADER_FIRST_FLOW
				|| flowId == B_HEADER_EVEN_FLOW;
			float top = isHeader
				? std::min(36.0f, setup.top_margin / 2)
				: setup.height - std::min(36.0f, setup.bottom_margin / 2) - y;
			for (int32 i = firstLine; i < (int32)fLines.size(); i++) {
				fLines[i].top += page.frame.top + top;
				fLines[i].bottom += page.frame.top + top;
			}
			for (int32 i = firstBox; i < (int32)fBoxes.size(); i++) {
				fBoxes[i].groupFirst = firstLine;
				fBoxes[i].groupEnd = (int32)fLines.size();
				BParagraph* paragraph = document.ParagraphAt(make_position(
					fBoxes[i].section, fBoxes[i].block, 0, fBoxes[i].flow));
				_ParagraphChrome(paragraph, i, fBoxes[i].firstLine);
			}
		}

		// The footnotes at the foot of the page, under a short rule.
		if (!page.footnotes.empty()) {
			float textWidth = std::max(36.0f,
				setup.width - setup.left_margin - setup.right_margin);
			float y = page.frame.top + page.noteTop;
			Decoration rule;
			rule.page = p;
			rule.kind = Decoration::kLine;
			rule.rect.Set(page.frame.left + setup.left_margin,
				y - kNoteGap / 2, page.frame.left + setup.left_margin
					+ textWidth / 3, y - kNoteGap / 2);
			rule.color = make_color(150, 150, 150, 255);
			rule.width = 0.5f;
			rule.box = -1;
			fDecorations.push_back(rule);
			for (size_t n = 0; n < page.footnotes.size(); n++) {
				int32 id = page.footnotes[n];
				const NoteLayout& note = _NoteLayout(document, id, textWidth,
					old);
				fNoteFirstBox[id] = (int32)fBoxes.size();
				int32 firstBox = (int32)fBoxes.size();
				int32 firstLine = (int32)fLines.size();
				for (size_t b = 0; b < note.boxes.size(); b++) {
					Box box = note.boxes[b];
					box.page = p;
					box.firstLine = (int32)fLines.size();
					if (box.layout != NULL) {
						float lineY = y + note.tops[b];
						for (int32 l = 0; l < box.layout->CountLines(); l++) {
							const LayoutLine& line = box.layout->LineAt(l);
							LineRef ref;
							ref.box = (int32)fBoxes.size();
							ref.line = l;
							ref.page = p;
							ref.x = page.frame.left + setup.left_margin;
							ref.right = ref.x + textWidth;
							ref.top = lineY;
							ref.bottom = lineY + line.height;
							fLines.push_back(ref);
							lineY += line.height;
						}
					}
					fBoxes.push_back(box);
				}
				for (int32 i = firstBox; i < (int32)fBoxes.size(); i++) {
					fBoxes[i].groupFirst = firstLine;
					fBoxes[i].groupEnd = (int32)fLines.size();
				}
				y += note.height + kNoteSpacing;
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
	if (position.flow == BDocumentKit::B_NOTE_FLOW) {
		std::map<int32, int32>::const_iterator found
			= fNoteFirstBox.find(position.note);
		if (found == fNoteFirstBox.end() || position.cell != 0)
			return -1;
		int32 index = found->second + position.block;
		if (position.block < 0 || index >= (int32)fBoxes.size()
			|| fBoxes[index].flow != BDocumentKit::B_NOTE_FLOW
			|| fBoxes[index].note != position.note)
			return -1;
		return index;
	}
	if (position.section < 0
		|| position.section >= (int32)fSectionFirstBox.size())
		return -1;
	if (position.flow != BDocumentKit::B_BODY_FLOW) {
		// The copy on the page the caret went to, else the first one.
		std::map<int32, int32>::const_iterator found
			= fFlowFirstBox.find(fEditPage * 8 + position.flow);
		if (found == fFlowFirstBox.end()) {
			for (found = fFlowFirstBox.begin();
					found != fFlowFirstBox.end(); found++) {
				if (found->first % 8 == position.flow)
					break;
			}
			if (found == fFlowFirstBox.end())
				return -1;
			fEditPage = found->first / 8;
		}
		int32 index = found->second + position.block;
		if (position.block < 0 || index >= (int32)fBoxes.size()
			|| fBoxes[index].flow != position.flow
			|| fBoxes[index].page != fBoxes[found->second].page)
			return -1;
		return index;
	}
	const std::vector<int32>& blocks = fBlockBox[position.section];
	if (position.block < 0 || position.block >= (int32)blocks.size())
		return -1;
	int32 index = blocks[position.block];
	if (position.cell == 0)
		return index;
	// In a table cell.
	if (fBoxes[index].table < 0)
		return -1;
	const TableInfo& table = fTables[fBoxes[index].table];
	int32 cell = position.cell - 1;
	if (cell < 0 || cell >= (int32)table.cellFirstBox.size()
		|| position.cell_block < 0
		|| position.cell_block >= table.cellBoxCount[cell])
		return -1;
	return table.cellFirstBox[cell] + position.cell_block;
}


int32
DocumentLayout::_CellLine(int32 tableIndex, int32 row, float x,
	bool last) const
{
	const TableInfo& table = fTables[tableIndex];
	if (row < 0 || row >= table.rows)
		return -1;
	int32 best = -1;
	float bestDistance = 0;
	for (int32 c = 0; c < table.columns; c++) {
		int32 cell = table.owner[row * table.columns + c];
		if (cell < 0 || table.cellLineEnd[cell] <= table.cellFirstLine[cell])
			continue;
		const BRect& frame = table.cellFrames[cell];
		float distance = x < frame.left ? frame.left - x
			: x > frame.right ? x - frame.right : 0;
		if (best < 0 || distance < bestDistance) {
			best = cell;
			bestDistance = distance;
		}
	}
	if (best < 0)
		return -1;
	return last ? table.cellLineEnd[best] - 1 : table.cellFirstLine[best];
}


document_location
DocumentLayout::NextCell(const document_location& position,
	bool backward) const
{
	if (position.cell == 0)
		return position;
	document_location where = position;
	where.cell = 0;
	int32 index = _BoxIndex(where);
	if (index < 0 || fBoxes[index].table < 0)
		return position;
	const TableInfo& table = fTables[fBoxes[index].table];
	int32 count = table.rows * table.columns;
	int32 step = backward ? -1 : 1;
	for (int32 cell = position.cell - 1 + step; cell >= 0 && cell < count;
			cell += step) {
		if (table.owner[cell] != cell
			|| table.cellLineEnd[cell] <= table.cellFirstLine[cell])
			continue;
		return _Position(fLines[table.cellFirstLine[cell]].box, 0);
	}
	return position;
}


bool
DocumentLayout::ImageAt(BPoint point, document_location* position) const
{
	// Review 4.11: the picture on top takes the click: those in front of
	// the text first, then the others, then those behind it; of each, the
	// one drawn last first.
	for (int32 pass = 0; pass < 3; pass++) {
		for (int32 i = (int32)fBoxes.size() - 1; i >= 0; i--) {
			const Box& box = fBoxes[i];
			if (box.framePage < 0 || box.cell != 0 || !box.frame.Contains(point))
				continue;
			int32 layer = box.imageWrap == BDocumentKit::B_IMAGE_WRAP_IN_FRONT ? 0
				: box.imageWrap == BDocumentKit::B_IMAGE_WRAP_BEHIND ? 2 : 1;
			if (layer != pass)
				continue;
			// The text of a text box takes the click; its edge chooses it.
			if (box.border && box.frame.InsetByCopy(5, 5).Contains(point))
				continue;
			// A picture behind the text: the text over it takes the click.
			if (box.imageWrap == BDocumentKit::B_IMAGE_WRAP_BEHIND) {
				bool text = false;
				for (size_t l = 0; l < fLines.size() && !text; l++) {
					const LineRef& line = fLines[l];
					text = point.x >= line.x && point.x <= line.right
						&& point.y >= line.top && point.y <= line.bottom;
				}
				if (text)
					continue;
			}
			*position = make_position(box.section, box.block, 0);
			return true;
		}
	}
	return false;
}


bool
DocumentLayout::ImagePlace(const document_location& position, BRect* page,
	BRect* frame, BPoint* anchor, page_setup* setup) const
{
	document_location where = position;
	where.cell = 0;
	int32 index = _BoxIndex(where);
	if (index < 0 || fBoxes[index].framePage < 0
		|| fBoxes[index].framePage >= (int32)fPages.size())
		return false;
	const Box& box = fBoxes[index];
	const PageBox& pageBox = fPages[box.framePage];
	*page = pageBox.frame;
	*frame = box.frame;
	*anchor = box.anchor;
	*setup = pageBox.setup;
	return true;
}


BRect
DocumentLayout::BlockFrame(const document_location& position) const
{
	document_location where = position;
	where.cell = 0;
	int32 index = _BoxIndex(where);
	if (index < 0)
		return BRect();
	const Box& box = fBoxes[index];
	if (box.framePage >= 0)
		return box.frame;
	if (box.table < 0)
		return BRect();
	const TableInfo& table = fTables[box.table];
	BRect frame;
	for (size_t i = 0; i < table.cellFrames.size(); i++) {
		if (table.cellFrames[i].IsValid())
			frame = frame.IsValid() ? frame | table.cellFrames[i]
				: table.cellFrames[i];
	}
	return frame;
}


void
DocumentLayout::GetCells(const document_location& position, int32 firstRow,
	int32 firstColumn, int32 lastRow, int32 lastColumn,
	std::vector<BRect>& rects) const
{
	rects.clear();
	document_location where = position;
	where.cell = 0;
	int32 index = _BoxIndex(where);
	if (index < 0 || fBoxes[index].table < 0)
		return;
	const TableInfo& table = fTables[fBoxes[index].table];
	for (int32 r = std::max<int32>(0, firstRow);
			r <= std::min(lastRow, table.rows - 1); r++) {
		for (int32 c = std::max<int32>(0, firstColumn);
				c <= std::min(lastColumn, table.columns - 1); c++) {
			int32 cell = r * table.columns + c;
			if (table.owner[cell] == cell && table.cellFrames[cell].IsValid())
				rects.push_back(table.cellFrames[cell]);
		}
	}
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
		&& fBoxes[box].page == fBoxes[other].page
		&& fBoxes[box].note == fBoxes[other].note;
}


int32
DocumentLayout::_LineIndex(int32 box, int32 line) const
{
	return fBoxes[box].firstLine + line;
}


document_location
DocumentLayout::_Position(int32 box, int32 offset) const
{
	document_location position = make_position(fBoxes[box].section,
		fBoxes[box].block, _DocumentOffset(box, offset), fBoxes[box].flow);
	position.cell = fBoxes[box].cell;
	position.cell_block = fBoxes[box].cellBlock;
	position.note = fBoxes[box].note;
	return position;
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


bool
DocumentLayout::CaretOrigin(const document_location& position,
	BPoint* origin) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return false;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	int32 line = layout.LineFor(offset);
	const LayoutLine& laidLine = layout.LineAt(line);
	const LineRef& ref = fLines[_LineIndex(box, line)];
	*origin = BPoint(ref.x + layout.CaretX(offset),
		ref.top + laidLine.baseline - laidLine.top);
	return true;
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
	bool firstPage = page == 0 || fPages[page - 1].section != box.section;
	bool evenPage = (box.number % 2) == 0;
	if (local < box.setup.top_margin) {
		int32 candidate = BDocumentKit::B_HEADER_FLOW;
		uint32 flag = BDocumentKit::B_PAGE_HEADER;
		if ((box.setup.flags & BDocumentKit::B_PAGE_TITLE) != 0 && firstPage) {
			candidate = BDocumentKit::B_HEADER_FIRST_FLOW;
			flag = BDocumentKit::B_PAGE_TITLE;
		} else if ((box.setup.flags & BDocumentKit::B_PAGE_EVEN) != 0
			&& evenPage) {
			candidate = BDocumentKit::B_HEADER_EVEN_FLOW;
			flag = BDocumentKit::B_PAGE_EVEN;
		}
		// Review 4.6: as _LayoutFlows().
		if ((box.setup.flags & flag) != 0
			&& (box.setup.flags & BDocumentKit::B_PAGE_HEADER) != 0)
			flow = candidate;
	} else if (local > box.setup.height - box.setup.bottom_margin) {
		int32 candidate = BDocumentKit::B_FOOTER_FLOW;
		uint32 flag = BDocumentKit::B_PAGE_FOOTER;
		if ((box.setup.flags & BDocumentKit::B_PAGE_TITLE) != 0 && firstPage) {
			candidate = BDocumentKit::B_FOOTER_FIRST_FLOW;
			flag = BDocumentKit::B_PAGE_TITLE;
		} else if ((box.setup.flags & BDocumentKit::B_PAGE_EVEN) != 0
			&& evenPage) {
			candidate = BDocumentKit::B_FOOTER_EVEN_FLOW;
			flag = BDocumentKit::B_PAGE_EVEN;
		}
		if ((box.setup.flags & flag) != 0
			&& (box.setup.flags & BDocumentKit::B_PAGE_FOOTER) != 0)
			flow = candidate;
	}
	else if (!box.footnotes.empty() && local >= box.noteTop - kNoteGap / 2)
		flow = BDocumentKit::B_NOTE_FLOW;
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
	// The nearest line, first by height, then across: the cells of a table
	// row share their height.
	int32 index = box.firstLine;
	float bestY = 0;
	float bestX = 0;
	for (int32 i = box.firstLine; i < box.firstLine + box.lineCount; i++) {
		const LineRef& ref = fLines[i];
		float distanceY = point.y < ref.top ? ref.top - point.y
			: point.y >= ref.bottom ? point.y - ref.bottom + 0.01f : 0;
		float distanceX = point.x < ref.x ? ref.x - point.x
			: point.x > ref.right ? point.x - ref.right : 0;
		if (i == box.firstLine || distanceY < bestY
			|| (distanceY == bestY && distanceX < bestX)) {
			index = i;
			bestY = distanceY;
			bestX = distanceX;
		}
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
	if (fBoxes[box].cell != 0) {
		// In a cell: its lines, then the cell above, then the line before
		// the table.
		int32 table = fBoxes[_BoxIndex(make_position(position.section,
			position.block, 0))].table;
		const TableInfo& info = fTables[table];
		int32 cell = position.cell - 1;
		if (index > info.cellFirstLine[cell])
			return _AtLine(index - 1, x);
		int32 row = cell / info.columns;
		int32 line = _CellLine(table, row - 1, x, true);
		while (line < 0 && --row >= 0)
			line = _CellLine(table, row - 1, x, true);
		if (line >= 0)
			return _AtLine(line, x);
		if (info.firstLine > fBoxes[box].groupFirst)
			return _AtLine(info.firstLine - 1, x);
		return _Position(box, 0);
	}
	if (index == fBoxes[box].groupFirst)
		return _Position(box, 0);
	int32 target = index - 1;
	int32 targetBox = fLines[target].box;
	if (fBoxes[targetBox].cell != 0) {
		// Up into a table: its last row, the cell under x.
		int32 table = fBoxes[_BoxIndex(make_position(fBoxes[targetBox]
			.section, fBoxes[targetBox].block, 0))].table;
		for (int32 row = fTables[table].rows - 1; row >= 0; row--) {
			int32 line = _CellLine(table, row, x, true);
			if (line >= 0)
				return _AtLine(line, x);
		}
	}
	return _AtLine(target, x);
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
	int32 end = (int32)fBoxes[box].layout->Input().text.size();
	if (fBoxes[box].cell != 0) {
		// In a cell: its lines, then the cell below, then the line after
		// the table.
		int32 table = fBoxes[_BoxIndex(make_position(position.section,
			position.block, 0))].table;
		const TableInfo& info = fTables[table];
		int32 cell = position.cell - 1;
		if (index + 1 < info.cellLineEnd[cell])
			return _AtLine(index + 1, x);
		int32 row = cell / info.columns;
		// Below the rows the cell spans.
		int32 column = cell % info.columns;
		while (row + 1 < info.rows
			&& info.owner[(row + 1) * info.columns + column] == cell)
			row++;
		for (row++; row < info.rows; row++) {
			int32 line = _CellLine(table, row, x, false);
			if (line >= 0)
				return _AtLine(line, x);
		}
		if (info.lineEnd < fBoxes[box].groupEnd)
			return _AtLine(info.lineEnd, x);
		return _Position(box, end);
	}
	if (index + 1 >= fBoxes[box].groupEnd)
		return _Position(box, end);
	int32 target = index + 1;
	int32 targetBox = fLines[target].box;
	if (fBoxes[targetBox].cell != 0) {
		// Down into a table: its first row, the cell under x.
		int32 table = fBoxes[_BoxIndex(make_position(fBoxes[targetBox]
			.section, fBoxes[targetBox].block, 0))].table;
		for (int32 row = 0; row < fTables[table].rows; row++) {
			int32 line = _CellLine(table, row, x, false);
			if (line >= 0)
				return _AtLine(line, x);
		}
	}
	return _AtLine(target, x);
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
	DrawWatermark(view, index);
}


//! The document's watermark, behind the text: stretched to its box, or to
//! half the page's diagonal (half its width when level), centred.
void
DocumentLayout::DrawWatermark(BView* view, int32 index, BPoint offset) const
{
	using namespace BDocumentKit;

	if (fWatermark.empty())
		return;
	BRect page = fPages[index].frame.OffsetByCopy(-offset.x, -offset.y);

	bool diagonal = (fWatermarkFormat.flags & B_WATERMARK_DIAGONAL) != 0;
	float across = diagonal ? sqrtf(page.Width() * page.Width()
		+ page.Height() * page.Height()) : page.Width();
	float width = fWatermarkFormat.width > 0 ? fWatermarkFormat.width
		: std::max(36.0f, across * 0.5f);
	BFont font;
	if (fWatermarkFormat.family[0] == '\0'
		|| font.SetFamilyAndStyle(fWatermarkFormat.family, NULL) != B_OK)
		font.SetFamilyAndStyle("Noto Sans", "Regular");
	font.SetSize(100);
	float measured = font.StringWidth(fWatermark.c_str());
	if (measured <= 0)
		return;
	float size = std::min(400.0f, 100 * width / measured);
	if (fWatermarkFormat.height > 0)
		size = std::min(size, fWatermarkFormat.height);
	font.SetSize(size);
	font.SetRotation(diagonal ? 45 : 0);
	measured = font.StringWidth(fWatermark.c_str());
	font_height height;
	font.GetHeight(&height);
	float angle = diagonal ? (float)M_PI / 4 : 0;
	float dx = cosf(angle);
	float dy = -sinf(angle);
	// From the middle back half the text, then down half its cap height,
	// across the line.
	float drop = (height.ascent * 0.7f) / 2;
	BPoint center((page.left + page.right) / 2, (page.top + page.bottom) / 2);
	BPoint start(center.x - dx * measured / 2 - dy * drop,
		center.y - dy * measured / 2 + dx * drop);

	view->PushState();
	// Only the white paper is under it, so a see-through color is mixed with
	// white here. PDF Writer would draw it solid: a PDF 1.3, its default,
	// has no transparency.
	rgb_color color = fWatermarkFormat.color;
	if (color.alpha != 0) {
		int32 white = 255 * (255 - color.alpha);
		color.red = (color.red * color.alpha + white + 127) / 255;
		color.green = (color.green * color.alpha + white + 127) / 255;
		color.blue = (color.blue * color.alpha + white + 127) / 255;
	}
	color.alpha = 255;
	view->SetDrawingMode(B_OP_OVER);
	view->SetHighColor(color);
	view->SetFont(&font);
	view->DrawString(fWatermark.c_str(), start);
	view->PopState();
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
	static BLocker sFontLock("writan text fonts");
	BAutolock guard(sFontLock);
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
DocumentLayout::_DrawHighlight(BView* view, const LayoutLine& line,
	const std::vector<character_attributes>& runAttributes, float x,
	float baseline) const
{
	for (size_t r = 0; r < line.runs.size(); r++) {
		const GlyphRun& run = line.runs[r];
		const character_attributes& look
			= runAttributes[run.runIndex];
		if (look.highlight.alpha == 0)
			continue;
		rgb_color highlight = look.highlight;
		highlight.alpha = 255;
		view->SetHighColor(highlight);
		view->FillRect(BRect(x + run.left, baseline - line.ascent,
			x + run.right, baseline + line.descent));
	}
}


void
DocumentLayout::_DrawRun(BView* view, const GlyphRun& run,
	const character_attributes& look, const std::string& text, float x,
	float lineBaseline) const
{
	rgb_color color = look.color;
	color.alpha = 255;
	// A link in the link colour, underlined; a note number raised.
	if (look.link != 0)
		color = kLinkColor;
	view->SetHighColor(color);
	float baseline = look.field == BDocumentKit::B_FIELD_NOTE
		? lineBaseline - look.size * 0.55f : lineBaseline;
	uint16 face = look.face
		| (look.link != 0 ? B_UNDERSCORE_FACE : 0);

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
	if ((face & (B_UNDERSCORE_FACE | B_STRIKEOUT_FACE)) == 0)
		return;
	hb_position_t position = 0;
	hb_position_t size = 0;
	if ((face & B_UNDERSCORE_FACE) != 0) {
		hb_ot_metrics_get_position_with_fallback(run.font,
			HB_OT_METRICS_TAG_UNDERLINE_OFFSET, &position);
		hb_ot_metrics_get_position_with_fallback(run.font,
			HB_OT_METRICS_TAG_UNDERLINE_SIZE, &size);
		float thickness = std::max(0.5f, size / 64.0f);
		float y = baseline - position / 64.0f;
		view->FillRect(BRect(x + run.left, y, x + run.right,
			y + thickness));
	}
	if ((face & B_STRIKEOUT_FACE) != 0) {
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


void
DocumentLayout::_DrawShaped(BView* view, const GlyphRun& run, float x,
	float baseline) const
{
	for (size_t i = 0; i < run.glyphs.size(); i++) {
		std::shared_ptr<BShape> shape = glyph_outline(run.font, run.face,
			run.size, run.faceBits, run.glyphs[i]);
		if (shape->Bounds().Width() <= 0)
			continue;
		// app_server draws a shape from the pen location, and scales it
		// by the scale of the current state only: no PushState() here, so
		// the page scale applies.
		view->MovePenTo(x + run.x[i], baseline - run.y[i]);
		view->FillShape(shape.get());
	}
}


/*static*/ void
DocumentLayout::_DrawShape(BView* view, const Decoration& decoration,
	BRect rect)
{
	using namespace BDocumentKit;

	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	float pen = std::max(0.0f, decoration.width);
	bool stroke = decoration.color.alpha != 0 && pen > 0;
	BRect inner = rect.InsetByCopy(pen / 2, pen / 2);
	bool flip = (decoration.flags & B_SHAPE_FLIP_LINE) != 0;
	BPoint start = flip ? rect.LeftBottom() : rect.LeftTop();
	BPoint end = flip ? rect.RightTop() : rect.RightBottom();
	view->SetPenSize(std::max(1.0f, pen));
	view->SetLineMode(B_ROUND_CAP, B_ROUND_JOIN);
	switch (decoration.shape) {
		case B_SHAPE_RECTANGLE:
			if (decoration.fill.alpha != 0) {
				view->SetHighColor(decoration.fill);
				view->FillRect(inner);
			}
			if (stroke) {
				view->SetHighColor(decoration.color);
				view->StrokeRect(inner);
			}
			break;
		case B_SHAPE_ELLIPSE:
			if (decoration.fill.alpha != 0) {
				view->SetHighColor(decoration.fill);
				view->FillEllipse(inner);
			}
			if (stroke) {
				view->SetHighColor(decoration.color);
				view->StrokeEllipse(inner);
			}
			break;
		case B_SHAPE_LINE:
		case B_SHAPE_ARROW:
		{
			if (!stroke)
				break;
			view->SetHighColor(decoration.color);
			float length = sqrtf((end.x - start.x) * (end.x - start.x)
				+ (end.y - start.y) * (end.y - start.y));
			if (decoration.shape == B_SHAPE_ARROW && length > 1) {
				// A head three pens wide and long, at least 8 points.
				float head = std::min(length, std::max(8.0f, pen * 4));
				float dx = (end.x - start.x) / length;
				float dy = (end.y - start.y) / length;
				BPoint base(end.x - dx * head, end.y - dy * head);
				BPoint points[3] = {
					end,
					BPoint(base.x - dy * head / 2, base.y + dx * head / 2),
					BPoint(base.x + dy * head / 2, base.y - dx * head / 2)
				};
				view->StrokeLine(start, base);
				view->FillPolygon(points, 3);
			} else
				view->StrokeLine(start, end);
			break;
		}
	}
	view->PopState();
}


void
DocumentLayout::DrawText(BView* view, int32 index, BPoint offset) const
{
	const PageBox& page = fPages[index];
	static const std::vector<int32> kNone;
	const std::vector<int32>& decorations
		= index >= 0 && index < (int32)fPageDecorations.size()
			? fPageDecorations[index] : kNone;

	// Cell shading, then images and captions, then borders.
	for (int32 pass = 0; pass < 3; pass++) {
		for (size_t d = 0; d < decorations.size(); d++) {
			const Decoration& decoration = fDecorations[decorations[d]];
			if (decoration.front)
				continue;
			int32 kind = decoration.kind;
			if ((pass == 0) != (kind == Decoration::kFill)
				|| (pass == 1) != (kind == Decoration::kImage
					|| kind == Decoration::kCaption
					|| kind == Decoration::kEntry
					|| kind == Decoration::kShape
					|| kind == Decoration::kChart))
				continue;
			BRect rect = decoration.rect.OffsetByCopy(-offset.x, -offset.y);
			view->SetDrawingMode(B_OP_COPY);
			view->SetHighColor(decoration.color);
			switch (kind) {
				case Decoration::kFill:
					view->FillRect(rect);
					break;
				case Decoration::kFrame:
					view->SetPenSize(decoration.width);
					view->StrokeRect(rect);
					view->SetPenSize(1);
					break;
				case Decoration::kLine:
					view->SetPenSize(decoration.width);
					view->StrokeLine(rect.LeftTop(), rect.RightBottom());
					view->SetPenSize(1);
					break;
				case Decoration::kImage:
					_DrawImage(view, decoration, rect);
					break;
				case Decoration::kShape:
					_DrawShape(view, decoration, rect);
					break;
				case Decoration::kChart:
					if (decoration.chart != NULL)
						draw_chart(view, rect, *decoration.chart);
					break;
				case Decoration::kCaption:
				{
					BFont font(be_plain_font);
					font.SetFace(B_ITALIC_FACE);
					font.SetSize(9);
					view->SetFont(&font, B_FONT_ALL);
					view->SetHighColor(90, 96, 106);
					view->SetDrawingMode(B_OP_OVER);
					float width = font.StringWidth(decoration.text.c_str());
					const BRect& image = fBoxes[decoration.box].frame;
					float center = (image.left + image.right) / 2 - offset.x;
					float x = std::max(rect.left, std::min(center - width / 2,
						rect.right - width));
					font_height height;
					font.GetHeight(&height);
					view->DrawString(decoration.text.c_str(),
						BPoint(x, rect.top + height.ascent + 2));
					view->SetDrawingMode(B_OP_COPY);
					break;
				}
				case Decoration::kEntry:
				{
					BFont font;
					if (font.SetFamilyAndFace(decoration.family.c_str(),
							decoration.face != 0 ? decoration.face
								: B_REGULAR_FACE) != B_OK)
						font = *be_plain_font;
					font.SetSize(decoration.size);
					view->SetFont(&font, B_FONT_ALL);
					view->SetDrawingMode(B_OP_OVER);
					font_height height;
					font.GetHeight(&height);
					float baseline = rect.top + (rect.Height() - height.ascent
						- height.descent) / 2 + height.ascent;
					float numberWidth = decoration.number.empty() ? 0
						: font.StringWidth(decoration.number.c_str());
					BString text(decoration.text.c_str());
					font.TruncateString(&text, B_TRUNCATE_END,
						std::max(12.0f, rect.Width() - numberWidth - 16));
					view->DrawString(text.String(),
						BPoint(rect.left, baseline));
					if (numberWidth > 0) {
						float right = rect.right - numberWidth;
						view->DrawString(decoration.number.c_str(),
							BPoint(right, baseline));
						float textEnd = rect.left
							+ font.StringWidth(text.String());
						float dot = font.StringWidth(" .");
						int32 count = dot > 0
							? (int32)((right - 4 - textEnd - 4) / dot) : 0;
						if (decoration.leader && count > 0) {
							// Each dot at its own place, counted back from
							// the number: one string of dots is laid out with
							// the advances of the zoomed font, which add up
							// past the number (#4837).
							float period = font.StringWidth(".");
							for (int32 d = 0; d < count; d++) {
								view->DrawString(".", BPoint(right - 4
									- d * dot - period, baseline));
							}
						}
					}
					view->SetDrawingMode(B_OP_COPY);
					break;
				}
			}
		}
	}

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
			// Review 4.7: right to left, labelX is the label's end.
			float labelX = box.labelX;
			if (box.layout->Input().rightToLeft)
				labelX -= font.StringWidth(box.label.c_str());
			view->DrawString(box.label.c_str(), BPoint(x + labelX, baseline));
		}

		// A tracked change on the line: a bar in the margin to its left.
		bool changed = box.paragraphChange != 0
			&& ref.line == box.layout->CountLines() - 1;
		for (size_t r = 0; r < line.runs.size() && !changed; r++)
			changed = box.runAttributes[line.runs[r].runIndex].change != 0;
		if (changed) {
			view->SetHighColor(kChangeBarColor);
			view->FillRect(BRect(x - kChangeBarGap, ref.top - offset.y,
				x - kChangeBarGap + 1.5f, ref.bottom - offset.y));
		}

		_DrawHighlight(view, line, box.runAttributes, x, baseline);

		float lineBaseline = baseline;
		for (size_t r = 0; r < line.runs.size(); r++) {
			const GlyphRun& run = line.runs[r];
			const character_attributes& look
				= box.runAttributes[run.runIndex];
			if (box.layout->Input().runs[run.runIndex].object) {
				// An equation (round 8).
				std::map<EquationKey,
						std::shared_ptr<EquationEntry> >::const_iterator found
					= fEquations.find(_EquationKey(look.field_target, look));
				if (look.field == BDocumentKit::B_FIELD_EQUATION
					&& found != fEquations.end() && found->second != NULL)
					DrawEquation(view, found->second->layout, x + run.left,
						lineBaseline);
				continue;
			}

			_DrawRun(view, run, look, text, x, lineBaseline);
		}

		// A word broken at the end of the line: the hyphen, in the look of
		// the last character.
		if (line.hyphen && !line.runs.empty()) {
			const GlyphRun& last = line.runs.back();
			const character_attributes& look
				= box.runAttributes[last.runIndex];
			rgb_color color = look.color;
			color.alpha = 255;
			view->SetHighColor(look.link != 0 ? kLinkColor : color);
			BFont font;
			if (last.simple && _TextFont(last, &font)) {
				view->SetFont(&font, B_FONT_ALL);
				view->SetDrawingMode(B_OP_OVER);
				view->DrawString("-", BPoint(x + line.hyphenX, lineBaseline));
				view->SetDrawingMode(B_OP_COPY);
			} else {
				GlyphRun hyphen = last;
				hyphen.glyphs.assign(1, line.hyphenGlyph);
				hyphen.clusters.assign(1, last.end);
				hyphen.x.assign(1, line.hyphenX);
				hyphen.y.assign(1, 0.0f);
				hyphen.advances.assign(1, 0.0f);
				_DrawShaped(view, hyphen, x, lineBaseline);
			}
		}
	}

	// Pictures in front of the text (round 7).
	for (size_t d = 0; d < decorations.size(); d++) {
		const Decoration& decoration = fDecorations[decorations[d]];
		if (decoration.front)
			_DrawImage(view, decoration,
				decoration.rect.OffsetByCopy(-offset.x, -offset.y));
	}
}


void
DocumentLayout::_DrawImage(BView* view, const Decoration& decoration,
	BRect rect) const
{
	BBitmap* bitmap = fBoxes[decoration.box].bitmap.get();
	if (bitmap != NULL) {
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
		view->DrawBitmap(bitmap, bitmap->Bounds(), rect,
			B_FILTER_BITMAP_BILINEAR);
		view->SetDrawingMode(B_OP_COPY);
	} else {
		// A picture no translator reads: its place.
		view->SetHighColor(236, 238, 242);
		view->FillRect(rect);
		view->SetHighColor(170, 176, 186);
		view->StrokeRect(rect);
		view->StrokeLine(rect.LeftTop(), rect.RightBottom());
		view->StrokeLine(rect.LeftBottom(), rect.RightTop());
	}
}


void
DocumentLayout::AddPageNumbers(BMessage* extension) const
{
	if (extension == NULL)
		return;
	for (std::map<std::pair<int32, int32>, int32>::const_iterator i
			= fHeadingPages.begin(); i != fHeadingPages.end(); i++) {
		extension->AddInt32(R5_DOCUMENT_PAGES_HEADING_SECTION, i->first.first);
		extension->AddInt32(R5_DOCUMENT_PAGES_HEADING_BLOCK, i->first.second);
		extension->AddInt32(R5_DOCUMENT_PAGES_HEADING_PAGE, i->second);
	}
	for (std::map<int32, int32>::const_iterator i = fBookmarkPages.begin();
			i != fBookmarkPages.end(); i++) {
		extension->AddInt32(R5_DOCUMENT_PAGES_BOOKMARK, i->first);
		extension->AddInt32(R5_DOCUMENT_PAGES_BOOKMARK_PAGE, i->second);
	}
}


bool
DocumentLayout::ContentsEntryAt(BPoint point,
	document_location* heading) const
{
	for (size_t i = 0; i < fDecorations.size(); i++) {
		const Decoration& decoration = fDecorations[i];
		if (decoration.kind != Decoration::kEntry
			|| decoration.target.section < 0
			|| !decoration.rect.Contains(point))
			continue;
		*heading = decoration.target;
		return true;
	}
	return false;
}


// #pragma mark - equations (round 8)


const MathLayout*
DocumentLayout::_Equation(const BDocument& document, int32 id,
	const character_attributes& look)
{
	using namespace BDocumentKit;

	BEquation equation;
	if (document.GetEquation(id, &equation) != B_OK)
		return NULL;
	rgb_color color = look.color;
	color.alpha = 255;
	std::shared_ptr<EquationEntry>* slot;
	try {
		slot = &fEquations[_EquationKey(id, look)];
	} catch (const std::bad_alloc&) {
		return NULL;
	}
	std::shared_ptr<EquationEntry>& entry = *slot;
	if (entry != NULL && entry->equation == equation) {
		entry->used = true;
		return &entry->layout;
	}

	try {
		std::shared_ptr<EquationEntry> fresh(new EquationEntry);
		fresh->equation = equation;
		fresh->used = true;
		const EquationTree::Equation& tree = EquationAccess::Tree(equation);
		fresh->layout = LayoutEquation(tree.nodes, Fonts(), look.family,
			look.size,
			((uint32_t)color.red << 16) | ((uint32_t)color.green << 8)
				| color.blue,
			tree.display, B_TRANSLATE("Type equation here."));
		entry = fresh;
	} catch (const std::bad_alloc&) {
		if (entry == NULL)
			return NULL;
		entry->used = true;
		return &entry->layout;
	}
	return &entry->layout;
}


void
DocumentLayout::LayoutInput(const BDocument& document, const char* text,
	const character_attributes& look, BPoint origin, bool rightToLeft,
	InputLine* line) const
{
	// One line, as long as it has to be: the lines are broken when the text
	// is confirmed.
	static const float kWidth = 10000;

	ParagraphInput input;
	input.width = kWidth;
	input.rightToLeft = rightToLeft;
	line->runAttributes.clear();
	std::vector<CapsPiece> pieces;
	caps_pieces(text, look.flags, &pieces);
	for (size_t p = 0; p < pieces.size(); p++) {
		LayoutRun run;
		run.start = (int32)input.text.size();
		input.text += pieces[p].text;
		run.end = (int32)input.text.size();
		run.family = look.family;
		run.face = layout_face(look.face);
		run.size = pieces[p].small ? look.size * 0.8f : look.size;
		run.language = look.language[0] != '\0'
			? look.language : document.Language();
		run.spacing = look.spacing;
		run.position = look.position;
		input.runs.push_back(run);
		character_attributes shown = look;
		shown.size = run.size;
		line->runAttributes.push_back(shown);
	}
	line->layout.reset(new ParagraphLayout);
	line->layout->Layout(input, Fonts());

	const LayoutLine& laidLine = line->layout->LineAt(0);
	line->x = origin.x - (rightToLeft ? laidLine.right : laidLine.left);
	line->baseline = origin.y;
	line->frame.Set(line->x + laidLine.left, origin.y - laidLine.ascent,
		line->x + laidLine.right, origin.y + laidLine.descent);
}


void
DocumentLayout::DrawInput(BView* view, const InputLine& line) const
{
	const LayoutLine& laidLine = line.layout->LineAt(0);
	_DrawHighlight(view, laidLine, line.runAttributes, line.x, line.baseline);
	for (size_t r = 0; r < laidLine.runs.size(); r++) {
		const GlyphRun& run = laidLine.runs[r];
		_DrawRun(view, run, line.runAttributes[run.runIndex],
			line.layout->Input().text, line.x, line.baseline);
	}
}


/*!	Draws an equation's glyphs, rules and lines with the left end of its
	baseline at (x, baseline). Placeholders and the prompt of an empty
	equation are for the screen only.
*/
/*static*/ void
DocumentLayout::DrawEquation(BView* view, const MathLayout& layout, float x,
	float baseline)
{
	bool printing = view->IsPrinting();
	rgb_color oldColor = view->HighColor();
	float oldPen = view->PenSize();
	for (size_t i = 0; i < layout.items.size(); i++) {
		const MathItem& item = layout.items[i];
		if (item.screenOnly && printing)
			continue;
		view->SetHighColor(make_color((item.color >> 16) & 0xff,
			(item.color >> 8) & 0xff, item.color & 0xff));
		switch (item.kind) {
			case MathItem::kGlyphs:
			{
				FontRef font = Fonts().Font(item.face, item.size,
					item.faceBits);
				if (font == NULL)
					break;
				for (size_t g = 0; g < item.glyphs.size(); g++) {
					std::shared_ptr<BShape> shape = glyph_outline(font,
						item.face, item.size, item.faceBits, item.glyphs[g]);
					if (shape->Bounds().Width() <= 0)
						continue;
					view->MovePenTo(x + item.x[g], baseline - item.y[g]);
					view->FillShape(shape.get());
				}
				break;
			}
			case MathItem::kRect:
				view->FillRect(BRect(x + item.left,
					baseline - item.bottom - item.height,
					x + item.left + item.width, baseline - item.bottom));
				break;
			case MathItem::kLine:
			{
				BPoint from(x + item.left, baseline - item.bottom);
				BPoint to(x + item.right, baseline - item.top);
				view->SetPenSize(std::max(item.lineWidth, 0.1f));
				if (!item.dotted) {
					view->StrokeLine(from, to);
					break;
				}
				// Dots one line width long, as far apart.
				float dx = to.x - from.x;
				float dy = to.y - from.y;
				float length = sqrtf(dx * dx + dy * dy);
				float step = std::max(item.lineWidth * 2, 0.5f);
				int32 count = std::min((int32)(length / step), (int32)1000);
				for (int32 d = 0; d <= count; d++) {
					float t0 = length > 0 ? d * step / length : 0;
					float t1 = length > 0
						? std::min(1.0f, (d * step + step / 2) / length) : 0;
					view->StrokeLine(BPoint(from.x + dx * t0, from.y + dy * t0),
						BPoint(from.x + dx * t1, from.y + dy * t1));
				}
				break;
			}
		}
	}
	view->SetPenSize(oldPen);
	view->SetHighColor(oldColor);
}


const MathLayout*
DocumentLayout::EquationLayoutAt(const document_location& position) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL)
		return NULL;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	const LayoutLine& laidLine = layout.LineAt(layout.LineFor(offset));
	for (size_t r = 0; r < laidLine.runs.size(); r++) {
		const GlyphRun& run = laidLine.runs[r];
		if (run.start > offset || offset >= run.end
			|| !layout.Input().runs[run.runIndex].object
			|| run.runIndex >= (int32_t)fBoxes[box].runAttributes.size())
			continue;
		const BDocumentKit::character_attributes& look
			= fBoxes[box].runAttributes[run.runIndex];
		if (look.field != BDocumentKit::B_FIELD_EQUATION)
			return NULL;
		std::map<EquationKey, std::shared_ptr<EquationEntry> >::const_iterator
			found = fEquations.find(_EquationKey(look.field_target, look));
		if (found == fEquations.end() || found->second == NULL)
			return NULL;
		return &found->second->layout;
	}
	return NULL;
}


bool
DocumentLayout::EquationOrigin(const document_location& position,
	BPoint* origin) const
{
	int32 box = _BoxIndex(position);
	if (box < 0 || fBoxes[box].layout == NULL || origin == NULL)
		return false;
	const ParagraphLayout& layout = *fBoxes[box].layout;
	int32 offset = _Offset(box, position);
	int32 line = layout.LineFor(offset);
	const LayoutLine& laidLine = layout.LineAt(line);
	const LineRef& ref = fLines[_LineIndex(box, line)];
	for (size_t r = 0; r < laidLine.runs.size(); r++) {
		const GlyphRun& run = laidLine.runs[r];
		if (run.start <= offset && offset < run.end
			&& layout.Input().runs[run.runIndex].object) {
			origin->x = ref.x + run.left;
			origin->y = ref.top + laidLine.baseline - laidLine.top;
			return true;
		}
	}
	return false;
}


}	// namespace Writan
