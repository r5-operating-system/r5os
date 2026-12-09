/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Chrome.h"

#include <Button.h>
#include <Catalog.h>
#include <CheckBox.h>
#include <LayoutBuilder.h>
#include <NumberFormat.h>
#include <R5UI.h>
#include <Slider.h>
#include <StringFormat.h>
#include <StringView.h>
#include <TextControl.h>
#include <Window.h>

#include <R5Icons.h>
#include <document/DocumentLimits.h>
#include <ToolButton.h>
#include <WindowEffects.h>

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "PageView.h"
#include "Preferences.h"
#include "WritanDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Chrome"


namespace Writan {


static bool sGlass = false;


bool
writan_glass()
{
	return sGlass;
}


void
writan_update_glass()
{
	sGlass = BAppearanceKit::window_effects_active()
		&& (BAppearanceKit::window_effects()
			& BAppearanceKit::B_WINDOW_FROSTED_GLASS) != 0;
}


void
writan_fill_chrome(BView* view, BRect frame)
{
	if (sGlass) {
		// app_server leaves the background to the blur; what is drawn on
		// top keeps its alpha (docs/LIBR5.md, "Window effects").
		view->SetDrawingMode(B_OP_ALPHA);
		view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
		return;
	}
	view->SetDrawingMode(B_OP_COPY);
	view->SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
	view->FillRect(frame);
}


void
writan_chrome_glass(BView* root)
{
	for (int32 i = 0; BView* child = root->ChildAt(i); i++) {
		if (child->ViewColor() == B_TRANSPARENT_COLOR)
			child->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
		if (dynamic_cast<BStringView*>(child) != NULL)
			child->SetDrawingMode(B_OP_OVER);
		BAppearanceKit::set_view_glass(child, true);
		writan_chrome_glass(child);
	}
}


static rgb_color
hairline_color()
{
	return tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);
}


// #pragma mark - ChromeMenuBar


ChromeMenuBar::ChromeMenuBar(const char* name)
	:
	BMenuBar(name)
{
}


void
ChromeMenuBar::AttachedToWindow()
{
	BMenuBar::AttachedToWindow();
	// BMenuBar is transparent and draws its own background; on glass it
	// does not, so app_server fills it (at alpha 0 under the glass).
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
ChromeMenuBar::Draw(BRect updateRect)
{
	if (!writan_glass()) {
		BMenuBar::Draw(updateRect);
		return;
	}
	// app_server erased the bar at alpha 0 for the blur; the titles are
	// drawn over it (BMenuItem uses B_OP_OVER).
	DrawItems(updateRect);
	BRect bounds = Bounds();
	SetHighColor(hairline_color());
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
}


// #pragma mark - ToolbarSeparator


ToolbarSeparator::ToolbarSeparator()
	:
	BView("separator", B_WILL_DRAW)
{
}


void
ToolbarSeparator::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
ToolbarSeparator::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float x = floorf((bounds.left + bounds.right) / 2);
	float height = roundf(20 * be_plain_font->Size() / 12);
	float top = floorf((bounds.top + bounds.bottom + 1 - height) / 2);
	SetDrawingMode(B_OP_ALPHA);
	SetHighColor(hairline_color());
	StrokeLine(BPoint(x, top), BPoint(x, top + height - 1));
}


BSize
ToolbarSeparator::MinSize()
{
	// 1 wide with 4 on each side at the standard font size; the
	// toolbar's spacing adds the rest.
	float scale = be_plain_font->Size() / 12;
	return BSize(roundf(8 * scale), roundf(20 * scale));
}


BSize
ToolbarSeparator::MaxSize()
{
	return MinSize();
}


BSize
ToolbarSeparator::PreferredSize()
{
	return MinSize();
}


// #pragma mark - ChromeView


ChromeView::ChromeView(const char* name, orientation direction,
	float spacing, edge line)
	:
	BGroupView(name, direction, spacing),
	fEdge(line)
{
	SetFlags(Flags() | B_WILL_DRAW | B_FRAME_EVENTS);
}


