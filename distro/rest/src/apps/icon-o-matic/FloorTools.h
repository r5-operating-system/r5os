/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Drawing on Haiku's floor axes in Icon-O-Matic: a box, a cylinder, the
 * light on a face, the black outline and the shadow on the floor
 * (docs/design/ICON-PERSPECTIVE.md, section 7).
 */
#ifndef FLOOR_TOOLS_H
#define FLOOR_TOOLS_H


#include <GraphicsDefs.h>
#include <Point.h>

#include "IconBuild.h"


class Command;

_BEGIN_ICON_NAMESPACE
	class Icon;
	class Style;
_END_ICON_NAMESPACE

_USING_ICON_NAMESPACE


enum {
	FLOOR_LIGHT_FRONT	= 0,	// the left face: lighter at the top
	FLOOR_LIGHT_TOP,			// the top: lighter at the left
	FLOOR_LIGHT_RIGHT,			// the right face: the darkest
};


// Each returns a command for the document's command stack, or NULL.
Command*	floor_add_box_command(Icon* icon, rgb_color base);
Command*	floor_add_cylinder_command(Icon* icon, rgb_color base);
Command*	floor_add_outline_command(Icon* icon);
Command*	floor_add_shadow_command(Icon* icon);
Command*	floor_light_command(Icon* icon, Style* style, uint32 face);

// The point `to`, moved onto the floor axis through `from` that is
// nearest to it (26.57, 45, 90 or 0 degrees), in whole steps of that
// axis; `to` unchanged when no axis is within a few degrees.
BPoint		floor_constrain(BPoint from, BPoint to);

// The floor-axes grid: the lines of both axes and the verticals, `step`
// units apart, in canvas coordinates 0 to 64.
void		floor_grid_lines(float step, BPoint* starts, BPoint* ends,
				int32* count, int32 maxCount);


#endif	// FLOOR_TOOLS_H
