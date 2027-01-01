// SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
// SPDX-License-Identifier: MIT
//
// See scripts/test-pdf-shapes.sh. A page is 800 high and PDF counts y from
// the bottom, so a point at y on the screen is at 800 - y in the page.
#include "PDFWriter.h"


static int sFailed = 0;


static void
expect(const char* what, const std::string& found, const std::string& wanted)
{
	if (found == wanted)
		return;
	sFailed++;
	printf("FAIL %s\n found:\n%s wanted:\n%s", what, found.c_str(),
		wanted.c_str());
}


static void
expect(const char* what, float found, float wanted)
{
	if (fabsf(found - wanted) < 0.01f)
		return;
	sFailed++;
	printf("FAIL %s: found %.4f, wanted %.4f\n", what, found, wanted);
}


// A triangle with a second one in it, as an outline with a hole has.
static BShape
two_contours()
{
	BShape shape;
	shape.MoveTo(BPoint(0, 0));
	shape.LineTo(BPoint(10, 0));
	shape.LineTo(BPoint(0, -10));
	shape.Close();
	shape.MoveTo(BPoint(2, -2));
	shape.LineTo(BPoint(4, -2));
	shape.BezierTo(BPoint(4, -3), BPoint(3, -4), BPoint(2, -4));
	shape.Close();
	return shape;
}


// Where app_server puts it (ServerPicture.cpp, ShapePainter::Draw()): each
// point plus the pen, scaled, from the origin.
static std::string
on_screen(float originX, float originY, float scale, float penX, float penY,
	const char* paint)
{
	PDF page;
	auto x = [&](float v) { return originX + scale * (penX + v); };
	auto y = [&](float v) { return 800 - (originY + scale * (penY + v)); };
	page.Add("m", {x(0), y(0)});
	page.Add("l", {x(10), y(0)});
	page.Add("l", {x(0), y(-10)});
	page.Add("h", {});
	page.Add("m", {x(2), y(-2)});
	page.Add("l", {x(4), y(-2)});
	page.Add("c", {x(4), y(-3), x(3), y(-4), x(2), y(-4)});
	page.Add("h", {});
	page.Add(paint, {});
	return page.page;
}


static void
test_shapes()
{
	BShape shape = two_contours();
	{
		PDFWriter writer(800);
		writer.SetPenLocation(BPoint(100, 200));
		writer.FillShape(&shape);
		expect("fill at the pen", writer.pdf.page,
			on_screen(0, 0, 1, 100, 200, "f"));
		expect("the pen stays", writer.fState->penX, 100);
		expect("the origin stays", writer.tx(0), 0);
	}
	{
		PDFWriter writer(800);
		writer.SetPenLocation(BPoint(100, 200));
		writer.StrokeShape(&shape);
		expect("stroke at the pen", writer.pdf.page,
			on_screen(0, 0, 1, 100, 200, "S"));
	}
	{
		PDFWriter writer(800);
		writer.SetOrigin(BPoint(30, 40));
		writer.SetScale(1.5);
		writer.SetPenLocation(BPoint(100, 200));
		writer.FillShape(&shape);
		expect("fill with an origin and a scale", writer.pdf.page,
			on_screen(30, 40, 1.5, 100, 200, "f"));
	}
	{
		// Two glyphs, one after the other, as Writan draws them.
		PDFWriter writer(800);
		writer.SetPenLocation(BPoint(10, 20));
		writer.FillShape(&shape);
		writer.SetPenLocation(BPoint(34, 20));
		writer.FillShape(&shape);
		expect("two glyphs", writer.pdf.page,
			on_screen(0, 0, 1, 10, 20, "f") + on_screen(0, 0, 1, 34, 20, "f"));
	}
	{
		PDFWriter writer(800);
		writer.SetPenLocation(BPoint(0, 0));
		writer.FillShape(&shape);
		expect("pen at the origin, as most programs draw", writer.pdf.page,
			on_screen(0, 0, 1, 0, 0, "f"));
	}
	{
		// Clipping to a stroked shape builds the outline of the line.
		PDFWriter writer(800);
		writer.clipping = true;
		writer.SetPenLocation(BPoint(100, 200));
		writer.StrokeShape(&shape);
		int32 paints = 0;
		for (char c : writer.pdf.page)
			paints += c == 'S' || c == 'f';
		expect("clipping paints nothing", paints, 0);
		expect("clipping has a path", writer.pdf.page.empty() ? 0 : 1, 1);
	}
}


// The x of a point of a glyph after app_server applied the font's shear
// (ServerFont::GetTransformedFace(): xy = -cos(shear)). height counts up.
static float
sheared(float x, float height, float shear)
{
	return x - cosf(shear * M_PI / 180) * height;
}


static void
test_font()
{
	const float shears[] = {90, 45, 75, 105, 135};
	for (float shear : shears) {
		PDFWriter writer(800);
		// as ServerPicture::WriteFontState() records it
		writer.SetFontShear((shear - 90) * (M_PI / 180));
		expect("shear", writer.fState->beFont.shear, shear);
	}
	const float rotations[] = {0, 45, 90, 270};
	for (float rotation : rotations) {
		PDFWriter writer(800);
		writer.SetFontRotate(rotation);
		expect("rotation", writer.fState->beFont.rotation, rotation);
	}

	// The first point of U+65E5 at 11 points in the PDF of the issue was
	// at -6.80, 8.98 from the pen, and belongs at 2.19, 8.98.
	PDFWriter writer(800);
	writer.SetFontShear(0);
	expect("an upright glyph stays upright",
		sheared(2.19, 8.98, writer.fState->beFont.shear), 2.19);
	expect("shear 0 is the lean of the issue", sheared(2.19, 8.98, 0), -6.79);
}


int
main()
{
	test_shapes();
	test_font();
	if (sFailed > 0) {
		printf("pdf_shapes_test: %d failed\n", sFailed);
		return 1;
	}
	printf("pdf_shapes_test: ok\n");
	return 0;
}