void
ChromeView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// app_server fills the view with this colour, at alpha 0 when the
	// glass is on; a transparent view would keep stale pixels after a
	// theme change when no blur is drawn.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
ChromeView::Draw(BRect updateRect)
{
	writan_fill_chrome(this, updateRect);
	BRect bounds = Bounds();
	SetHighColor(hairline_color());
	switch (fEdge) {
		case kEdgeBottom:
			StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
			break;
		case kEdgeTop:
			StrokeLine(bounds.LeftTop(), bounds.RightTop());
			break;
		case kEdgeLeft:
			StrokeLine(bounds.LeftTop(), bounds.LeftBottom());
			break;
		default:
			break;
	}
	SetDrawingMode(B_OP_COPY);
}


void
ChromeView::FrameResized(float width, float height)
{
	BGroupView::FrameResized(width, height);
	Invalidate();
}


void
ChromeView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_COLORS_UPDATED:
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			Invalidate();
			break;
	}
	BGroupView::MessageReceived(message);
}


// #pragma mark - GlassSlider


// BSlider::Draw() fills the space around its bar with the view colour in
// B_OP_COPY, an opaque box on the glass. The status line's slider leaves
// that to app_server (it is a glass view, writan_chrome_glass()) and draws
// only the bar and the thumb.
class GlassSlider : public BSlider {
public:
	GlassSlider(const char* name, BMessage* message, int32 minimum,
		int32 maximum)
		:
		BSlider(name, NULL, message, minimum, maximum, B_HORIZONTAL,
			B_BLOCK_THUMB)
	{
	}

	virtual void Draw(BRect updateRect)
	{
		(void)updateRect;
		DrawSlider();
	}
};


// #pragma mark - Ruler


Ruler::Ruler()
	:
	BView("ruler", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fPageView(NULL),
	fPageLeft(0),
	fUnits(WRITAN_UNITS_CENTIMETERS),
	fDragging(kNone),
	fDragTab(-1),
	fTabRemoved(false)
{
	BDocumentKit::default_page_setup(&fSetup, false);
	BDocumentKit::default_paragraph_attributes(&fParagraph);
	BFont font(be_plain_font);
	font.SetSize(std::max(8.0f, font.Size() * 0.75f));
	SetFont(&font);
}


void
Ruler::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewColor(B_TRANSPARENT_COLOR);
}


BSize
Ruler::MinSize()
{
	// 22 high at font size 12 (the mockup)
	return BSize(50, roundf(22 * be_plain_font->Size() / 12));
}


BSize
Ruler::MaxSize()
{
	return BSize(B_SIZE_UNLIMITED, MinSize().height);
}


BSize
Ruler::PreferredSize()
{
	return MinSize();
}


void
Ruler::Update(const PageView* view, int32 units)
{
	fPageView = view;
	fUnits = units;
	if (fDragging != kNone)
		return;
	const DocumentLayout& layout = view->Layout();
	int32 page = std::min(view->CurrentPage(), layout.CountPages() - 1);
	if (page >= 0) {
		fPageLeft = layout.PageAt(page).frame.left;
		fSetup = layout.PageAt(page).setup;
	}
	fParagraph = view->CurrentParagraph();
	BDocumentKit::tab_stop stops[BDocumentKit::kMaxTabStops];
	int32 count = view->CurrentTabStops(stops, BDocumentKit::kMaxTabStops);
	fTabs.clear();
	for (int32 i = 0; i < count; i++)
		fTabs.push_back(stops[i].position);
	Invalidate();
}


float
Ruler::_X(float pagePoint) const
{
	if (fPageView == NULL)
		return pagePoint;
	return fPageView->FrameX(fPageLeft + pagePoint);
}


float
Ruler::_Point(float x) const
{
	if (fPageView == NULL)
		return x;
	return (x - _X(0)) / fPageView->Scale();
}


