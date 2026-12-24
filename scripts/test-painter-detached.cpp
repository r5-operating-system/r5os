/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */

/*!	#5907: app_server's own Painter without a buffer. FillRegion() below is
	the test of DrawingEngine::FillRegion(), word for word. Run by
	scripts/test-painter-detached.sh, which links the real Painter.cpp:
	  test-painter-detached [case]
	A case that writes through a NULL row ends with SIGSEGV.
*/


#include "Painter.h"
#include "RenderingBuffer.h"
#include "ServerFont.h"

#include <Region.h>


// The C library here is the host's; only calls that are the same in both.
extern "C" int printf(const char* format, ...);
extern "C" int atoi(const char* string);


// What Painter needs of the rest of app_server and libbe to be made.
const pattern B_SOLID_HIGH
	= {{ 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff }};
const pattern B_SOLID_LOW = {{ 0, 0, 0, 0, 0, 0, 0, 0 }};

ServerFont::ServerFont()
{
}


ServerFont::~ServerFont()
{
}


static const uint32 kWidth = 64;
static const uint32 kHeight = 48;
static uint32 sPixels[kWidth * kHeight];


class TestBuffer : public RenderingBuffer {
public:
	TestBuffer(uint32* bits, uint32 width, uint32 height)
		:
		fBits(bits),
		fWidth(width),
		fHeight(height)
	{
	}

	virtual status_t InitCheck() const
		{ return fBits != NULL ? B_OK : B_NO_INIT; }
	virtual color_space ColorSpace() const { return B_RGBA32; }
	virtual void* Bits() const { return fBits; }
	virtual uint32 BytesPerRow() const { return fWidth * 4; }
	virtual uint32 Width() const { return fWidth; }
	virtual uint32 Height() const { return fHeight; }

private:
	uint32*	fBits;
	uint32	fWidth;
	uint32	fHeight;
};


static void
FillRegion(Painter& painter, BRegion& region, const rgb_color& color)
{
	BRect frame = region.Frame();
	if (!painter.Bounds().Contains(frame))
		return;
	int32 count = region.CountRects();
	for (int32 i = 0; i < count; i++)
		painter.FillRectNoClipping(region.RectAtInt(i), color);
}


static int32
Drawn()
{
	int32 count = 0;
	for (uint32 i = 0; i < kWidth * kHeight; i++)
		count += sPixels[i] != 0;
	return count;
}


static int
Check(const char* what, bool ok)
{
	printf("%s %s\n", ok ? "ok" : "FAILED", what);
	return ok ? 0 : 1;
}


int
main(int argc, char** argv)
{
	int test = argc > 1 ? atoi(argv[1]) : 0;
	const rgb_color white = { 255, 255, 255, 255 };
	TestBuffer pixels(sPixels, kWidth, kHeight);
	TestBuffer none(NULL, 0, 0);
	BRegion region(BRect(4, 4, 13, 13));
	Painter painter;

	switch (test) {
		case 0:
			// with a buffer it draws, and nothing outside the buffer
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&region);
			FillRegion(painter, region, white);
			if (Check("attached: 100 pixels drawn", Drawn() == 100) != 0)
				return 1;
			return Check("attached: bounds 0,0,63,47",
				painter.Bounds() == BRect(0, 0, kWidth - 1, kHeight - 1));

		case 1:
			// the crash of the stick of 24 December: detached, filled
			painter.AttachToBuffer(&pixels);
			painter.DetachFromBuffer();
			FillRegion(painter, region, white);
			return Check("detached: FillRegion() draws nothing",
				Drawn() == 0);

		case 2:
			painter.DetachFromBuffer();
			return Check("detached: the bounds are not valid",
				!painter.Bounds().IsValid());

		case 3:
			// a buffer without pixels must not leave the one before
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&region);
			painter.AttachToBuffer(&none);
			FillRegion(painter, region, white);
			painter.FillRect(BRect(4, 4, 13, 13), white);
			return Check("a buffer without pixels: the one before is let go",
				Drawn() == 0);

		case 4:
			// every rectangle call of the server's own drawing, detached
			painter.ConstrainClipping(&region);
			painter.FillRect(BRect(4, 4, 13, 13), white);
			painter.StraightLine(BPoint(4, 4), BPoint(4, 13), white);
			painter.StraightLine(BPoint(4, 4), BPoint(13, 4), white);
			painter.InvertRect(BRect(4, 4, 13, 13));
			painter.StrokeRect(BRect(4, 4, 13, 13), white);
			painter.FillRectNoClipping(region.RectAtInt(0), white);
			return Check("detached: no call writes", Drawn() == 0);

		case 5:
		{
			// a region set while there is no buffer counts after it, also
			// for the anti-aliased shapes (the rasterizer's clip box)
			BRegion before(BRect(0, 0, 1, 1));
			painter.AttachToBuffer(&pixels);
			painter.ConstrainClipping(&before);
			painter.DetachFromBuffer();
			painter.ConstrainClipping(&region);
			painter.AttachToBuffer(&pixels);
			painter.SetHighColor(white);
			painter.FillRoundRect(BRect(4, 4, 13, 13), 3, 3);
			return Check("the region set while detached is used", Drawn() > 40);
		}
	}
	return 2;
}
