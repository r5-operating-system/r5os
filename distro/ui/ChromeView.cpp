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


#include "ChromeView.h"

#include <AppDefs.h>
#include <ControlLook.h>
#include <Font.h>
#include <InterfaceDefs.h>
#include <LayoutUtils.h>
#include <Message.h>
#include <Window.h>

#include "WindowEffects.h"

#include <math.h>


namespace BAppearanceKit {


static bool
frosted()
{
	return window_effects_active()
		&& (window_effects() & B_WINDOW_FROSTED_GLASS) != 0;
}


static rgb_color
hairline_color()
{
	return tint_color(ui_color(B_PANEL_BACKGROUND_COLOR), B_DARKEN_2_TINT);
}


static float
px(float pixels)
{
	float size = be_plain_font != NULL ? be_plain_font->Size() : 12.0f;
	return roundf(pixels * (size < 9.0f ? 9.0f : size) / 12.0f);
}


status_t
set_chrome_glass(BView* root, bool glass)
{
	if (root == NULL || root->Window() == NULL)
		return B_BAD_VALUE;
	if (root->ViewColor() == B_TRANSPARENT_COLOR)
		root->SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	status_t status = set_view_glass(root, glass);
	for (int32 index = 0; BView* child = root->ChildAt(index); index++) {
		status_t childStatus = set_chrome_glass(child, glass);
		if (status == B_OK)
			status = childStatus;
	}
	return status;
}


// #pragma mark - BChromeView


BChromeView::BChromeView(const char* name, orientation direction,
	float spacing, chrome_edge edge)
	:
	BGroupView(name, direction, spacing),
	fEdge(edge)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
	SetFlags(Flags() | B_WILL_DRAW | B_FRAME_EVENTS);
}


BChromeView::~BChromeView()
{
}


void
BChromeView::SetEdge(chrome_edge edge)
{
	if (edge == fEdge)
		return;
	fEdge = edge;
	Invalidate();
}


chrome_edge
BChromeView::Edge() const
{
	return fEdge;
}


void
BChromeView::AttachedToWindow()
{
	BGroupView::AttachedToWindow();
	// app_server erases the view with this colour, at alpha 0 on glass.
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	SetLowUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
BChromeView::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetHighColor(hairline_color());
	switch (fEdge) {
		case B_CHROME_EDGE_BOTTOM:
			StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
			break;
		case B_CHROME_EDGE_TOP:
			StrokeLine(bounds.LeftTop(), bounds.RightTop());
			break;
		case B_CHROME_EDGE_LEFT:
			StrokeLine(bounds.LeftTop(), bounds.LeftBottom());
			break;
		case B_CHROME_EDGE_RIGHT:
			StrokeLine(bounds.RightTop(), bounds.RightBottom());
			break;
		default:
			break;
	}
	SetDrawingMode(B_OP_COPY);
}


void
BChromeView::FrameResized(float width, float height)
{
	BGroupView::FrameResized(width, height);
	// The hairline moves with the edge.
	Invalidate();
}


void
BChromeView::MessageReceived(BMessage* message)
{
	switch (message->what) {
		case B_WINDOW_EFFECTS_CHANGED:
			// Not passed on: BHandler hands what a view does not handle to
			// its parent and, from the top view, to the window, which
			// posts it here again.
			Invalidate();
			return;
		case B_COLORS_UPDATED:
			Invalidate();
			break;
	}
	BGroupView::MessageReceived(message);
}


void BChromeView::_ReservedChromeView1() {}
void BChromeView::_ReservedChromeView2() {}
void BChromeView::_ReservedChromeView3() {}
void BChromeView::_ReservedChromeView4() {}


// #pragma mark - BChromeMenuBar


BChromeMenuBar::BChromeMenuBar(const char* name)
	:
	BMenuBar(name),
	fGlass(false)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BChromeMenuBar::~BChromeMenuBar()
{
}


void
BChromeMenuBar::AttachedToWindow()
{
	BMenuBar::AttachedToWindow();
	// BMenuBar has a transparent view colour and draws its own background;
	// on glass it does not, so app_server erases it (at alpha 0).
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
	fGlass = frosted();
}


void
BChromeMenuBar::Draw(BRect updateRect)
{
	if (!fGlass) {
		BMenuBar::Draw(updateRect);
		return;
	}
	// The titles are drawn over the blur (BMenuItem uses B_OP_OVER).
	DrawItems(updateRect);
	if ((Borders() & BControlLook::B_BOTTOM_BORDER) == 0)
		return;
	BRect bounds = Bounds();
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetHighColor(hairline_color());
	StrokeLine(bounds.LeftBottom(), bounds.RightBottom());
	SetDrawingMode(B_OP_COPY);
}


void
BChromeMenuBar::MessageReceived(BMessage* message)
{
	if (message->what == B_WINDOW_EFFECTS_CHANGED) {
		fGlass = frosted();
		Invalidate();
		return;
	}
	BMenuBar::MessageReceived(message);
}


void BChromeMenuBar::_ReservedChromeMenuBar1() {}
void BChromeMenuBar::_ReservedChromeMenuBar2() {}
void BChromeMenuBar::_ReservedChromeMenuBar3() {}
void BChromeMenuBar::_ReservedChromeMenuBar4() {}


// #pragma mark - BToolSeparator


BToolSeparator::BToolSeparator(const char* name)
	:
	BView(name != NULL ? name : "separator", B_WILL_DRAW | B_FRAME_EVENTS)
{
	for (int32 index = 0; index < 4; index++)
		_reserved[index] = 0;
}


BToolSeparator::~BToolSeparator()
{
}


void
BToolSeparator::AttachedToWindow()
{
	BView::AttachedToWindow();
	SetViewUIColor(B_PANEL_BACKGROUND_COLOR);
}


void
BToolSeparator::Draw(BRect updateRect)
{
	(void)updateRect;
	BRect bounds = Bounds();
	float x = floorf((bounds.left + bounds.right) / 2);
	float inset = px(3);
	SetDrawingMode(B_OP_ALPHA);
	SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_COMPOSITE);
	SetHighColor(hairline_color());
	StrokeLine(BPoint(x, bounds.top + inset), BPoint(x, bounds.bottom - inset));
	SetDrawingMode(B_OP_COPY);
}


void
BToolSeparator::MessageReceived(BMessage* message)
{
	if (message->what == B_COLORS_UPDATED)
		Invalidate();
	BView::MessageReceived(message);
}


BSize
BToolSeparator::MinSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMinSize(),
		BSize(px(13) - 1, px(16) - 1));
}


BSize
BToolSeparator::MaxSize()
{
	return BLayoutUtils::ComposeSize(ExplicitMaxSize(),
		BSize(px(13) - 1, B_SIZE_UNLIMITED));
}


BSize
BToolSeparator::PreferredSize()
{
	return BLayoutUtils::ComposeSize(ExplicitPreferredSize(), MinSize());
}


void BToolSeparator::_ReservedToolSeparator1() {}
void BToolSeparator::_ReservedToolSeparator2() {}


}	// namespace BAppearanceKit