float
Ruler::_HandlePoint(handle which) const
{
	float left = fSetup.left_margin;
	float right = fSetup.width - fSetup.right_margin;
	switch (which) {
		case kLeftMargin:
			return left;
		case kRightMargin:
			return right;
		case kFirstIndent:
			return left + fParagraph.left_indent
				+ fParagraph.first_line_indent;
		case kLeftIndent:
			return left + fParagraph.left_indent;
		case kRightIndent:
			return right - fParagraph.right_indent;
		default:
			return 0;
	}
}


Ruler::handle
Ruler::_HandleAt(BPoint where, int32* tab) const
{
	BRect bounds = Bounds();
	float middle = (bounds.top + bounds.bottom) / 2;
	const float slop = roundf(5 * be_plain_font->Size() / 12);
	if (where.y < middle
		&& fabsf(where.x - _X(_HandlePoint(kFirstIndent))) <= slop)
		return kFirstIndent;
	if (where.y >= middle) {
		if (fabsf(where.x - _X(_HandlePoint(kLeftIndent))) <= slop)
			return kLeftIndent;
		if (fabsf(where.x - _X(_HandlePoint(kRightIndent))) <= slop)
			return kRightIndent;
		for (size_t i = 0; i < fTabs.size(); i++) {
			if (fabsf(where.x - _X(fSetup.left_margin + fTabs[i])) <= slop) {
				*tab = (int32)i;
				return kTab;
			}
		}
	}
	if (fabsf(where.x - _X(_HandlePoint(kLeftMargin))) <= 3)
		return kLeftMargin;
	if (fabsf(where.x - _X(_HandlePoint(kRightMargin))) <= 3)
		return kRightMargin;
	return kNone;
}


static rgb_color
mix(rgb_color from, rgb_color to, float amount)
{
	rgb_color color;
	color.red = (uint8)roundf(from.red + (to.red - from.red) * amount);
	color.green = (uint8)roundf(from.green + (to.green - from.green) * amount);
	color.blue = (uint8)roundf(from.blue + (to.blue - from.blue) * amount);
	color.alpha = 255;
	return color;
}


