/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * The work area: a screen without the strip along the edge where the
 * Deskbar is (docs/design/SNAP.md, section 4). The only place where that
 * rule is worked out. BWindow::Zoom() and r5_screen_work_area() ask for it
 * (AS_R5_GET_WORK_AREA).
 */
#ifndef WORK_AREA_H
#define WORK_AREA_H


#include <Rect.h>
#include <SupportDefs.h>


class Desktop;
class ServerApp;


status_t	r5_reserve_screen_edge(Desktop* desktop, ServerApp* app,
				int32 token, int32 edge, float margin);
status_t	r5_get_work_area(Desktop* desktop, int32 screenID, BRect& _area);


#endif	// WORK_AREA_H
