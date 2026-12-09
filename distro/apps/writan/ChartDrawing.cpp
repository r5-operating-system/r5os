/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */


#include "ChartDrawing.h"

#include <Font.h>
#include <R5UI.h>
#include <String.h>
#include <View.h>

#include <document/ChartBlock.h>
#include <document/DocumentDefs.h>

#include <algorithm>
#include <math.h>
#include <stdio.h>


using namespace BDocumentKit;


rgb_color
chart_color(int32 index)
{
	// R5 blue first; the rest stay apart in print and for most kinds of
	// colour blindness.
	static const rgb_color kColors[] = {
		{ 0x1f, 0x6f, 0xd1, 255 }, { 0xf0, 0x8c, 0x1a, 255 },
		{ 0x2a, 0x9d, 0x6a, 255 }, { 0xc8, 0x3e, 0x4d, 255 },
		{ 0x7b, 0x52, 0xc7, 255 }, { 0x8a, 0x6a, 0x3c, 255 },
		{ 0xd9, 0x6c, 0xb5, 255 }, { 0x6b, 0x7a, 0x8f, 255 }
	};
	int32 count = sizeof(kColors) / sizeof(kColors[0]);
	return kColors[(index % count + count) % count];
}


static BString
value_text(double value)
{
	char text[32];
	if (fabs(value - round(value)) < 1e-9 && fabs(value) < 1e12)
		snprintf(text, sizeof(text), "%.0f", value);
	else
		snprintf(text, sizeof(text), "%.2f", value);
	return BString(text);
}


//! A round step for an axis from 0 to `top` in about five steps.
static double
axis_step(double top)
{
	if (top <= 0)
		return 1;
	double raw = top / 5;
	double power = pow(10, floor(log10(raw)));
	double fraction = raw / power;
	double nice = fraction <= 1 ? 1 : fraction <= 2 ? 2 : fraction <= 5 ? 5
		: 10;
	return nice * power;
}