void
Ruler::Draw(BRect updateRect)
{
	// The mockup's ruler: a rounded strip over the paper, lighter over the
	// text column, a tick for every unit, the indents as accent triangles
	// and the tab stops as an L. No numbers. Not glass
	// (WritanWindow::Show()): the whole ruler is drawn on every update.
	BRect bounds = Bounds();
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color text = ui_color(B_PANEL_TEXT_COLOR);
	rgb_color white = make_color(255, 255, 255);
	rgb_color black = make_color(0, 0, 0);
	bool dark = panel.IsDark();
	rgb_color stripColor = dark ? mix(panel, white, 0.06f)
		: mix(panel, white, 0.6f);
	rgb_color marginColor = dark ? mix(panel, black, 0.1f)
		: mix(panel, make_color(15, 23, 42), 0.06f);
	rgb_color lineColor = dark ? mix(panel, white, 0.17f)
		: mix(panel, make_color(15, 23, 42), 0.2f);
	rgb_color tickColor = mix(panel, text, dark ? 0.68f : 0.64f);
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);

	SetDrawingMode(B_OP_COPY);
	SetHighColor(panel);
	FillRect(updateRect);

	float scale = roundf(be_plain_font->Size()) / 12;
	BRect strip(floorf(_X(0)), bounds.top + roundf(3 * scale),
		ceilf(_X(fSetup.width)), bounds.top + roundf(3 * scale)
			+ roundf(16 * scale) - 1);
	float radius = roundf(3 * scale);
	SetHighColor(stripColor);
	r5_fill_round_rect(this, strip, radius, radius);
	SetHighColor(marginColor);
	BRect leftMargin(strip.left + 1, strip.top + 1,
		floorf(_X(fSetup.left_margin)), strip.bottom - 1);
	BRect rightMargin(ceilf(_X(fSetup.width - fSetup.right_margin)),
		strip.top + 1, strip.right - 1, strip.bottom - 1);
	FillRect(leftMargin);
	FillRect(rightMargin);

	// A tick for every centimetre, inch or inch in points, from the left
	// margin both ways.
	float unit = fUnits == WRITAN_UNITS_CENTIMETERS ? 72.0f / 2.54f : 72.0f;
	SetHighColor(tickColor);
	float tickTop = strip.top + roundf(7 * scale);
	float tickBottom = tickTop + roundf(4 * scale) - 1;
	for (int32 direction = -1; direction <= 1; direction += 2) {
		for (int32 step = 1;; step++) {
			float point = fSetup.left_margin + direction * step * unit;
			if (point <= 0 || point >= fSetup.width)
				break;
			float x = floorf(_X(point));
			StrokeLine(BPoint(x, tickTop), BPoint(x, tickBottom));
		}
	}

	SetHighColor(lineColor);
	StrokeRoundRect(strip, radius, radius);

	// Tab stops: an L, two pixels wide.
	SetHighColor(text);
	float side = roundf(6 * scale);
	for (size_t i = 0; i < fTabs.size(); i++) {
		float x = floorf(_X(fSetup.left_margin + fTabs[i]));
		float top = strip.top + roundf(4 * scale);
		FillRect(BRect(x, top, x + 1, top + side - 1));
		FillRect(BRect(x, top + side - 2, x + side - 1, top + side - 1));
	}

	// Indents: the first line from the top, the left and right indent
	// from the bottom, 12 wide and 6 high.
	SetHighColor(accent);
	float half = roundf(6 * scale);
	float first = floorf(_X(_HandlePoint(kFirstIndent))) + 0.5f;
	FillTriangle(BPoint(first - half, strip.top - 1),
		BPoint(first + half, strip.top - 1), BPoint(first, strip.top - 1 + half));
	float left = floorf(_X(_HandlePoint(kLeftIndent))) + 0.5f;
	FillTriangle(BPoint(left - half, strip.bottom + 1),
		BPoint(left + half, strip.bottom + 1),
		BPoint(left, strip.bottom + 1 - half));
	float right = floorf(_X(_HandlePoint(kRightIndent))) + 0.5f;
	FillTriangle(BPoint(right - half, strip.bottom + 1),
		BPoint(right + half, strip.bottom + 1),
		BPoint(right, strip.bottom + 1 - half));

	SetHighColor(hairline_color());
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
}


void
Ruler::MouseDown(BPoint where)
{
	int32 tab = -1;
	fDragging = _HandleAt(where, &tab);
	fDragTab = tab;
	fTabRemoved = false;
	if (fDragging == kNone) {
		// A click in the text column adds a tab stop.
		// No more than a paragraph keeps (kMaxTabStops): a click past
		// that adds nothing, instead of a stop that is dropped later.
		float point = _Point(where.x);
		if ((int32)fTabs.size() < BDocumentKit::kMaxTabStops
			&& point > fSetup.left_margin
			&& point < fSetup.width - fSetup.right_margin) {
			fTabs.push_back(point - fSetup.left_margin);
			std::sort(fTabs.begin(), fTabs.end());
			fDragging = kTab;
			_Send();
			fDragging = kNone;
		}
		return;
	}
	SetMouseEventMask(B_POINTER_EVENTS, B_LOCK_WINDOW_FOCUS);
}


