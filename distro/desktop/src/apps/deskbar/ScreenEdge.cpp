/*
 * SPDX-FileCopyrightText: 2026 R5 Operating System Contributors
 * SPDX-License-Identifier: MIT
 *
 * Which edge of the screen the Deskbar keeps free, for app_server's work
 * area (docs/design/SNAP.md, section 4).
 */


#include <Window.h>

#include <AppMisc.h>
#include <AppServerLink.h>
#include <R5ServerProtocol.h>

#include "BarApp.h"
#include "BarView.h"
#include "DeskbarStyle.h"


/*!	Tells app_server the edge, when it changed. The size of the strip follows
	from the window. A Deskbar that moves out of the way keeps none. One in a
	corner that is small in both directions (the pill, Haiku's mini states)
	keeps the top or the bottom.
	Called with the window locked, after each placement and when a setting
	that counts here changed.
*/
void
TBarView::UpdateScreenEdge()
{
	const desk_settings* settings = fBarApp->Settings();
	int32 edge;
	if (settings->autoHide || (settings->autoRaise && !settings->alwaysOnTop))
		edge = R5_EDGE_NONE;
	else if (Vertical() && State() != kMiniState)
		edge = Left() ? R5_EDGE_LEFT : R5_EDGE_RIGHT;
	else
		edge = Top() ? R5_EDGE_TOP : R5_EDGE_BOTTOM;
	float margin = R5Deskbar::Margin();

	if (Window() == NULL
		|| (edge == fScreenEdge && margin == fScreenEdgeMargin))
		return;

	// without a reply: this runs in the middle of a placement
	BPrivate::AppServerLink link;
	link.StartMessage(AS_R5_RESERVE_SCREEN_EDGE);
	link.Attach<int32>(_get_object_token_(Window()));
	link.Attach<int32>(edge);
	link.Attach<float>(margin);
	if (link.Flush() == B_OK) {
		fScreenEdge = edge;
		fScreenEdgeMargin = margin;
	}
}
