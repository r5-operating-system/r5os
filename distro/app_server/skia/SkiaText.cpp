/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 *
 * M12 step 4 (docs/APP-SERVER-GPU-DRAWING.md, part 6, "Text"): text on the
 * GPU. The glyphs and their positions are ServerFont's, from Haiku's
 * GlyphLayoutEngine (decision 5), so the layout is the same in both modes;
 * Skia rasterises the letters from the same font files (grey, aliased, or
 * its own subpixel text, Q5), and the R5 shader blends them in the current
 * drawing mode, as AGGTextRenderer does with Painter's mode.
 */


#include "SkiaPainter.h"

#include <limits.h>
#include <math.h>
#include <stdio.h>

#include <Autolock.h>
#include <String.h>

#include <atomic>
#include <map>
#include <string>
#include <unordered_map>
#include <vector>

#include "include/core/SkData.h"
#include "include/core/SkFont.h"
#include "include/core/SkFontMgr.h"
#include "include/core/SkImage.h"
#include "include/core/SkPaint.h"
#include "include/core/SkSurface.h"
#include "include/core/SkTypeface.h"
#include "include/effects/SkRuntimeEffect.h"
#include "include/ports/SkFontMgr_empty.h"

#include <agg_trans_affine.h>

#include "FontCacheEntry.h"
#include "FontManager.h"
#include "FontStyle.h"
#include "GlobalFontManager.h"
#include "GlobalSubpixelSettings.h"
#include "GlyphLayoutEngine.h"
#include "IntRect.h"


static BLocker sTypefaceLock("skia typefaces");
static std::map<std::string, sk_sp<SkTypeface>> sFileTypefaces;
static std::unordered_map<int64, sk_sp<SkTypeface>> sStyleTypefaces;
static std::map<std::pair<uint64, long>, sk_sp<SkTypeface>> sMemoryTypefaces;
static std::map<std::string, std::vector<sk_sp<SkTypeface>>> sFallbackTypefaces;
// 6 Dec 2026 (audit 2.6): whether a typeface draws its glyphs in colour
static std::unordered_map<uint32, bool> sColorTypefaces;
// 6 Dec 2026 (audit 2.7): FontManager's revision the maps above belong to;
// 14 Dec 2026 (performance audit P10): atomic, so a draw that finds the
// same revision takes no lock
static std::atomic<uint32> sFontRevision(0);


/*!	6 Dec 2026 (audit 2.7): fonts installed or removed while app_server
	runs change FontManager's revision. The typefaces made from files, and
	the fallback lists, are then made again (a removed file's typeface
	stays alive only while a draw still holds it). FontManager::Revision()
	itself, not GlobalFontManager's, which would scan the font folders in
	the middle of a draw; a revision read a moment late is caught by the
	next draw.
*/
static void
forget_old_fonts()
{
	uint32 revision = gFontManager->FontManager::Revision();
	if (revision == sFontRevision.load(std::memory_order_acquire))
		return;
	BAutolock _(sTypefaceLock);
	if (revision == sFontRevision.load(std::memory_order_relaxed))
		return;
	sFontRevision.store(revision, std::memory_order_release);
	sFileTypefaces.clear();
	sStyleTypefaces.clear();
	sFallbackTypefaces.clear();
	sColorTypefaces.clear();
}


void
r5_skia_forget_memory_font(uint64 serial)
{
	if (serial == 0)
		return;
	BAutolock _(sTypefaceLock);
	auto it = sMemoryTypefaces.lower_bound(std::make_pair(serial, LONG_MIN));
	while (it != sMemoryTypefaces.end() && it->first.first == serial)
		it = sMemoryTypefaces.erase(it);
}