void
Ruler::MouseMoved(BPoint where, uint32 transit, const BMessage* dragMessage)
{
	if (fDragging == kNone) {
		BView::MouseMoved(where, transit, dragMessage);
		return;
	}
	// Snap to an eighth of an inch, a quarter centimetre or a point.
	float snap = fUnits == WRITAN_UNITS_INCHES ? 9.0f
		: fUnits == WRITAN_UNITS_POINTS ? 1.0f : 72.0f / 2.54f / 4;
	float point = roundf(_Point(where.x) / snap) * snap;
	point = std::max(0.0f, std::min(fSetup.width, point));
	float left = fSetup.left_margin;
	float right = fSetup.width - fSetup.right_margin;
	switch (fDragging) {
		case kLeftMargin:
			fSetup.left_margin = std::min(point, right - 36);
			break;
		case kRightMargin:
			fSetup.right_margin = fSetup.width - std::max(point, left + 36);
			break;
		case kFirstIndent:
			fParagraph.first_line_indent = point - left
				- fParagraph.left_indent;
			break;
		case kLeftIndent:
			fParagraph.left_indent = std::max(-left, point - left);
			break;
		case kRightIndent:
			fParagraph.right_indent = std::max(fSetup.right_margin * -1,
				right - point);
			break;
		case kTab:
			// Dragged off the ruler: the tab goes.
			fTabRemoved = !Bounds().InsetByCopy(0,
				-roundf(8 * be_plain_font->Size() / 12)).Contains(where);
			if (!fTabRemoved && fDragTab >= 0
				&& fDragTab < (int32)fTabs.size())
				fTabs[fDragTab] = point - left;
			break;
		default:
			break;
	}
	Invalidate();
}


void
Ruler::MouseUp(BPoint where)
{
	if (fDragging != kNone) {
		if (fDragging == kTab && fTabRemoved && fDragTab >= 0
			&& fDragTab < (int32)fTabs.size())
			fTabs.erase(fTabs.begin() + fDragTab);
		_Send();
	}
	fDragging = kNone;
	BView::MouseUp(where);
}


void
Ruler::_Send()
{
	if (Window() == NULL)
		return;
	using namespace BDocumentKit;
	switch (fDragging) {
		case kLeftMargin:
		case kRightMargin:
		{
			BMessage message(MSG_PAGE);
			message.AddFloat("left_margin", fSetup.left_margin);
			message.AddFloat("right_margin", fSetup.right_margin);
			Window()->PostMessage(&message);
			break;
		}
		case kFirstIndent:
		case kLeftIndent:
		case kRightIndent:
		{
			BMessage message(MSG_PARAGRAPH);
			message.AddFloat("left_indent", fParagraph.left_indent);
			message.AddFloat("first_line_indent",
				fParagraph.first_line_indent);
			message.AddFloat("right_indent", fParagraph.right_indent);
			message.AddInt32("mask", B_PARAGRAPH_LEFT_INDENT
				| B_PARAGRAPH_FIRST_INDENT | B_PARAGRAPH_RIGHT_INDENT);
			Window()->PostMessage(&message);
			break;
		}
		case kTab:
		{
			std::sort(fTabs.begin(), fTabs.end());
			BMessage message(MSG_TAB_STOPS);
			for (size_t i = 0; i < fTabs.size(); i++)
				message.AddFloat("tab", fTabs[i]);
			Window()->PostMessage(&message);
			break;
		}
		default:
			break;
	}
}


void
Ruler::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_COLORS_UPDATED:
		case BAppearanceKit::B_WINDOW_EFFECTS_CHANGED:
			Invalidate();
			break;
		default:
			BView::MessageReceived(message);
			break;
	}
}


// #pragma mark - StatusLine


namespace {

// The language of the text at the caret: a click opens the list of
// languages (MSG_LANGUAGE_MENU to the window).
class LanguageLabel : public BStringView {
public:
	LanguageLabel()
		:
		BStringView("language", "")
	{
		SetToolTip(B_TRANSLATE("Language of the text"));
	}

	virtual void MouseDown(BPoint where)
	{
		BMessage message(MSG_LANGUAGE_MENU);
		message.AddPoint("where", ConvertToScreen(Bounds().LeftTop()));
		Window()->PostMessage(&message);
	}
};

}	// namespace


