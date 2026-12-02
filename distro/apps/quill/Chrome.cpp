/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "Chrome.h"

#include <Catalog.h>
#include <LayoutBuilder.h>
#include <Slider.h>
#include <StringFormat.h>
#include <StringView.h>
#include <Window.h>

#include <WindowEffects.h>

#include <math.h>
#include <stdio.h>

#include <algorithm>

#include "PageView.h"
#include "Preferences.h"
#include "QuillDefs.h"


#undef B_TRANSLATION_CONTEXT
#define B_TRANSLATION_CONTEXT "Chrome"


namespace Quill {


static bool sGlass = false;


bool
quill_glass()
{
	return sGlass;
}


void
quill_update_glass()
{
	sGlass = BAppearanceKit::window_effects_active()
		&& (BAppearanceKit::window_effects()
			& BAppearanceKit::B_WINDOW_FROSTED_GLASS) != 0;
}


void
quill_fill_chrome(BView* view, BRect frame)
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
quill_chrome_labels(BView* root)
{
	for (int32 i = 0; BView* child = root->ChildAt(i); i++) {
		if (dynamic_cast<BStringView*>(child) != NULL)
			child->SetDrawingMode(B_OP_OVER);
		quill_chrome_labels(child);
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
ChromeMenuBar::Draw(BRect updateRect)
{
	if (!quill_glass()) {
		BMenuBar::Draw(updateRect);
		return;
	}
	// app_server erased the bar at alpha 0 for the blur; the titles are
	// drawn over it (BMenuItem uses B_OP_OVER).
	DrawItems(updateRect);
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
	SetViewColor(B_TRANSPARENT_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
ChromeView::Draw(BRect updateRect)
{
	quill_fill_chrome(this, updateRect);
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


// #pragma mark - Ruler


Ruler::Ruler()
	:
	BView("ruler", B_WILL_DRAW | B_FRAME_EVENTS | B_FULL_UPDATE_ON_RESIZE),
	fPageView(NULL),
	fPageLeft(0),
	fUnits(QUILL_UNITS_CENTIMETERS),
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
	font_height height;
	be_plain_font->GetHeight(&height);
	float h = ceilf((height.ascent + height.descent) * 1.6f);
	return BSize(50, h);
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
	BDocumentKit::tab_stop stops[64];
	int32 count = view->CurrentTabStops(stops, 64);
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
	const float slop = 5;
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


void
Ruler::Draw(BRect updateRect)
{
	BRect bounds = Bounds();
	// Not glass (QuillWindow::Show()): the whole ruler is drawn on every
	// update, or old numbers stay after a scroll or zoom.
	SetDrawingMode(B_OP_COPY);
	SetHighColor(ui_color(B_PANEL_BACKGROUND_COLOR));
	FillRect(updateRect);

	BRect strip(_X(0), bounds.top + 3, _X(fSetup.width), bounds.bottom - 4);
	SetHighColor(232, 232, 232);
	FillRect(strip);
	BRect column(_X(fSetup.left_margin), strip.top,
		_X(fSetup.width - fSetup.right_margin), strip.bottom);
	SetHighColor(255, 255, 255);
	FillRect(column);

	// Ticks from the left margin, both ways.
	float unit = 72.0f / 2.54f;
	int32 minor = 4;
	if (fUnits == QUILL_UNITS_INCHES) {
		unit = 72.0f;
		minor = 8;
	} else if (fUnits == QUILL_UNITS_POINTS) {
		unit = 72.0f;
		minor = 6;
	}
	float scale = fPageView != NULL ? fPageView->Scale() : 1;
	int32 labelEvery = unit * scale < 24 ? 2 : 1;
	font_height height;
	GetFontHeight(&height);
	SetHighColor(96, 96, 96);
	SetLowColor(255, 255, 255);
	float base = strip.bottom;
	for (int32 direction = -1; direction <= 1; direction += 2) {
		for (int32 step = direction == 1 ? 0 : 1;; step++) {
			float point = fSetup.left_margin + direction * step * unit
				/ minor;
			if (point < 0 || point > fSetup.width)
				break;
			float x = _X(point);
			if (step % minor == 0) {
				int32 number = step / minor;
				if (number != 0 && number % labelEvery == 0) {
					char label[16];
					snprintf(label, sizeof(label), "%d",
						fUnits == QUILL_UNITS_POINTS
							? (int)(number * 72) : (int)number);
					float width = StringWidth(label);
					SetDrawingMode(B_OP_OVER);
					DrawString(label, BPoint(x - width / 2,
						strip.top + height.ascent + 1));
					SetDrawingMode(B_OP_COPY);
				}
			} else {
				float length = step % (minor / 2) == 0 ? 4 : 2;
				StrokeLine(BPoint(x, base - length), BPoint(x, base - 1));
			}
		}
	}

	// Tab stops: an L at the bottom.
	SetHighColor(48, 48, 48);
	for (size_t i = 0; i < fTabs.size(); i++) {
		float x = floorf(_X(fSetup.left_margin + fTabs[i]));
		StrokeLine(BPoint(x, base - 5), BPoint(x, base));
		StrokeLine(BPoint(x, base), BPoint(x + 4, base));
	}

	// Indents: the first line from the top, the left and right indent
	// from the bottom.
	rgb_color marker = tint_color(ui_color(B_CONTROL_HIGHLIGHT_COLOR),
		B_DARKEN_1_TINT);
	SetHighColor(marker);
	float first = floorf(_X(_HandlePoint(kFirstIndent))) + 0.5f;
	FillTriangle(BPoint(first - 4, strip.top), BPoint(first + 4, strip.top),
		BPoint(first, strip.top + 5));
	float left = floorf(_X(_HandlePoint(kLeftIndent))) + 0.5f;
	FillTriangle(BPoint(left - 4, bounds.bottom), BPoint(left + 4,
		bounds.bottom), BPoint(left, bounds.bottom - 5));
	float right = floorf(_X(_HandlePoint(kRightIndent))) + 0.5f;
	FillTriangle(BPoint(right - 4, bounds.bottom), BPoint(right + 4,
		bounds.bottom), BPoint(right, bounds.bottom - 5));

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
		float point = _Point(where.x);
		if (point > fSetup.left_margin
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
	float snap = fUnits == QUILL_UNITS_INCHES ? 9.0f
		: fUnits == QUILL_UNITS_POINTS ? 1.0f : 72.0f / 2.54f / 4;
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
			fTabRemoved = !Bounds().InsetByCopy(0, -8).Contains(where);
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


StatusLine::StatusLine()
	:
	ChromeView("status line", B_HORIZONTAL, B_USE_DEFAULT_SPACING,
		kEdgeTop)
{
	fPage = new BStringView("page", "");
	fWords = new BStringView("words", "");
	fLanguage = new BStringView("language", "");
	BMessage* zoom = new BMessage(MSG_ZOOM_SET);
	fZoom = new BSlider("zoom", NULL, zoom, 25, 400, B_HORIZONTAL,
		B_TRIANGLE_THUMB);
	fZoom->SetModificationMessage(new BMessage(MSG_ZOOM_SET));
	fZoom->SetExplicitMaxSize(BSize(be_plain_font->Size() * 12,
		B_SIZE_UNSET));
	fZoom->SetExplicitMinSize(BSize(be_plain_font->Size() * 8,
		B_SIZE_UNSET));
	fZoomLabel = new BStringView("zoom label", "100 %");

	BLayoutBuilder::Group<>(this)
		.SetInsets(B_USE_SMALL_SPACING, 2, B_USE_SMALL_SPACING, 2)
		.Add(fPage)
		.Add(fWords)
		.Add(fLanguage)
		.AddGlue()
		.Add(fZoom)
		.Add(fZoomLabel);
}


void
StatusLine::AttachedToWindow()
{
	ChromeView::AttachedToWindow();
	fZoom->SetTarget(Window());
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

	static BStringFormat wordFormat(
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
	text << zoom << " %";
	if (text != fZoomLabel->Text())
		fZoomLabel->SetText(text);
}


}	// namespace Quill