/*!	One SkTypeface per font file (or per font a program loaded from
	memory), made by the empty custom font manager from the same bytes
	FreeType reads for ServerFont. Memory fonts are keyed by their unique
	FontStyle serial and evicted when FontStyle frees or replaces the data.
*/
static sk_sp<SkTypeface>
typeface_for(const char* path, long faceIndex, const FT_Byte* data,
	uint32 dataSize, uint64 dataSerial)
{
	static sk_sp<SkFontMgr> sManager = SkFontMgr_New_Custom_Empty();

	if (data != NULL && dataSize > 0) {
		if (dataSerial == 0) {
			return sManager->makeFromData(SkData::MakeWithCopy(data,
				dataSize), (int)faceIndex);
		}
		std::pair<uint64, long> memKey(dataSerial, faceIndex);
		BAutolock _(sTypefaceLock);
		auto found = sMemoryTypefaces.find(memKey);
		if (found != sMemoryTypefaces.end())
			return found->second;
		sk_sp<SkTypeface> typeface = sManager->makeFromData(
			SkData::MakeWithCopy(data, dataSize), (int)faceIndex);
		sMemoryTypefaces[memKey] = typeface;
		return typeface;
	}

	if (path == NULL || path[0] == '\0')
		return nullptr;

	char key[B_PATH_NAME_LENGTH + 64];
	snprintf(key, sizeof(key), "%s:%ld", path, faceIndex);

	BAutolock _(sTypefaceLock);
	auto found = sFileTypefaces.find(key);
	if (found != sFileTypefaces.end())
		return found->second;
	sk_sp<SkTypeface> typeface = sManager->makeFromFile(path, (int)faceIndex);
	sFileTypefaces[key] = typeface;
	return typeface;
}


static sk_sp<SkTypeface>
typeface_for(const ServerFont& font)
{
	forget_old_fonts();
	if (font.FontData() != NULL && font.FontDataSize() > 0) {
		return typeface_for(NULL, font.FaceIndex(), font.FontData(),
			font.FontDataSize(), font.FontDataSerial());
	}
	// not the family and style IDs: two programs that each loaded a font from
	// a file have the same ones
	int64 styleKey = font.StyleUniqueID();
	{
		BAutolock _(sTypefaceLock);
		auto found = sStyleTypefaces.find(styleKey);
		if (found != sStyleTypefaces.end())
			return found->second;
	}
	sk_sp<SkTypeface> typeface = typeface_for(font.Path(), font.FaceIndex(),
		NULL, 0, 0);
	if (typeface != nullptr) {
		BAutolock _(sTypefaceLock);
		sStyleTypefaces[styleKey] = typeface;
	}
	return typeface;
}


/*!	GlyphLayoutEngine::PopulateFallbacks(): Haiku's fallback families, in
	its order, first in the font's style, then Regular, then any style of
	the family. The first that has the character gives the glyph.
	6 Dec 2026 (audit 2.7): the list and the order are Haiku's (it had
	"Noto Sans Symbols2" and "Noto Color Emoji" in place of Haiku's
	"Noto Sans Cherokee", "Noto Sans Symbols 2" and "Noto Emoji", and only
	two of the three passes); the two older names stay at the end, so a
	glyph only they have is still found.
*/
static sk_sp<SkTypeface>
fallback_typeface_for(const ServerFont& font, uint32 charCode,
	SkGlyphID* _glyph)
{
	static const char* kFallbacks[] = {
		"Noto Sans", "Noto Sans Thai", "Noto Sans CJK JP",
		"Noto Sans Cherokee", "Noto Sans Symbols", "Noto Sans Symbols 2",
		"Noto Emoji", "Noto Sans Symbols2", "Noto Color Emoji", NULL
	};
	forget_old_fonts();
	const char* styleName = font.Style() != NULL ? font.Style() : "Regular";
	std::vector<sk_sp<SkTypeface>> list;
	{
		BAutolock _(sTypefaceLock);
		auto found = sFallbackTypefaces.find(styleName);
		if (found != sFallbackTypefaces.end())
			list = found->second;
	}
	if (list.empty()) {
		struct Entry {
			BString	path;
			long	faceIndex;
		};
		std::vector<Entry> resolved;
		if (!gFontManager->Lock())
			return nullptr;
		for (int level = 0; level < 3; level++) {
			for (int i = 0; kFallbacks[i] != NULL; i++) {
				FontStyle* style;
				if (level == 0)
					style = gFontManager->GetStyle(kFallbacks[i], styleName);
				else if (level == 1)
					style = gFontManager->GetStyle(kFallbacks[i], "Regular");
				else
					style = gFontManager->GetStyleByIndex(kFallbacks[i], 0);
				if (style != NULL) {
					Entry e;
					e.path = style->Path();
					e.faceIndex = style->FreeTypeFace()->face_index;
					resolved.push_back(e);
				}
			}
		}
		gFontManager->Unlock();
		for (const Entry& e : resolved) {
			sk_sp<SkTypeface> tf = typeface_for(e.path.String(), e.faceIndex,
				NULL, 0, 0);
			if (tf != nullptr)
				list.push_back(tf);
		}
		BAutolock _(sTypefaceLock);
		sFallbackTypefaces[styleName] = list;
	}
	for (const sk_sp<SkTypeface>& typeface : list) {
		SkGlyphID glyph = typeface->unicharToGlyph((SkUnichar)charCode);
		if (glyph != 0) {
			*_glyph = glyph;
			return typeface;
		}
	}
	return nullptr;
}