void
draw_chart(BView* view, BRect frame, const BChartBlock& chart)
{
	const chart_format& format = chart.Format();
	int32 rows = chart.CountRows();
	int32 series = chart.CountSeries();
	if (rows < 1 || series < 1 || !frame.IsValid())
		return;

	view->PushState();
	view->SetDrawingMode(B_OP_ALPHA);
	view->SetBlendingMode(B_PIXEL_ALPHA, B_ALPHA_OVERLAY);
	view->SetHighColor(255, 255, 255);
	view->FillRect(frame);
	view->SetHighColor(200, 204, 210);
	view->StrokeRect(frame);

	BFont font(be_plain_font);
	float scale = std::max(0.5f, std::min(2.0f, frame.Height() / 180));
	font.SetSize(9 * scale);
	view->SetFont(&font, B_FONT_ALL);
	font_height height;
	font.GetHeight(&height);
	float line = ceilf(height.ascent + height.descent + 2);
	BRect area = frame.InsetByCopy(8 * scale, 6 * scale);

	// Title
	const char* title = chart.Title();
	if (title != NULL && title[0] != '\0') {
		BFont bold(font);
		bold.SetFace(B_BOLD_FACE);
		bold.SetSize(11 * scale);
		view->SetFont(&bold, B_FONT_ALL);
		font_height titleHeight;
		bold.GetHeight(&titleHeight);
		BString text(title);
		bold.TruncateString(&text, B_TRUNCATE_END, area.Width());
		view->SetHighColor(0, 0, 0);
		view->DrawString(text.String(), BPoint(area.left + (area.Width()
			- bold.StringWidth(text.String())) / 2,
			area.top + titleHeight.ascent));
		area.top += ceilf(titleHeight.ascent + titleHeight.descent) + 6;
		view->SetFont(&font, B_FONT_ALL);
	}

	// Legend at the bottom: the series, or the rows of a pie.
	bool pie = format.kind == B_CHART_PIE;
	if ((format.flags & B_CHART_LEGEND) != 0) {
		int32 count = pie ? rows : series;
		float x = area.left;
		float y = area.bottom - height.descent;
		float swatch = line - 4;
		float legendRows = 1;
		for (int32 i = 0; i < count; i++) {
			const char* name = pie ? chart.RowLabel(i) : chart.SeriesName(i);
			float width = swatch + 4 + font.StringWidth(name) + 12;
			if (x > area.left && x + width > area.right) {
				legendRows++;
				x = area.left;
			}
			x += width;
		}
		y = area.bottom - (legendRows - 1) * line - height.descent;
		x = area.left;
		for (int32 i = 0; i < count; i++) {
			const char* name = pie ? chart.RowLabel(i) : chart.SeriesName(i);
			float width = swatch + 4 + font.StringWidth(name) + 12;
			if (x > area.left && x + width > area.right) {
				y += line;
				x = area.left;
			}
			view->SetHighColor(chart_color(i));
			view->FillRect(BRect(x, y - height.ascent, x + swatch,
				y - height.ascent + swatch));
			view->SetHighColor(40, 40, 40);
			view->DrawString(name, BPoint(x + swatch + 4, y));
			x += width;
		}
		area.bottom -= legendRows * line + 4;
	}
	if (area.Height() < 12 || area.Width() < 12) {
		view->PopState();
		return;
	}

	bool values = (format.flags & B_CHART_VALUES) != 0;
	if (pie) {
		double total = 0;
		for (int32 r = 0; r < rows; r++)
			total += std::max(0.0, chart.Value(r, 0));
		float size = std::min(area.Width(), area.Height());
		BRect circle(area.left + (area.Width() - size) / 2, area.top,
			area.left + (area.Width() + size) / 2, area.top + size);
		// Review 2.18: values too large to add up draw as an empty pie.
		if (!(total > 0) || !isfinite(total)) {
			view->SetHighColor(200, 204, 210);
			view->StrokeEllipse(circle);
			view->PopState();
			return;
		}
		float angle = 90;
		BPoint center((circle.left + circle.right) / 2,
			(circle.top + circle.bottom) / 2);
		for (int32 r = 0; r < rows; r++) {
			double value = std::max(0.0, chart.Value(r, 0));
			float span = (float)(value / total * 360);
			if (span <= 0)
				continue;
			view->SetHighColor(chart_color(r));
			view->FillArc(circle, angle - span, span);
			if (values) {
				float middle = (angle - span / 2) * M_PI / 180;
				BString text = value_text(value);
				BPoint at(center.x + cosf(middle) * size * 0.32f
						- font.StringWidth(text.String()) / 2,
					center.y - sinf(middle) * size * 0.32f + height.ascent / 2);
				view->SetHighColor(255, 255, 255);
				view->DrawString(text.String(), at);
			}
			angle -= span;
		}
		view->PopState();
		return;
	}

	// Bars and lines: an axis from 0 (or the lowest value) to the highest.
	double low = 0;
	double high = 0;
	for (int32 r = 0; r < rows; r++) {
		for (int32 s = 0; s < series; s++) {
			double value = chart.Value(r, s);
			if (!isfinite(value))
				continue;
			low = std::min(low, value);
			high = std::max(high, value);
		}
	}
	// The step comes from the real span, so the axis has a handful of
	// lines at any size; the lines are counted, not added up, so a step
	// that vanishes next to a huge value can't loop for ever.
	const int32 kMaxTicks = 50;
	double span = high - low;
	if (!isfinite(span)) {
		view->PopState();
		return;
	}
	double step = axis_step(std::max(span, 1e-9));
	if (!isfinite(step) || step <= 0) {
		view->PopState();
		return;
	}
	double top = ceil(high / step) * step;
	double bottom = floor(low / step) * step;
	if (top <= bottom)
		top = bottom + step;
	double tickCount = round((top - bottom) / step);
	if (!isfinite(tickCount) || tickCount < 1 || tickCount > kMaxTicks
		|| bottom + step == bottom || top + step == top) {
		view->PopState();
		return;
	}
	int32 ticks = (int32)tickCount;
	float labelWidth = 0;
	for (int32 i = 0; i <= ticks; i++)
		labelWidth = std::max(labelWidth, font.StringWidth(
			value_text(bottom + step * i).String()));
	BRect plot(area.left + labelWidth + 6, area.top + height.ascent / 2,
		area.right, area.bottom - line);
	if (plot.Width() < 8 || plot.Height() < 8) {
		view->PopState();
		return;
	}
	auto yOf = [&](double v) {
		return (float)(plot.bottom - (v - bottom) / (top - bottom)
			* plot.Height());
	};
	view->SetPenSize(1);
	for (int32 i = 0; i <= ticks; i++) {
		double v = bottom + step * i;
		float y = roundf(yOf(v)) + 0.5f;
		view->SetHighColor(v == 0 ? 120 : 226, v == 0 ? 124 : 229,
			v == 0 ? 130 : 233);
		view->StrokeLine(BPoint(plot.left, y), BPoint(plot.right, y));
		BString text = value_text(v);
		view->SetHighColor(90, 96, 106);
		view->DrawString(text.String(), BPoint(plot.left - 6
			- font.StringWidth(text.String()), y + height.ascent / 2 - 1));
	}
	float slot = plot.Width() / rows;
	for (int32 r = 0; r < rows; r++) {
		BString label(chart.RowLabel(r));
		font.TruncateString(&label, B_TRUNCATE_END, std::max(8.0f, slot - 2));
		view->SetHighColor(60, 60, 60);
		view->DrawString(label.String(), BPoint(plot.left + slot * r
			+ (slot - font.StringWidth(label.String())) / 2,
			plot.bottom + height.ascent + 2));
	}

	if (format.kind == B_CHART_BAR) {
		float group = slot * 0.75f;
		float bar = group / series;
		float zero = yOf(std::max(bottom, std::min(top, 0.0)));
		for (int32 r = 0; r < rows; r++) {
			for (int32 s = 0; s < series; s++) {
				double value = chart.Value(r, s);
				float x = plot.left + slot * r + (slot - group) / 2 + bar * s;
				float y = yOf(value);
				BRect rect(x, std::min(y, zero), x + std::max(1.0f, bar - 1),
					std::max(y, zero));
				view->SetHighColor(chart_color(s));
				view->FillRect(rect);
				if (values) {
					BString text = value_text(value);
					view->SetHighColor(40, 40, 40);
					view->DrawString(text.String(), BPoint(x + (bar
						- font.StringWidth(text.String())) / 2,
						rect.top - 2));
				}
			}
		}
	} else {
		view->SetPenSize(std::max(1.5f, 2 * scale));
		for (int32 s = 0; s < series; s++) {
			view->SetHighColor(chart_color(s));
			BPoint last;
			for (int32 r = 0; r < rows; r++) {
				BPoint point(plot.left + slot * r + slot / 2,
					yOf(chart.Value(r, s)));
				if (r > 0)
					view->StrokeLine(last, point);
				r5_fill_ellipse(view, point, 2.5f * scale, 2.5f * scale);
				if (values) {
					BString text = value_text(chart.Value(r, s));
					view->DrawString(text.String(), BPoint(point.x
						- font.StringWidth(text.String()) / 2,
						point.y - 4));
				}
				last = point;
			}
		}
		view->SetPenSize(1);
	}
	view->PopState();
}
