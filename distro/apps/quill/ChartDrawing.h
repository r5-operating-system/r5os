/*
 * SPDX-FileCopyrightText: 2026 R5OS Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef CHART_DRAWING_H
#define CHART_DRAWING_H


#include <GraphicsDefs.h>
#include <Rect.h>


class BView;

namespace BDocumentKit {
	class BChartBlock;
}


// Draws a chart of the Document Kit in `frame` of `view`, in the colours
// of paper (white, black text), so the screen, print and PDF match. If a
// second program needs charts, this moves to a shared R5 library.
void	draw_chart(BView* view, BRect frame,
			const BDocumentKit::BChartBlock& chart);

// The colour of series (or, in a pie, row) `index`.
rgb_color	chart_color(int32 index);


#endif	// CHART_DRAWING_H
