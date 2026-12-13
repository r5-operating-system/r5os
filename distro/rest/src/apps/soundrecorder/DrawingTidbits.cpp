/*
 * Copyright 2005, Jérôme Duval. All rights reserved.
 * Distributed under the terms of the MIT License.
 *
 * Inspired by SoundCapture from Be newsletter (Media Kit Basics: Consumers 
 * and Producers)
 */

#include <Bitmap.h>
#include <Debug.h>
#include <Screen.h>

#include "DrawingTidbits.h"
// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
#include <InterfaceDefs.h>
#include <View.h>

#include <new>
// SPDX-SnippetEnd

rgb_color
ShiftColor(rgb_color color, float percent)
{
	rgb_color result = {
		ShiftComponent(color.red, percent),
		ShiftComponent(color.green, percent),
		ShiftComponent(color.blue, percent),
		0
	};
	
	return result;
}

static bool
CompareColors(const rgb_color a, const rgb_color b)
{
	return a.red == b.red
		&& a.green == b.green
		&& a.blue == b.blue
		&& a.alpha == b.alpha;
}

bool 
operator==(const rgb_color &a, const rgb_color &b)
{
	return CompareColors(a, b);
}

bool 
operator!=(const rgb_color &a, const rgb_color &b)
{
	return !CompareColors(a, b);
}

void
ReplaceColor(BBitmap *bitmap, rgb_color from, rgb_color to)
{
	ASSERT(bitmap->ColorSpace() == B_CMAP8);
	// other color spaces not implemented yet
	
	BScreen screen(B_MAIN_SCREEN_ID);
	uint32 fromIndex = screen.IndexForColor(from);
	uint32 toIndex = screen.IndexForColor(to); 
	
	uchar *bits = (uchar *)bitmap->Bits();
	int32 bitsLength = bitmap->BitsLength();	
	for (int32 index = 0; index < bitsLength; index++) 
		if (bits[index] == fromIndex)
			bits[index] = toIndex;
}

void 
ReplaceTransparentColor(BBitmap *bitmap, rgb_color with)
{
	ASSERT(bitmap->ColorSpace() == B_CMAP8);
	// other color spaces not implemented yet
	
	BScreen screen(B_MAIN_SCREEN_ID);
	uint8 withIndex = screen.IndexForColor(with); 
	
	uchar *bits = (uchar *)bitmap->Bits();
	int32 bitsLength = bitmap->BitsLength();	
	for (int32 index = 0; index < bitsLength; index++) 
		if (bits[index] == B_TRANSPARENT_8_BIT)
			bits[index] = withIndex;
}


// SPDX-SnippetBegin
// SPDX-SnippetCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
void
GrooveColors(rgb_color& shadow, rgb_color& darkShadow, rgb_color& light,
	rgb_color& lightShadow)
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (panel.IsLight()) {
		shadow = Color(189, 186, 189);
		darkShadow = Color(0, 0, 0);
		light = Color(255, 255, 255);
		lightShadow = Color(231, 227, 231);
	} else {
		shadow = tint_color(panel, B_DARKEN_1_TINT);
		darkShadow = tint_color(panel, B_DARKEN_4_TINT);
		light = tint_color(panel, B_LIGHTEN_1_TINT);
		lightShadow = tint_color(panel, (B_NO_TINT + B_LIGHTEN_1_TINT) / 2);
	}
}


static uint8
MixComponent(uint8 from, uint8 to, float amount)
{
	return (uint8)(from + (to - from) * amount + 0.5f);
}


static rgb_color
MixColor(rgb_color from, rgb_color to, float amount)
{
	return Color(MixComponent(from.red, to.red, amount),
		MixComponent(from.green, to.green, amount),
		MixComponent(from.blue, to.blue, amount));
}


ThemedBitmap::ThemedBitmap(const BBitmap& original)
	:
	fOriginal(original),
	fDark(NULL),
	fDarkPanel(kBlack)
{
}


ThemedBitmap::~ThemedBitmap()
{
	delete fDark;
}


void
ThemedBitmap::Draw(BView* view, BRect source, BRect destination)
{
	rgb_color panel = ui_color(B_PANEL_BACKGROUND_COLOR);
	if (panel.IsLight() || fOriginal.ColorSpace() != B_CMAP8) {
		view->DrawBitmapAsync(&fOriginal, source, destination);
		return;
	}

	// (the components one by one: this file has its own operator!=, and
	// rgb_color has one as well)
	if (fDark == NULL || fDarkPanel.red != panel.red
		|| fDarkPanel.green != panel.green || fDarkPanel.blue != panel.blue) {
		delete fDark;
		fDark = new(std::nothrow) BBitmap(fOriginal.Bounds(), B_RGBA32);
		if (fDark == NULL || fDark->InitCheck() != B_OK) {
			delete fDark;
			fDark = NULL;
			view->DrawBitmapAsync(&fOriginal, source, destination);
			return;
		}
		fDarkPanel = panel;

		// The pictures were drawn on the light panel gray (216): a gray
		// lighter than that becomes a lighter tint of the panel, up to
		// B_LIGHTEN_2_TINT for white, and a darker gray a darker one, down
		// to B_DARKEN_4_TINT for black. Other colours stay as they are.
		const float kLightPanelGray = 216;
		rgb_color lightest = tint_color(panel, B_LIGHTEN_2_TINT);
		rgb_color darkest = tint_color(panel, B_DARKEN_4_TINT);
		const color_map* colors = system_colors();

		int32 width = fOriginal.Bounds().IntegerWidth() + 1;
		int32 height = fOriginal.Bounds().IntegerHeight() + 1;
		const uint8* sourceBits = (const uint8*)fOriginal.Bits();
		uint8* targetBits = (uint8*)fDark->Bits();
		for (int32 y = 0; y < height; y++) {
			const uint8* sourceRow = sourceBits + y * fOriginal.BytesPerRow();
			uint8* targetRow = targetBits + y * fDark->BytesPerRow();
			for (int32 x = 0; x < width; x++) {
				uint8* pixel = targetRow + x * 4;
				if (sourceRow[x] == B_TRANSPARENT_MAGIC_CMAP8) {
					pixel[0] = pixel[1] = pixel[2] = pixel[3] = 0;
					continue;
				}
				rgb_color color = colors->color_list[sourceRow[x]];
				if (color.red == color.green && color.green == color.blue) {
					float gray = color.red;
					if (gray >= kLightPanelGray) {
						color = MixColor(panel, lightest,
							(gray - kLightPanelGray) / (255 - kLightPanelGray));
					} else
						color = MixColor(darkest, panel, gray / kLightPanelGray);
				}
				pixel[0] = color.blue;
				pixel[1] = color.green;
				pixel[2] = color.red;
				pixel[3] = 255;
			}
		}
	}

	drawing_mode mode = view->DrawingMode();
	source_alpha sourceAlpha;
	alpha_function alphaFunction;
	view->GetBlendingMode(&sourceAlpha, &alphaFunction);
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->DrawBitmapAsync(fDark, source, destination);
	view->SetBlendingMode(sourceAlpha, alphaFunction);
	view->SetDrawingMode(mode);
}
// SPDX-SnippetEnd