/*!	A GlyphLayoutEngine consumer that keeps each character and its pen
	position instead of drawing it.
*/
class GlyphCollector {
public:
	struct Glyph {
		uint32	charCode;
		double	x;
		double	y;
		// the layout gave it room, or none, but there is nothing to see
		bool	blank;
	};

	GlyphCollector()
		:
		fBounds(INT32_MAX, INT32_MAX, INT32_MIN, INT32_MIN),
		fEndX(0),
		fEndY(0)
	{
	}

	bool NeedsVector() { return false; }
	void Start() {}
	void Finish(double x, double y) { fEndX = x; fEndY = y; }
	void ConsumeEmptyGlyph(int32 index, uint32 charCode, double x, double y)
	{
	}

	bool ConsumeGlyph(int32 index, uint32 charCode, const GlyphCache* glyph,
		FontCacheEntry* entry, double x, double y, double advanceX,
		double advanceY)
	{
		Glyph g = { charCode, x, y,
			glyph->data_type == glyph_data_invalid
				|| GlyphLayoutEngine::IsWhiteSpace(charCode) };
		fGlyphs.push_back(g);
		// AGGTextRenderer's glyph box, for underline and strikeout
		const agg::rect_i& r = glyph->bounds;
		if (r.is_valid()) {
			fBounds = fBounds | IntRect(int32(r.x1 + x), int32(r.y1 + y - 1),
				int32(r.x2 + x + 1), int32(r.y2 + y + 1));
		}
		return true;
	}

	std::vector<Glyph>	fGlyphs;
	IntRect				fBounds;
	double				fEndX;
	double				fEndY;
};


struct GlyphRun {
	sk_sp<SkTypeface>		typeface;
	std::vector<SkGlyphID>	glyphs;
	std::vector<SkPoint>	positions;
	// 6 Dec 2026 (audit 2.6): a colour font (emoji)
	bool					color = false;
};


/*!	6 Dec 2026 (audit 2.6): a typeface with colour glyphs (COLR, CBDT,
	sbix or SVG tables): Skia draws those in their own colours.
*/
static bool
is_color_typeface(const sk_sp<SkTypeface>& typeface)
{
	if (typeface == nullptr)
		return false;
	uint32 id = typeface->uniqueID();
	{
		BAutolock _(sTypefaceLock);
		auto found = sColorTypefaces.find(id);
		if (found != sColorTypefaces.end())
			return found->second;
	}
	static const SkFontTableTag kTags[] = {
		SkSetFourByteTag('C', 'O', 'L', 'R'),
		SkSetFourByteTag('C', 'B', 'D', 'T'),
		SkSetFourByteTag('s', 'b', 'i', 'x'),
		SkSetFourByteTag('S', 'V', 'G', ' ')
	};
	bool color = false;
	for (size_t i = 0; i < sizeof(kTags) / sizeof(kTags[0]); i++) {
		if (typeface->getTableSize(kTags[i]) > 0)
			color = true;
	}
	BAutolock _(sTypefaceLock);
	sColorTypefaces[id] = color;
	return color;
}


