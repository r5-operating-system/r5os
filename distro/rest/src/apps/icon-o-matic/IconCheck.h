/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Measures an icon against the icon view rule (docs/ICONS.md, "The icon
 * view"): the outline, the shadow, the colors, the floor axes and the size.
 */
#ifndef ICON_CHECK_H
#define ICON_CHECK_H


#include <SupportDefs.h>

#include "IconBuild.h"


_BEGIN_ICON_NAMESPACE
	class Icon;
_END_ICON_NAMESPACE

_USING_ICON_NAMESPACE


enum icon_check_mark {
	ICON_CHECK_NONE	= 0,	// nothing to measure
	ICON_CHECK_GOOD,
	ICON_CHECK_WARNING,
};

enum icon_check_shadow {
	ICON_SHADOW_NONE	= 0,
	ICON_SHADOW_RIGHT,
	ICON_SHADOW_UNDER,		// does not reach past the object
	ICON_SHADOW_LEFT,
};

struct icon_check_info {
	icon_check_mark		outline_mark;
	float				outline;			// dark share of the edge, 0 to 1
	icon_check_mark		shadow_mark;
	icon_check_shadow	shadow;
	icon_check_mark		strength_mark;
	float				strength;			// alpha of the shadow, 0 to 1
	icon_check_mark		pure_mark;
	float				pure;				// share of the picture, 0 to 1
	icon_check_mark		axes_mark;
	float				axes;				// share of the slanted edges, 0 to 1
	icon_check_mark		size_mark;
	int32				size;				// longest side, 0 to 64
};


// Measures `icon`. An empty icon gives ICON_CHECK_NONE for every mark.
status_t	icon_check(const Icon* icon, icon_check_info* info);


#endif	// ICON_CHECK_H
