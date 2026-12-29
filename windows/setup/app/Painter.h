/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef R5_SETUP_PAINTER_H
#define R5_SETUP_PAINTER_H


#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <stdint.h>


enum {
	TEXT_REGULAR	= DWRITE_FONT_WEIGHT_NORMAL,
	TEXT_SEMIBOLD	= DWRITE_FONT_WEIGHT_SEMI_BOLD,
	TEXT_BOLD		= DWRITE_FONT_WEIGHT_BOLD,
	TEXT_HEAVY		= DWRITE_FONT_WEIGHT_EXTRA_BOLD
};


struct TextStyle {
	float		size;
	int			weight;
	uint32_t	color;
	float		line;		// line height as a part of the size, 0 the font's
	DWRITE_TEXT_ALIGNMENT align;

	TextStyle(float size, int weight, uint32_t color, float line = 0,
		DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING)
		: size(size), weight(weight), color(color), line(line), align(align)
	{
	}
};


/*!	Draws R5 Setup's window with Direct2D and DirectWrite on a device
	context, in device independent pixels at the window's scale. Shapes are
	drawn aliased, so every line of the square R5 look stays sharp; text is
	DirectWrite's, in Windows' own UI font.
*/
class Painter {
public:
	static	bool		Init();
	static	void		Shutdown();

						Painter(HDC dc, const RECT& rect, float scale);
						~Painter();

			bool		InitCheck() const { return fTarget != NULL; }
			float		Scale() const { return fScale; }

			void		Fill(float left, float top, float right, float bottom,
							uint32_t color, float alpha = 1);
			void		Frame(float left, float top, float right,
							float bottom, uint32_t color, float width = 1);
			void		Line(float x1, float y1, float x2, float y2,
							uint32_t color, float width = 1);

			// Draws \a text in the box, wrapped to its width; returns the
			// height it took.
			float		Text(const wchar_t* text, const TextStyle& style,
							float left, float top, float width,
							float height = 100000);
	static	float		TextWidth(const wchar_t* text, const TextStyle& style);
	static	float		TextHeight(const wchar_t* text,
							const TextStyle& style, float width);

			// The PNG resource \a id at its own pixel size, its top left
			// at the device pixel nearest to (\a left, \a top). Never
			// scaled: the pebble is drawn 1:1 ("The pebble", AGENTS.md).
			void		Picture(int id, float left, float top);
	static	bool		PictureSize(int id, UINT& width, UINT& height);

private:
	static	IDWriteTextFormat* _Format(const TextStyle& style);
	static	IDWriteTextLayout* _Layout(const wchar_t* text,
							const TextStyle& style, float width,
							float height);

			ID2D1DCRenderTarget* fTarget;
			ID2D1SolidColorBrush* fBrush;
			float		fScale;
};


#endif	// R5_SETUP_PAINTER_H