/*!	6 Dec 2026 (audit 2.6): colour glyphs drawn on clear (premultiplied)
	as the colours for the R5 shader: straight colour, the high colour's
	alpha as for any text; the glyphs' own alpha is the coverage.
*/
static sk_sp<SkRuntimeEffect>
color_glyph_effect()
{
	static sk_sp<SkRuntimeEffect> sEffect = SkRuntimeEffect::MakeForShader(
		SkString(
			"uniform shader glyphs;\n"
			"uniform half alpha;\n"
			"half4 main(float2 p) {\n"
			"  half4 c = glyphs.eval(p);\n"
			"  if (c.a <= 0.0)\n"
			"    return half4(0, 0, 0, alpha);\n"
			"  return half4(c.rgb / c.a, alpha);\n"
			"}\n")).effect;
	return sEffect;
}


/*!	AGGTextRenderer::StringRenderer::_DrawHorizontalLine(): from the left to
	the right of the glyph boxes, size / 12 wide.
*/
void
SkiaPainter::_DrawTextLines(SkCanvas* canvas, const GlyphCollector& collector,
	const SkPaint& ink)
{
	SkPaint line;
	line.setColor(ink.getColor());
	// 6 Dec 2026 (audit 2.8): AGGTextRenderer draws the line through the
	// text rasterizer, aliased when the text is (its gamma threshold)
	line.setAntiAlias(fAntialiasText);
	line.setStyle(SkPaint::kStroke_Style);
	line.setStrokeWidth(fFont.Size() / 12.0f);
	float y = (float)collector.fEndY;
	float left = collector.fBounds.left + 0.5f;
	float right = collector.fBounds.right + 0.5f;
	if (_Snaps()) {
		// whole pixels below the baseline, which lies on one itself
		const float scale = fMap.scale;
		float width = max_c(1.0f, floorf(fFont.Size() / 12.0f * scale + 0.5f));
		auto draw = [&](float offset) {
			float top = floorf((offset - fFont.Size() / 24.0f) * scale + 0.5f);
			canvas->drawRect(SkRect::MakeLTRB(left, y + top / scale, right,
				y + (top + width) / scale), line);
		};
		line.setStyle(SkPaint::kFill_Style);
		if ((fFont.Face() & B_UNDERSCORE_FACE) != 0)
			draw(2.5f);
		if ((fFont.Face() & B_STRIKEOUT_FACE) != 0) {
			font_height height;
			fFont.GetHeight(height);
			draw(-(height.ascent + height.descent) / 4 + 0.5f);
		}
		return;
	}
	if ((fFont.Face() & B_UNDERSCORE_FACE) != 0)
		canvas->drawLine(left, y + 2.5f, right, y + 2.5f, line);
	if ((fFont.Face() & B_STRIKEOUT_FACE) != 0) {
		font_height height;
		fFont.GetHeight(height);
		float strike = y - (height.ascent + height.descent) / 4 + 0.5f;
		canvas->drawLine(left, strike, right, strike, line);
	}
}