StatusLine::StatusLine()
	:
	ChromeView("status line", B_HORIZONTAL,
		roundf(16 * be_plain_font->Size() / 12), kEdgeTop)
{
	fPage = new BStringView("page", "");
	fWords = new BStringView("words", "");
	fLanguage = new LanguageLabel();
	BMessage* zoom = new BMessage(MSG_ZOOM_SET);
	fZoom = new GlassSlider("zoom", zoom, 25, 400);
	fZoom->SetModificationMessage(new BMessage(MSG_ZOOM_SET));
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	fZoom->UseFillColor(true, &accent);
	float scale = be_plain_font->Size() / 12;
	fZoom->SetExplicitSize(BSize(roundf(110 * scale), B_SIZE_UNSET));
	fZoomLabel = new BStringView("zoom label", "");
	BString percent;
	BNumberFormat().FormatPercent(percent, 1.0);
	fZoomLabel->SetText(percent);
	fZoomLabel->SetAlignment(B_ALIGN_RIGHT);
	fZoomLabel->SetExplicitMinSize(BSize(roundf(34 * scale), B_SIZE_UNSET));
	BAppearanceKit::BToolButton* zoomOut = new BAppearanceKit::BToolButton(
		"zoom out", "\xe2\x88\x92", new BMessage(MSG_ZOOM_OUT));
	BAppearanceKit::BToolButton* zoomIn = new BAppearanceKit::BToolButton(
		"zoom in", "+", new BMessage(MSG_ZOOM_IN));
	zoomOut->SetToolTip(B_TRANSLATE("Zoom out"));
	zoomIn->SetToolTip(B_TRANSLATE("Zoom in"));
	BSize small(roundf(18 * scale), roundf(20 * scale));
	zoomOut->SetExplicitSize(small);
	zoomIn->SetExplicitSize(small);
	fZoomOut = zoomOut;
	fZoomIn = zoomIn;

	BLayoutBuilder::Group<>(this)
		.SetInsets(roundf(10 * scale), roundf(2 * scale), roundf(10 * scale),
			roundf(2 * scale))
		.Add(fPage)
		.Add(fWords)
		.Add(fLanguage)
		.AddGlue()
		.AddGroup(B_HORIZONTAL, roundf(8 * scale))
			.Add(fZoomOut)
			.Add(fZoom)
			.Add(fZoomIn)
			.Add(fZoomLabel)
			.End();
	SetExplicitMinSize(BSize(B_SIZE_UNSET, roundf(26 * scale)));
	SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, roundf(26 * scale)));
}


void
StatusLine::AttachedToWindow()
{
	ChromeView::AttachedToWindow();
	fZoom->SetTarget(Window());
	static_cast<BControl*>(fZoomOut)->SetTarget(Window());
	static_cast<BControl*>(fZoomIn)->SetTarget(Window());
}


void
StatusLine::AllAttached()
{
	ChromeView::AllAttached();
	UpdateColors();
}


void
StatusLine::UpdateColors()
{
	// The second text colour (#5b6270 light, #a3abb8 dark), set again when
	// the theme changes (WritanWindow, B_COLORS_UPDATED).
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	rgb_color sub = mix(panel, ui_color(B_PANEL_TEXT_COLOR),
		panel.IsDark() ? 0.68f : 0.64f);
	BStringView* labels[] = { fPage, fWords, fLanguage, fZoomLabel };
	for (int32 i = 0; i < 4; i++) {
		labels[i]->SetHighColor(sub);
		labels[i]->Invalidate();
	}
	rgb_color accent = ui_color(B_CONTROL_HIGHLIGHT_COLOR);
	fZoom->UseFillColor(true, &accent);
}


void
StatusLine::Update(int32 page, int32 pages, int32 words,
	const char* language, int32 zoom)
{
	BString text;
	text = B_TRANSLATE("Page %page% of %pages%");
	BString number;
	number << page + 1;
	text.ReplaceFirst("%page%", number);
	number = "";
	number << pages;
	text.ReplaceFirst("%pages%", number);
	if (text != fPage->Text())
		fPage->SetText(text);

	BStringFormat wordFormat(
		B_TRANSLATE("{0, plural, one{# word} other{# words}}"));
	text = "";
	wordFormat.Format(text, words);
	if (text != fWords->Text())
		fWords->SetText(text);

	if (strcmp(language, fLanguage->Text()) != 0)
		fLanguage->SetText(language);

	if (fZoom->Value() != zoom)
		fZoom->SetValue(zoom);
	text = "";
	BNumberFormat().FormatPercent(text, zoom / 100.0);
	if (text != fZoomLabel->Text())
		fZoomLabel->SetText(text);
}



