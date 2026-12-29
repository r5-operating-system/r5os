/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 */
#ifndef COMP_OP_H
#define COMP_OP_H


#include <SupportDefs.h>


/*!	The B_ALPHA_COMPOSITE_* functions after B_ALPHA_COMPOSITE_SOURCE_OVER, on
	the pixels as app_server keeps them: straight alpha, the colour not
	multiplied with it (#6416). AGG's comp_op_rgba_*, which Painter used, want
	premultiplied colours: on straight ones a half transparent pixel ran over
	255 and came out as another, darker colour. Pixels with alpha 0 or 255 are
	the same with both.
	Painter and the Skia raster blend use this file; compOp() in
	SkiaShaders.h is the same in SkSL. Change them together.
*/


// SkiaPainter::_AlphaKind() - 4, the order of alpha_function
enum {
	COMP_OP_SOURCE_IN = 0,
	COMP_OP_SOURCE_OUT,
	COMP_OP_SOURCE_ATOP,
	COMP_OP_DESTINATION_OVER,
	COMP_OP_DESTINATION_IN,
	COMP_OP_DESTINATION_OUT,
	COMP_OP_DESTINATION_ATOP,
	COMP_OP_XOR,
	COMP_OP_CLEAR,
	COMP_OP_DIFFERENCE,
	COMP_OP_LIGHTEN,
	COMP_OP_DARKEN
};


struct comp_op_pixel {
	int32	r;
	int32	g;
	int32	b;
	int32	a;
};


static inline int32
comp_op_mix(int32 op, int32 d, int32 s)
{
	int32 high = s > d ? s : d;
	int32 low = s > d ? d : s;
	if (op == COMP_OP_DIFFERENCE)
		return high - low;
	return op == COMP_OP_LIGHTEN ? high : low;
}


/*!	Destination \a d, source \a s, coverage \a cov, all 0 to 255. Each colour
	counts by its weight, and the weights together are the alpha (times 255).
	They stay below 65026, so the sums fit in 32 bits.
*/
static inline comp_op_pixel
comp_op(int32 op, const comp_op_pixel& d, const comp_op_pixel& s, int32 cov)
{
	const comp_op_pixel nothing = { 0, 0, 0, 0 };
	int32 fromS = 0;
	int32 fromD = 0;
	int32 both = 0;
	switch (op) {
		case COMP_OP_SOURCE_IN:
			fromS = s.a * d.a;
			break;
		case COMP_OP_SOURCE_OUT:
			fromS = s.a * (255 - d.a);
			break;
		case COMP_OP_SOURCE_ATOP:
			fromS = s.a * d.a;
			fromD = d.a * (255 - s.a);
			break;
		case COMP_OP_DESTINATION_OVER:
			fromS = s.a * (255 - d.a);
			fromD = d.a * 255;
			break;
		case COMP_OP_DESTINATION_IN:
			fromD = d.a * s.a;
			break;
		case COMP_OP_DESTINATION_OUT:
			fromD = d.a * (255 - s.a);
			break;
		case COMP_OP_DESTINATION_ATOP:
			fromS = s.a * (255 - d.a);
			fromD = d.a * s.a;
			break;
		case COMP_OP_CLEAR:
			break;
		default:
			// xor, and difference, lighten and darken, which mix the two
			// colours where both are
			fromS = s.a * (255 - d.a);
			fromD = d.a * (255 - s.a);
			if (op != COMP_OP_XOR)
				both = s.a * d.a;
			break;
	}

	comp_op_pixel r = nothing;
	int32 sum = fromS + fromD + both;
	if (sum > 0) {
		int32 half = sum / 2;
		r.r = (s.r * fromS + d.r * fromD + half) / sum;
		r.g = (s.g * fromS + d.g * fromD + half) / sum;
		r.b = (s.b * fromS + d.b * fromD + half) / sum;
		if (both > 0) {
			r.r = (s.r * fromS + d.r * fromD
				+ comp_op_mix(op, d.r, s.r) * both + half) / sum;
			r.g = (s.g * fromS + d.g * fromD
				+ comp_op_mix(op, d.g, s.g) * both + half) / sum;
			r.b = (s.b * fromS + d.b * fromD
				+ comp_op_mix(op, d.b, s.b) * both + half) / sum;
		}
		r.a = (sum + 127) / 255;
	}
	if (cov >= 255)
		return r;

	// an edge: the result where the shape is, the destination beside it
	int32 fromR = r.a * cov;
	fromD = d.a * (255 - cov);
	sum = fromR + fromD;
	if (sum <= 0)
		return nothing;
	int32 half = sum / 2;
	const comp_op_pixel edge = { (r.r * fromR + d.r * fromD + half) / sum,
		(r.g * fromR + d.g * fromD + half) / sum,
		(r.b * fromR + d.b * fromD + half) / sum, (sum + 127) / 255 };
	return edge;
}


#endif	// COMP_OP_H