/*!	Painter::DrawString() and AGGTextRenderer::RenderString(). */
BRect
SkiaPainter::DrawString(const char* string, uint32 length, BPoint baseLine,
	const escapement_delta* delta, const BPoint* offsets, double* _advance,
	BPoint* _pen)
{
	if (fClippingRegion == NULL || !fClippingRegion->Frame().IsValid()
		|| fTarget == NULL || !fTarget->HasSurface())
		return BRect(0, 0, -1, -1);

	struct TextProf {
		bigtime_t start;
		TextProf() : start(SkiaGpu::Debug() ? system_time() : 0) {}
		~TextProf() {
			if (start != 0) {
				SkiaGpu::Profile(SkiaGpu::kCountText);
				SkiaGpu::Profile(SkiaGpu::kTimeText, system_time() - start);
			}
		}
	} textProf;

	sk_sp<SkTypeface> typeface = typeface_for(fFont);
	if (typeface == nullptr)
		return BRect(0, 0, -1, -1);

	GlyphCollector collector;
	if (!GlyphLayoutEngine::LayoutGlyphs(collector, fFont, string, length,
			INT32_MAX, offsets != NULL ? NULL : delta, fFont.Spacing(),
			offsets, NULL)
		|| collector.fGlyphs.empty()) {
		return BRect(0, 0, -1, -1);
	}
	if (_advance != NULL)
		*_advance = collector.fEndX;
	if (_pen != NULL)
		_pen->Set(collector.fEndX, collector.fEndY);

	// AGGTextRenderer: shear and rotation, the baseline, the view's
	// transform; with offsets the positions are absolute
	if (offsets == NULL && !fSubpixelPrecise) {
		baseLine.x = roundf(baseLine.x);
		baseLine.y = roundf(baseLine.y);
	}
	agg::trans_affine text;
	text *= agg::trans_affine_skewing((90.0 - fFont.Shear()) * M_PI / 180.0,
		0.0);
	text *= agg::trans_affine_rotation(-fFont.Rotation() * M_PI / 180.0);
	if (offsets == NULL)
		text *= agg::trans_affine_translation(baseLine.x, baseLine.y);
	if (!fIdentityTransform) {
		text *= agg::trans_affine(fTransform.sx, fTransform.shy,
			fTransform.shx, fTransform.sy, fTransform.tx, fTransform.ty);
	}
	if (fScaled) {
		double x = fMap.ExactX(0);
		double y = fMap.ExactY(0);
		if (_Snaps() && offsets == NULL && !fSubpixelPrecise) {
			// the baseline on a whole pixel
			x += fMap.EdgeX(baseLine.x) - fMap.ExactX(baseLine.x);
			y += fMap.EdgeY(baseLine.y) - fMap.ExactY(baseLine.y);
		}
		text *= agg::trans_affine(fMap.scale, 0, 0, fMap.scale, x, y);
	}
	double m[6];
	text.store_to(m);
	SkMatrix matrix = SkMatrix::MakeAll(m[0], m[2], m[4], m[1], m[3], m[5],
		0, 0, 1);

	// the Antialiasing tab of Appearance (GlobalSubpixelSettings.h). The
	// positions stay ServerFont's, which come from unhinted advances
	// (FontEngine), so the hinting is slight (vertical only): full or normal
	// hinting changes the glyph widths, which crowded or spread the letters
	// (stick 55, 27 Nov 2026). Subpixel coverage only in Classic, as in step
	// 5b: in the R5 look it gave strong colour fringes and lost thin stems
	// on RADV (stick 56, owner, 27 Nov 2026), so the R5 look is grey.
	// Subpixel only for text on an opaque background (B_OP_COPY, B_OP_OVER):
	// blended text (B_OP_ALPHA, the desktop labels) stays grey.
	bool subpixel = SkiaPainter::Classic() && gSubpixelAntialiasing
		&& fAntialiasText
		&& (fDrawingMode == B_OP_COPY || fDrawingMode == B_OP_OVER);
	SkFont font(typeface, fFont.Size());
	// on a scaled screen the advances are no whole pixels: each letter goes
	// where it belongs, not to the nearest pixel, or the spacing is uneven
	font.setSubpixel(fSubpixelPrecise || fScaled);
	font.setEdging(!fAntialiasText ? SkFont::Edging::kAlias
		: subpixel ? SkFont::Edging::kSubpixelAntiAlias
		: SkFont::Edging::kAntiAlias);
	font.setHinting(!fFont.Hinting() ? SkFontHinting::kNone
		: SkFontHinting::kSlight);
	font.setEmbolden(fFont.FalseBoldWidth() > 0);

	// one run per typeface: the font, or the fallback the glyph came from.
	// 14 Dec 2026 (performance audit P10): the font's glyph ids in one call
	// (one lookup lock, not one a letter), the main font's colour asked
	// once, and the vectors sized before they are filled
	size_t count = collector.fGlyphs.size();
	std::vector<SkUnichar> chars(count);
	std::vector<SkGlyphID> ids(count);
	for (size_t i = 0; i < count; i++)
		chars[i] = (SkUnichar)collector.fGlyphs[i].charCode;
	typeface->unicharsToGlyphs(SkSpan<const SkUnichar>(chars),
		SkSpan<SkGlyphID>(ids));
	bool typefaceColor = is_color_typeface(typeface);
	std::vector<GlyphRun> runs;
	for (size_t i = 0; i < count; i++) {
		const GlyphCollector::Glyph& g = collector.fGlyphs[i];
		SkGlyphID id = ids[i];
		sk_sp<SkTypeface> face = typeface;
		if (id == 0) {
			SkGlyphID fallbackId = 0;
			sk_sp<SkTypeface> fallback = fallback_typeface_for(fFont,
				g.charCode, &fallbackId);
			if (fallback != nullptr) {
				face = fallback;
				id = fallbackId;
			} else if (g.blank) {
				// a tab is a space and a soft hyphen is nothing, as in
				// FontCacheEntry::CreateGlyph(): not the missing glyph
				continue;
			}
		}
		if (runs.empty() || runs.back().typeface != face) {
			GlyphRun run;
			run.typeface = face;
			run.color = face == typeface ? typefaceColor
				: is_color_typeface(face);
			if (runs.empty()) {
				run.glyphs.reserve(count);
				run.positions.reserve(count);
			}
			runs.push_back(std::move(run));
		}
		runs.back().glyphs.push_back(id);
		runs.back().positions.push_back(SkPoint::Make((float)g.x,
			(float)g.y));
	}

	// the ink, in screen pixels: reuse GlyphCollector's FreeType bounds
	// instead of running a second SkFont::getBounds() pass per DrawString().
	SkRect local = SkRect::MakeEmpty();
	if (collector.fBounds.IsValid()) {
		local = SkRect::MakeLTRB(collector.fBounds.left,
			collector.fBounds.top, collector.fBounds.right + 1,
			collector.fBounds.bottom + 1);
	} else {
		for (GlyphRun& run : runs) {
			SkFont runFont(font);
			runFont.setTypeface(run.typeface);
			std::vector<SkRect> boxes(run.glyphs.size());
			runFont.getBounds(run.glyphs, boxes, nullptr);
			for (size_t i = 0; i < boxes.size(); i++)
				local.join(boxes[i].makeOffset(run.positions[i]));
		}
	}
	bool lines = (fFont.Face() & (B_UNDERSCORE_FACE | B_STRIKEOUT_FACE)) != 0
		&& collector.fBounds.IsValid();
	if (lines) {
		local.join(SkRect::MakeLTRB(collector.fBounds.left,
			collector.fBounds.top, collector.fBounds.right + 1,
			collector.fBounds.bottom + 4));
	}
	if (local.isEmpty())
		return BRect(0, 0, -1, -1);
	SkRect device = matrix.mapRect(local);
	SkIRect bounds = device.roundOut();
	int32 outset = fScaled ? (int32)ceilf(2 * fMap.scale) : 2;
	bounds.outset(outset, outset);
	BRect touched = _Clipped(BRect(device.fLeft, device.fTop, device.fRight,
		device.fBottom));
	SkIRect surfaceBounds = SkIRect::MakeXYWH(fTarget->Left(),
		fTarget->Top(), fTarget->Width(), fTarget->Height());
	clipping_rect clipFrame = fClippingRegion->FrameInt();
	SkIRect clip = SkIRect::MakeLTRB(clipFrame.left, clipFrame.top,
		clipFrame.right + 1, clipFrame.bottom + 1);
	if (!bounds.intersect(surfaceBounds) || !bounds.intersect(clip))
		return touched;

	// B_OP_COPY and B_OP_OVER on an opaque image: the letters straight into
	// it with Skia's own blending (owner, 15 Nov 2026), Painter's
	// SolidPatternGuard: the high colour
	bool directDraw;
	SkColor directColor;
	if (_DirectColor(true, &directDraw, &directColor)) {
		SkPaint ink;
		ink.setColor(directColor);
		ink.setAntiAlias(fAntialiasText);
		_DirectDraw(bounds, matrix, [&](SkCanvas* canvas) {
			for (GlyphRun& run : runs) {
				SkFont runFont(font);
				runFont.setTypeface(run.typeface);
				canvas->drawGlyphs(run.glyphs, run.positions,
					SkPoint::Make(0, 0), runFont, ink);
			}
			if (lines)
				_DrawTextLines(canvas, collector, ink);
		});
		return touched;
	}

	// 6 Dec 2026 (audit 2.6): colour glyphs are drawn in their colours
	// here too, as the direct draw above does; only in the modes that
	// write a colour (B_OP_INVERT and B_OP_SELECT use the coverage alone)
	bool colorPass = fDrawingMode != B_OP_INVERT
		&& fDrawingMode != B_OP_SELECT;
	bool hasColor = false;
	bool hasPlain = lines;
	for (const GlyphRun& run : runs) {
		if (colorPass && run.color)
			hasColor = true;
		else
			hasPlain = true;
	}

	SkSurface* scratch = fTarget->Scratch(subpixel, bounds);
	if (scratch == NULL)
		return touched;
	if (hasPlain) {
		SkCanvas* canvas = scratch->getCanvas();
		canvas->save();
		canvas->clipIRect(bounds);
		// grey: the text's own colour on clear, the coverage in the alpha (the
		// colour picks Skia's text contrast curve, as the direct draw did);
		// subpixel: black on opaque white, so Skia's own subpixel coverage
		// comes out per channel
		canvas->clear(subpixel ? SK_ColorWHITE : SK_ColorTRANSPARENT);
		canvas->concat(matrix);
		SkPaint ink;
		ink.setColor(subpixel ? SK_ColorBLACK : SkColorSetRGB(fHighColor.red,
			fHighColor.green, fHighColor.blue));
		ink.setAntiAlias(fAntialiasText);
		for (GlyphRun& run : runs) {
			if (colorPass && run.color)
				continue;
			SkFont runFont(font);
			runFont.setTypeface(run.typeface);
			canvas->drawGlyphs(run.glyphs, run.positions, SkPoint::Make(0, 0),
				runFont, ink);
		}
		if (lines)
			_DrawTextLines(canvas, collector, ink);
		canvas->restore();

		// 7 Dec 2026 (Skia CPU): no copy on a raster target
		sk_sp<SkImage> coverage = fTarget->ScratchImage(scratch,
			fTarget->ScratchRect(scratch, bounds));
		if (coverage == nullptr)
			return touched;
		fTarget->AddPendingBytes(bounds.width(), bounds.height());
		// Painter's SolidPatternGuard: text uses the high colour
		Source source;
		source.forceSolidHigh = true;
		source.lcd = subpixel;
		source.text = true;
		_Composite(bounds, coverage, source);
	}

	if (hasColor) {
		SkSurface* colorScratch = fTarget->Scratch(false, bounds);
		sk_sp<SkRuntimeEffect> effect = color_glyph_effect();
		if (colorScratch == NULL || effect == nullptr)
			return touched;
		SkCanvas* canvas = colorScratch->getCanvas();
		canvas->save();
		canvas->clipIRect(bounds);
		canvas->clear(SK_ColorTRANSPARENT);
		canvas->concat(matrix);
		SkPaint ink;
		// a COLR layer in the text colour takes the high colour
		ink.setColor(SkColorSetRGB(fHighColor.red, fHighColor.green,
			fHighColor.blue));
		ink.setAntiAlias(fAntialiasText);
		SkFont colorFont(font);
		colorFont.setEdging(!fAntialiasText ? SkFont::Edging::kAlias
			: SkFont::Edging::kAntiAlias);
		for (GlyphRun& run : runs) {
			if (!run.color)
				continue;
			SkFont runFont(colorFont);
			runFont.setTypeface(run.typeface);
			canvas->drawGlyphs(run.glyphs, run.positions,
				SkPoint::Make(0, 0), runFont, ink);
		}
		canvas->restore();
		sk_sp<SkImage> glyphs = colorScratch->makeImageSnapshot(
			fTarget->ScratchRect(colorScratch, bounds));
		if (glyphs == nullptr)
			return touched;
		fTarget->AddPendingBytes(bounds.width(), bounds.height());
		SkMatrix at = SkMatrix::Translate((float)bounds.fLeft,
			(float)bounds.fTop);
		SkRuntimeShaderBuilder builder(effect);
		builder.child("glyphs") = glyphs->makeShader(SkTileMode::kDecal,
			SkTileMode::kDecal, SkSamplingOptions(SkFilterMode::kNearest),
			&at);
		builder.uniform("alpha") = fHighColor.alpha / 255.0f;
		Source source;
		source.useColors = true;
		source.colors = builder.makeShader();
		source.text = true;
		if (source.colors != nullptr)
			_Composite(bounds, glyphs, source);
	}
	return touched;
}