// #pragma mark - FindBar


static const uint32 kMsgFindOption = 'fbop';


FindBar::FindBar()
	:
	ChromeView("find bar", B_HORIZONTAL, roundf(6 * be_plain_font->Size()
		/ 12), kEdgeBottom)
{
	float scale = be_plain_font->Size() / 12;
	fFind = new BTextControl("find", NULL, "", new BMessage(MSG_FIND_NEXT));
	fFind->SetModificationMessage(new BMessage(MSG_FIND_CHANGED));
	fFind->SetExplicitMinSize(BSize(roundf(200 * scale), B_SIZE_UNSET));
	fCount = new BStringView("count", "");
	fCount->SetExplicitMinSize(BSize(roundf(76 * scale), B_SIZE_UNSET));
	BAppearanceKit::BToolButton* previous = new BAppearanceKit::BToolButton(
		"previous", R5_GLYPH_BACK, new BMessage(MSG_FIND_PREVIOUS));
	previous->SetToolTip(B_TRANSLATE("Previous"));
	BAppearanceKit::BToolButton* next = new BAppearanceKit::BToolButton(
		"next", R5_GLYPH_FORWARD, new BMessage(MSG_FIND_NEXT));
	next->SetToolTip(B_TRANSLATE("Next"));
	fReplace = new BTextControl("replace", NULL, "", NULL);
	fReplace->SetExplicitMinSize(BSize(roundf(160 * scale), B_SIZE_UNSET));
	BButton* replace = new BButton("replace button", B_TRANSLATE("Replace"),
		new BMessage(MSG_REPLACE));
	BButton* replaceAll = new BButton("replace all",
		B_TRANSLATE("Replace all"), new BMessage(MSG_REPLACE_ALL));
	fMatchCase = new BCheckBox("match case", B_TRANSLATE("Match case"),
		new BMessage(MSG_FIND_CHANGED));
	fWholeWords = new BCheckBox("whole words", B_TRANSLATE("Whole words"),
		new BMessage(MSG_FIND_CHANGED));
	BAppearanceKit::BToolButton* close = new BAppearanceKit::BToolButton(
		"close", R5_GLYPH_CROSS, new BMessage(MSG_FIND_CLOSE));
	close->SetToolTip(B_TRANSLATE("Close"));

	BLayoutBuilder::Group<>(this)
		.SetInsets(roundf(10 * scale), roundf(6 * scale))
		.Add(fFind)
		.Add(fCount)
		.Add(previous)
		.Add(next)
		.Add(new ToolbarSeparator())
		.Add(fReplace)
		.Add(replace)
		.Add(replaceAll)
		.Add(new ToolbarSeparator())
		.Add(fMatchCase)
		.Add(fWholeWords)
		.AddGlue()
		.Add(close);
}


void
FindBar::AttachedToWindow()
{
	ChromeView::AttachedToWindow();
	// Every control speaks to the window.
}


void
FindBar::MessageReceived(BMessage* message)
{
	ChromeView::MessageReceived(message);
}


void
FindBar::Activate()
{
	fFind->MakeFocus(true);
	fFind->TextView()->SelectAll();
}


const char* FindBar::FindText() const { return fFind->Text(); }
const char* FindBar::ReplaceText() const { return fReplace->Text(); }
bool FindBar::MatchCase() const { return fMatchCase->Value() != 0; }
bool FindBar::WholeWords() const { return fWholeWords->Value() != 0; }


void
FindBar::SetCount(int32 current, int32 count)
{
	BString text;
	if (fFind->Text()[0] == '\0')
		text = "";
	else if (count == 0)
		text = B_TRANSLATE("No results");
	else {
		BStringFormat format(B_TRANSLATE(
			"{0, plural, other{%current of #}}"));
		format.Format(text, count);
		BString number;
		number << current + 1;
		text.ReplaceFirst("%current", number.String());
	}
	fCount->SetText(text.String());
}


}	// namespace Writan
